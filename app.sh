#!/bin/bash
# Builds "Bloodwork.app" and installs it to ~/Applications. Pass a folder to install elsewhere.
# With BLOODWORK_NOTARY set to a login saved by `xcrun notarytool store-credentials NAME`, it's also sent
# to Apple for notarization, and build/Bloodwork.zip is ready to be shared.
set -euo pipefail
cd "$(dirname "$0")"
export PATH="$HOME/.blood/bin:$PATH"
tools/setup.sh
dest="${1:-$HOME/Applications}/Bloodwork.app"
mkdir -p build "$dest/Contents/MacOS" "$dest/Contents/Resources"
# With names of functions, so crash reports can be read.
blood build bloodwork.main --symbols -o build/bloodwork
cat > "$dest/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>tools.needle.bloodwork</string>
<key>CFBundleName</key><string>Bloodwork</string>
<key>CFBundleIconFile</key><string>Bloodwork</string>
<key>CFBundleExecutable</key><string>bloodwork</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>1.3.0</string>
<key>CFBundleVersion</key><string>BUILD</string>
<key>LSMinimumSystemVersion</key><string>15.0</string>
<key>LSUIElement</key><true/>
<key>NSHighResolutionCapable</key><true/>
<key>SUFeedURL</key><string>https://github.com/needle-tools/bloodwork/releases/latest/download/appcast.xml</string>
<key>SUPublicEDKey</key><string>0ePtWcZ6NnYprSdpIn92xhf37/A5D4qa9gVP3ls7XIE=</string>
<key>SUEnableAutomaticChecks</key><true/>
<key>SUAutomaticallyUpdate</key><true/>
<key>SUVerifyUpdateBeforeExtraction</key><true/>
</dict></plist>
PLIST
sed -i "" "s/BUILD/$(git rev-list --count HEAD)/" "$dest/Contents/Info.plist"
# Drawn by tools/make-icon.py.
cp tools/Bloodwork.icns "$dest/Contents/Resources/Bloodwork.icns"
cp .deps/model.bin "$dest/Contents/Resources/model.bin"
cp THIRD-PARTY.txt "$dest/Contents/Resources/THIRD-PARTY.txt"
rm -f "$dest/Contents/Resources/gpu-lexer-LICENSE"
# Knows what sessions are about, once its model is there.
cp .deps/meaning "$dest/Contents/MacOS/meaning.new"
mv "$dest/Contents/MacOS/meaning.new" "$dest/Contents/MacOS/meaning"
# Updates the app.
sparkle="$dest/Contents/Frameworks/Sparkle.framework"
rm -rf "$sparkle"
mkdir -p "$dest/Contents/Frameworks"
cp -R .deps/sparkle/Sparkle.framework "$sparkle"
# Replaced in one step, so a running copy keeps its own file.
cp build/bloodwork "$dest/Contents/MacOS/bloodwork.new"
mv "$dest/Contents/MacOS/bloodwork.new" "$dest/Contents/MacOS/bloodwork"
# Needle's Developer ID when this Mac has it, so folder permissions outlive a rebuild.
identity="$(security find-identity -v -p codesigning | sed -n 's/.*"\(Developer ID Application: Needle Tools GmbH ([A-Z0-9]*)\)"$/\1/p' | head -1)"
identity="${BLOODWORK_IDENTITY:-${identity:--}}"
stamp=--timestamp
[ "$identity" = - ] && stamp=--timestamp=none
# From the inside out.
for part in "$sparkle/Versions/B/Autoupdate" "$sparkle/Versions/B/Updater.app" "$sparkle" "$dest/Contents/MacOS/meaning" "$dest"; do
  codesign --force --options runtime "$stamp" --sign "$identity" "$part"
done
echo "Installed $dest"
if [ -n "${BLOODWORK_NOTARY:-}" ]; then
  zip=build/Bloodwork.zip
  ditto -c -k --keepParent "$dest" "$zip"
  xcrun notarytool submit "$zip" --keychain-profile "$BLOODWORK_NOTARY" --wait | tee build/notary.log
  # A refused app ends with success too, so the answer has to be read.
  grep -q 'status: Accepted' build/notary.log || { echo "Apple didn't accept it. See: xcrun notarytool log ID --keychain-profile $BLOODWORK_NOTARY"; exit 1; }
  xcrun stapler staple "$dest"
  spctl --assess --type execute -v "$dest"
  ditto -c -k --keepParent "$dest" "$zip"
  echo "Ready to share: $PWD/$zip"
fi
