#!/bin/sh
# Fetches what the build needs: Blood's ui package at a fixed commit, patched to draw with WebGPU on
# macOS and Windows, and the wgpu-native library. Downloads go to .deps, and the patched packages to pkg/, where
# their manifests expect to be. Safe to run again; it does nothing when up to date.
set -eu
cd "$(dirname "$0")/.."

BLOOD_TAG=v0.0.30
BLOOD_COMMIT=c28f09053cb2fdabfd3bd6ee6aa8222ad3614309
case "$(uname -s)" in MINGW* | MSYS*) windows=1 ;; *) windows= ;; esac
python=python3
[ "$windows" ] && python=python
export PYTHONUTF8=1
WGPU_URL=https://github.com/gfx-rs/wgpu-native/releases/download/v29.0.1.1/wgpu-macos-aarch64-release.zip
WGPU_SHA=a5797a37b1adf720bcd5dcffb291edbbd5b7b14be0a3874c28e6393a655a7a3e
wgpu=libwgpu_native.a
if [ "$windows" ]; then
    WGPU_URL=https://github.com/gfx-rs/wgpu-native/releases/download/v29.0.1.1/wgpu-windows-x86_64-msvc-release.zip
    WGPU_SHA=7e67d7445c42aeb85e30f88930fd8d7d83ee769e3390aeb1ada75ebf3cf78132
    wgpu=wgpu_native.lib
fi
# Compiles the map for D3D12, where there's no Vulkan.
DXC_URL=https://github.com/microsoft/DirectXShaderCompiler/releases/download/v1.10.2611/dxc_2026_11_26.zip
DXC_SHA=c3a3a2ae487b80907671eb2b141749a875fe316f50de228d1bf20eb96374f113
MODEL_URL=https://huggingface.co/minishlab/potion-code-16M/resolve/1b0ff71095656b23306542bbad34a09109673720
WEIGHTS_SHA=ca6159081a6e96cebe4ad878e5e8437bfccc761e8db16223370149cd2faa6c0b
PIECES_SHA=8e84217af15e70e8127c855435fc3d8a4cd91d7bbe686f72e75f188118ec78ae
SPARKLE_URL=https://github.com/sparkle-project/Sparkle/releases/download/2.11.1/Sparkle-2.11.1.tar.xz
SPARKLE_SHA=d1ab0b72bb04127d1bc3c530a65521a69399149c772d18937e4b5a18a73ade98
LEXER_URL=https://registry.npmjs.org/gpu-lexer/-/gpu-lexer-0.0.7.tgz
LEXER_SHA=818a9ff6fbf40c8ed4aea552cb0f0e327f396066139e484c5386191d50f855ce

# For drawings on Windows, which has nothing in C that draws them.
NANOSVG=239e102ec2c691f2902e20ace2ed36ee4a35cfe6
ZSTD_URL=https://github.com/facebook/zstd/releases/download/v1.5.7/zstd-1.5.7.tar.gz
ZSTD_SHA=eb33e51f49a15e023950cd7825ca74a4a2b43db8354825ac24fc1b7ee09e6fa3
# llama.cpp v1.2.0
LLAMA_URL=https://github.com/ggml-org/llama.cpp/archive/7b923e60af99239b876f33c192b736623ab573cf.tar.gz
LLAMA_SHA=f9de435f3b356d0be32198a3db551c100dcf2f6a4c85afb9c0f69a986a422fc0

