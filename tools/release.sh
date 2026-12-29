#!/bin/bash
# Makes everything a release needs in build/release: the app, its checksum, the notes from the changelog,
# the feed that tells installed copies about it, and the Homebrew cask. The symbols for reading crash
# reports go to build/symbols, because they have this Mac's paths in them.
#
# To release: raise the version in app.sh, date its entry in CHANGELOG.md, and push to the `release`
# branch. .github/workflows/release.yml runs this there. By hand:
#
#   tools/release.sh --rehearse             everything but Apple. Nobody else's Mac opens the result.
#   BLOODWORK_NOTARY=PROFILE tools/release.sh    the real thing, notarized by Apple. Publishes nothing.
#   tools/release.sh --publish              puts what the real thing made on GitHub
#
# The workflow needs these secrets: MACOS_CERTIFICATE (Needle's Developer ID as .p12, in base64),
# MACOS_CERTIFICATE_PASSWORD, APPLE_ID, APPLE_APP_PASSWORD (from account.apple.com) and SPARKLE_KEY
# (from `generate_keys --account needle-tools -x FILE`).
set -euo pipefail
cd "$(dirname "$0")/.."
repo="${BLOODWORK_REPO:-needle-tools/bloodwork}"
stop() { echo "$1" >&2; exit 1; }

rehearse= only=
case "${1:-}" in
  '') ;;
  --rehearse) rehearse=1 ;;
  --check | --version | --publish) only="${1#--}" ;;
  *) stop "No such option: $1" ;;
esac
if [ -z "$rehearse$only" ]; then
  [ -n "${BLOODWORK_NOTARY:-}" ] || stop "Set BLOODWORK_NOTARY to a login saved with: xcrun notarytool store-credentials NAME"
  [ -z "$(git status --porcelain -- .)" ] || stop "There are changes that aren't committed."
fi
out=build/release
version="$(sed -n 's/.*<key>CFBundleShortVersionString<\/key><string>\(.*\)<\/string>.*/\1/p' app.sh)"
head="$(grep -m1 "^## $version – " CHANGELOG.md)" || stop "CHANGELOG.md has no entry for $version."
[ "$only" != version ] || { echo "$version"; exit 0; }
topic="${head##* – }"
[ -n "$rehearse" ] || [[ "$head" =~ ^"## $version – "20[0-9]{2}-[0-9]{2}-[0-9]{2}" – " ]] || stop "The changelog entry needs its date: $head"

[ "$only" != check ] || { echo "$version can be released."; exit 0; }
name="Bloodwork-macos-arm64-$version"
if [ "$only" = publish ]; then
  # A rehearsal has no mark of Apple's, and one from an older commit isn't this version.
  [ "$(cat "$out/notarized" 2>/dev/null)" = "$(git rev-parse HEAD)" ] || stop "Run it without --publish first, so there's a notarized build of this commit."
  gh release create "v$version" -R "$repo" --target "$(git rev-parse HEAD)" --title "Bloodwork $version – $topic" \
    --notes-file "$out/notes.md" "$out/$name.zip" "$out/SHA256SUMS" "$out/appcast.xml" "$out/bloodwork.rb"
  exit 0
fi

rm -rf "$out"
mkdir -p "$out/app"
if [ -n "$rehearse" ]; then BLOODWORK_NOTARY= ./app.sh "$out/app"; else ./app.sh "$out/app"; fi
app="$out/app/Bloodwork.app"
codesign --verify --strict "$app"
ditto -c -k --keepParent "$app" "$out/$name.zip"
mkdir -p build/symbols
ditto -c -k --keepParent build/bloodwork.dSYM "build/symbols/$name.dSYM.zip"
(cd "$out" && shasum -a 256 "$name.zip" > SHA256SUMS)
# What's between this version's heading and the next one.
awk -v v="## $version – " 'index($0, "## ") == 1 { on = index($0, v) == 1; next } on' CHANGELOG.md | sed '/./,$!d' > "$out/notes.md"
# Installed copies refuse an update that isn't signed with Needle's key. It's in SPARKLE_KEY or the keychain.
feed="$(mktemp -d)"
cp "$out/$name.zip" "$feed/"
cp "$out/notes.md" "$feed/$name.md"
appcast() {
  .deps/sparkle/bin/generate_appcast "$@" --embed-release-notes --maximum-deltas 0 \
    --download-url-prefix "https://github.com/$repo/releases/download/v$version/" --link "https://github.com/$repo" "$feed"
}
if [ -n "${SPARKLE_KEY:-}" ]; then appcast --ed-key-file - <<< "$SPARKLE_KEY"
elif .deps/sparkle/bin/generate_keys --account needle-tools -p >/dev/null 2>&1; then appcast --account needle-tools
elif [ -n "$rehearse" ]; then echo "No key for updates here, so this rehearsal has no feed."; feed=
fi
if [ -n "$feed" ]; then
  grep -q 'sparkle:edSignature=' "$feed/appcast.xml" || stop "The update isn't signed. Is the right key there?"
  mv "$feed/appcast.xml" "$out/appcast.xml"
  rm -r "$feed"
fi
cat > "$out/bloodwork.rb" <<RUBY
cask "bloodwork" do
  version "$version"
  sha256 "$(cut -d' ' -f1 "$out/SHA256SUMS")"

  url "https://github.com/$repo/releases/download/v#{version}/Bloodwork-macos-arm64-#{version}.zip"
  name "Bloodwork"
  desc "Map of projects and disk growth, with sessions of coding agents"
  homepage "https://github.com/$repo"

  auto_updates true
  depends_on arch: :arm64
  depends_on macos: :sequoia

  app "Bloodwork.app"

  uninstall quit: "tools.needle.bloodwork"

  zap trash: [
    "~/Library/Application Support/Bloodwork",
    "~/Library/Caches/tools.needle.bloodwork",
    "~/Library/Preferences/tools.needle.bloodwork.plist",
  ]
end
RUBY
rm -rf "$out/app"
echo
(cd "$out" && ls -lh | awk 'NR > 1 { print $5, $9 }')
[ -z "$rehearse" ] || { echo "Only a rehearsal: Apple hasn't seen this one, so don't publish it."; exit 0; }
git rev-parse HEAD > "$out/notarized"
echo "Ready, and nothing is published. tools/release.sh --publish does that."
