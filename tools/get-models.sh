#!/bin/bash
# The macOS version of get-models.ps1: fetch the speech models (whisper.cpp) and the voice model
# (Spleeter with ONNX Runtime), and build whisper.cpp for Quest. Usage: tools/get-models.sh [folder of the clone]
set -euo pipefail
root="$(cd "${1:-$(dirname "$0")/..}" && pwd)"
work="$root/artifacts/whisper"; get="$root/artifacts/spleeter"
lib="$root/unreal/ThirdParty/Whisper"; onnx="$root/unreal/ThirdParty/Onnx"
models="$root/unreal/Content/Whisper"; voice="$root/unreal/Content/Spleeter"
sdk="${ANDROID_HOME:-$HOME/Library/Android/sdk}"
cmake="$(ls -d "$sdk"/cmake/*/bin/cmake | sort -V | tail -1)"
ndk="${NDKROOT:-$(ls -d "$sdk"/ndk/27.* | sort -V | tail -1)}"

pinned() { # url file sha256
    if [ ! -f "$2" ] || [ "$(shasum -a 256 "$2" | cut -d' ' -f1)" != "$3" ]; then
        mkdir -p "$(dirname "$2")"
        curl -fsSL --retry 3 -o "$2.part" "$1"
        [ "$(shasum -a 256 "$2.part" | cut -d' ' -f1)" = "$3" ] || { echo "$1 is not the expected file." >&2; return 1; }
        mv "$2.part" "$2"
    fi
    echo "Checked $(basename "$1")"
}
hub=https://huggingface.co/ggerganov/whisper.cpp/resolve/main
jobs=()
pinned "$hub/ggml-tiny.en-q5_1.bin" "$models/tiny.bin" c77c5766f1cef09b6b7d47f21b546cbddd4157886b3b5d6d4f709e91e66c7c2b & jobs+=($!)
pinned "$hub/ggml-base.en-q5_1.bin" "$models/base.bin" 4baf70dd0d7c4247ba2b81fafd9c01005ac77c2f9ef064e00dcf195d0e2fdd2f & jobs+=($!)
pinned https://github.com/ggml-org/whisper.cpp/archive/refs/tags/v1.9.6.tar.gz "$work/src.tgz" 7ab15dc88022d2425ad94dcffd8abbf1b6d7018089b4e48d6b40780738e0b445 & jobs+=($!)
pinned https://github.com/k2-fsa/sherpa-onnx/releases/download/source-separation-models/sherpa-onnx-spleeter-2stems-fp16.tar.bz2 "$get/spleeter.tar.bz2" d54561979bd2e08a51e7dbd99ac36bb47564e089eefd403636dbca93e811bba2 & jobs+=($!)
pinned https://repo1.maven.org/maven2/com/microsoft/onnxruntime/onnxruntime-android/1.24.3/onnxruntime-android-1.24.3.aar "$get/ort.aar" 67397e4a970e75617f765d2015ceaf911917e1d822276cfb5792744e8085cbce & jobs+=($!)
for job in "${jobs[@]}"; do wait "$job"; done

mkdir -p "$work/src" "$lib/include" "$lib/Android" "$get/model" "$get/ort" "$onnx/include" "$onnx/arm64-v8a" "$voice"
tar -xzf "$work/src.tgz" -C "$work/src" --strip-components=1
# Every Quest that Crossfade supports has these ARM instructions.
"$cmake" -S "$work/src" -B "$work/android" -G Ninja -DCMAKE_MAKE_PROGRAM="$(dirname "$cmake")/ninja" \
    -DCMAKE_TOOLCHAIN_FILE="$ndk/build/cmake/android.toolchain.cmake" -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 \
    -DANDROID_STL=c++_static -DCMAKE_BUILD_TYPE=Release -DGGML_CPU_ARM_ARCH=armv8.2-a+dotprod+fp16 \
    -DBUILD_SHARED_LIBS=OFF -DWHISPER_BUILD_TESTS=OFF -DWHISPER_BUILD_EXAMPLES=OFF -DWHISPER_BUILD_SERVER=OFF \
    -DGGML_OPENMP=OFF -DGGML_NATIVE=OFF -DGGML_CCACHE=OFF > "$work/build.log"
"$cmake" --build "$work/android" -j 8 >> "$work/build.log"
find "$work/android" -name '*.a' -exec cp {} "$lib/Android/" \;
cp "$work"/src/include/*.h "$work"/src/ggml/include/*.h "$lib/include/"
cp "$work/src/LICENSE" "$lib/LICENSE"

tar -xf "$get/spleeter.tar.bz2" -C "$get/model"
unzip -qo "$get/ort.aar" -d "$get/ort"
cp "$get"/model/*/vocals.fp16.onnx "$voice/voice.onnx"
cp "$get"/model/*/accompaniment.fp16.onnx "$voice/music.onnx"
cp "$get/ort/headers/onnxruntime_c_api.h" "$get/ort/headers/onnxruntime_ep_c_api.h" "$onnx/include/"
cp "$get/ort/jni/arm64-v8a/libonnxruntime.so" "$onnx/arm64-v8a/"
echo 'The models are ready.'