# Git for Windows has it under another name.
command -v shasum >/dev/null || shasum() { shift 2; sha256sum "$@"; }
stamp=$(cat tools/setup.sh ui-webgpu/* meaning/* | shasum -a 256 | cut -d' ' -f1)
[ "$(cat .deps/stamp 2>/dev/null || true)" = "$stamp" ] && exit 0

if [ "$(git -C .deps/blood rev-parse HEAD 2>/dev/null || true)" != "$BLOOD_COMMIT" ]; then
    rm -rf .deps/blood
    mkdir -p .deps
    git -c advice.detachedHead=false clone -q --depth 1 --branch "$BLOOD_TAG" --filter=blob:none --sparse https://github.com/anomalyco/blood .deps/blood
    [ "$(git -C .deps/blood rev-parse HEAD)" = "$BLOOD_COMMIT" ] || { echo "Blood $BLOOD_TAG isn't the expected commit" >&2; exit 1; }
fi
git -C .deps/blood sparse-checkout set pkg/ui pkg/abi pkg/verify pkg/syntax pkg/color pkg/gpu pkg/motion
ui=pkg/ui
if [ ! -f ".deps/wgpu/lib/$wgpu" ]; then
    mkdir -p .deps/wgpu
    curl -fsSL "$WGPU_URL" -o .deps/wgpu.zip
    echo "$WGPU_SHA  .deps/wgpu.zip" | shasum -a 256 -c - >/dev/null
    unzip -qo .deps/wgpu.zip -d .deps/wgpu
    rm .deps/wgpu.zip
fi
# The model that says what texts are about, packed to a quarter of its size.
if [ ! -f .deps/model.bin ]; then
    rm -rf .deps/model
    mkdir -p .deps/model
    curl -fsSL "$MODEL_URL/model.safetensors" -o .deps/model/model.safetensors
    curl -fsSL "$MODEL_URL/tokenizer.json" -o .deps/model/tokenizer.json
    (cd .deps/model && printf '%s  %s\n' "$WEIGHTS_SHA" model.safetensors "$PIECES_SHA" tokenizer.json | shasum -a 256 -c - >/dev/null)
    "$python" -I tools/pack-model.py .deps/model .deps/model.new
    mv .deps/model.new .deps/model.bin
    rm -rf .deps/model
fi
# The model that colours code: gpu-lexer's shader and weights.
if [ ! -f .deps/lexer/weights.bin ]; then
    rm -rf .deps/lexer
    mkdir -p .deps/lexer
    curl -fsSL "$LEXER_URL" -o .deps/lexer/package.tgz
    echo "$LEXER_SHA  .deps/lexer/package.tgz" | shasum -a 256 -c - >/dev/null
    tar xzf .deps/lexer/package.tgz -C .deps/lexer --strip-components 1 package/LICENSE package/dist/index.js
    "$python" -I tools/pack-lexer.py .deps/lexer/dist/index.js .deps/lexer/lexer.wgsl .deps/lexer/weights.new
    mv .deps/lexer/weights.new .deps/lexer/weights.bin
    rm -r .deps/lexer/package.tgz .deps/lexer/dist
fi
if [ ! -f .deps/nanosvg/nanosvgrast.h ]; then
    rm -rf .deps/nanosvg
    mkdir -p .deps/nanosvg
    for f in src/nanosvg.h src/nanosvgrast.h LICENSE.txt; do curl -fsSL "https://raw.githubusercontent.com/memononen/nanosvg/$NANOSVG/$f" -o ".deps/nanosvg/$(basename $f)"; done
    printf '%s  %s\n' e34fd5d084be106cea972d19ce5d27fd96d17ba89f8d06bdceee058420c8b2b0 .deps/nanosvg/nanosvg.h 79a9c5f4db19debf9f3a648a1589e96d92854f245a5cb4f3d823f263785234d8 .deps/nanosvg/nanosvgrast.h | shasum -a 256 -c - >/dev/null
fi
# Unpacks the transcripts that Codex has packed. Only the decoder, as one file.
if [ ! -f .deps/zstd/zstddeclib.c ]; then
    rm -rf .deps/zstd .deps/zstd.new
    mkdir -p .deps/zstd.new
    curl -fsSL "$ZSTD_URL" -o .deps/zstd.tar.gz
    echo "$ZSTD_SHA  .deps/zstd.tar.gz" | shasum -a 256 -c - >/dev/null
    tar xzf .deps/zstd.tar.gz -C .deps/zstd.new --strip-components 1 --exclude "zstd-*/tests"
    (cd .deps/zstd.new/build/single_file_libs && ./create_single_file_decoder.sh >/dev/null 2>&1)
    mkdir .deps/zstd
    mv .deps/zstd.new/build/single_file_libs/zstddeclib.c .deps/zstd.new/LICENSE .deps/zstd/
    rm -r .deps/zstd.new .deps/zstd.tar.gz
fi
# What updates the app, and the tools that sign an update. The parts for sandboxed apps aren't needed.
if [ ! "$windows" ] && [ ! -d .deps/sparkle/Sparkle.framework ]; then
    rm -rf .deps/sparkle .deps/sparkle.new
    mkdir -p .deps/sparkle.new
    curl -fsSL "$SPARKLE_URL" -o .deps/sparkle.tar.xz
    echo "$SPARKLE_SHA  .deps/sparkle.tar.xz" | shasum -a 256 -c - >/dev/null
    tar xf .deps/sparkle.tar.xz -C .deps/sparkle.new ./Sparkle.framework ./bin ./LICENSE
    rm .deps/sparkle.tar.xz
    for part in XPCServices Headers PrivateHeaders Modules; do rm -rf ".deps/sparkle.new/Sparkle.framework/$part" ".deps/sparkle.new/Sparkle.framework/Versions/B/$part"; done
    mv .deps/sparkle.new .deps/sparkle
fi
if [ "$windows" ] && [ ! -f .deps/dxc/dxcompiler.dll ]; then
    mkdir -p .deps/dxc
    curl -fsSL "$DXC_URL" -o .deps/dxc.zip
    echo "$DXC_SHA  .deps/dxc.zip" | shasum -a 256 -c - >/dev/null
    # It has backslashes in its paths, and unzip warns about those with a 1.
    unzip -qojd .deps/dxc .deps/dxc.zip '*x64?dxcompiler.dll' LICENSE-LLVM.txt || [ $? = 1 ]
    rm .deps/dxc.zip
fi
# What runs the language model for finding sessions: only the parts of llama.cpp that it needs, for this kind of Mac.
if [ ! -f .deps/llama/llama.h ]; then
    command -v cmake >/dev/null || { echo "This needs CMake" >&2; exit 1; }
    rm -rf .deps/llama .deps/llama.new
    mkdir -p .deps/llama.new/src
    curl -fsSL "$LLAMA_URL" -o .deps/llama.tar.gz
    echo "$LLAMA_SHA  .deps/llama.tar.gz" | shasum -a 256 -c - >/dev/null
    tar xzf .deps/llama.tar.gz -C .deps/llama.new/src --strip-components 1
    rm .deps/llama.tar.gz
    # On Windows, without files that would have to be installed first.
    if [ "$windows" ]; then set -- -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded -DCMAKE_POLICY_DEFAULT_CMP0091=NEW; else set -- -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0; fi
    cmake -S .deps/llama.new/src -B .deps/llama.new/build "$@" \
        -DBUILD_SHARED_LIBS=OFF -DGGML_NATIVE=OFF -DGGML_OPENMP=OFF -DGGML_METAL_EMBED_LIBRARY=ON \
        -DLLAMA_BUILD_COMMON=OFF -DLLAMA_BUILD_TESTS=OFF -DLLAMA_BUILD_TOOLS=OFF -DLLAMA_BUILD_EXAMPLES=OFF -DLLAMA_BUILD_SERVER=OFF >/dev/null
    cmake --build .deps/llama.new/build --config Release --target llama -j "$(sysctl -n hw.perflevel0.physicalcpu 2>/dev/null || nproc)" >/dev/null
    mkdir .deps/llama
    find .deps/llama.new/build \( -name '*.a' -o -name '*.lib' \) -exec cp {} .deps/llama/ \;
    cp .deps/llama.new/src/include/*.h .deps/llama.new/src/ggml/include/*.h .deps/llama.new/src/LICENSE .deps/llama/
    rm -rf .deps/llama.new
fi
if [ "$windows" ]; then
    clang++ -std=c++17 -O2 -D_CRT_SECURE_NO_WARNINGS -Wno-deprecated-declarations -I.deps/llama meaning/meaning.cpp .deps/llama/*.lib -ladvapi32 -lshell32 -o .deps/meaning.exe
else
c++ -std=c++17 -O2 -Wno-deprecated-declarations -mmacosx-version-min=15.0 -I.deps/llama meaning/meaning.cpp .deps/llama/libllama.a .deps/llama/libggml.a \
    .deps/llama/libggml-cpu.a .deps/llama/libggml-metal.a .deps/llama/libggml-blas.a .deps/llama/libggml-base.a \
    -framework Accelerate -framework Metal -framework MetalKit -framework Foundation -Wl,-dead_strip -o .deps/meaning
strip .deps/meaning
fi
# pkg/ is generated from the pinned checkout, so it's made again from scratch.
rm -rf pkg
mkdir pkg
cp -R .deps/blood/pkg/abi .deps/blood/pkg/ui .deps/blood/pkg/verify .deps/blood/pkg/syntax .deps/blood/pkg/color .deps/blood/pkg/gpu .deps/blood/pkg/motion pkg/
# Has programs of its own, which a package that others depend on can't have.
rm "$ui/app/guide_tests.blood"
mkdir -p "$ui/wgpu"
cp -R .deps/wgpu/include .deps/wgpu/lib "$ui/wgpu/"
rm -f "$ui/wgpu/lib/"*.dylib "$ui/wgpu/lib/"*.dll "$ui/wgpu/lib/"*.dll.lib "$ui/wgpu/lib/"*.pdb
cp ui-webgpu/*.m ui-webgpu/*.h ui-webgpu/drive.inc "$ui/mac/"
cp ui-webgpu/wgpu_win.c "$ui/win/"
"$python" ui-webgpu/patch.py "$ui"
# Tests draw without a window, so this tries what a window needs.
if [ ! "$windows" ]; then
    clang -x objective-c -fobjc-arc -I"$ui" -I"$ui/linux" -I"$ui/mac" ui-webgpu/window.check "$ui/mac/text_mac.m" -x c -std=c17 -w -I"$ui" -I"$ui/mac" -I"$ui/wgpu/include" "$ui/linux/wgpu_linux.c" -x none "$ui/wgpu/lib/$wgpu" \
        -framework Metal -framework QuartzCore -framework AppKit -framework CoreText -o .deps/window-check
    .deps/window-check || { echo "The patched ui package can't draw a window" >&2; exit 1; }
fi
echo "$stamp" > .deps/stamp
