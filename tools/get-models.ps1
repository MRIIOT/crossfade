# Fetch the speech models (whisper.cpp) and the voice model (Spleeter with ONNX Runtime).
# Without them the game still builds, but without lyrics, the swear filter and karaoke.
param([switch]$Force)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = Split-Path -Parent $PSScriptRoot
$work = "$root\artifacts\whisper"
$lib = "$root\unreal\ThirdParty\Whisper"
$models = "$root\unreal\Content\Whisper"
$sdk = @($env:ANDROID_HOME, "$env:LOCALAPPDATA\Android\Sdk") | Where-Object { $_ -and (Test-Path "$_\cmake") } | Select-Object -First 1
if (!$sdk) { throw 'Install the Android SDK with CMake and the NDK.' }
$cmake = (Get-ChildItem "$sdk\cmake\*\bin\cmake.exe" | Sort-Object FullName | Select-Object -Last 1).FullName
$ninja = Join-Path (Split-Path $cmake) 'ninja.exe'
$ndk = (Get-ChildItem "$sdk\ndk" -Directory | Sort-Object Name | Select-Object -Last 1).FullName

function Get-Pinned { param([string]$Url, [string]$File, [string]$Hash)
    if (!(Test-Path $File) -or (Get-FileHash $File).Hash -ne $Hash) {
        New-Item -ItemType Directory -Force (Split-Path $File) | Out-Null
        Invoke-WebRequest $Url -OutFile $File
        if ((Get-FileHash $File).Hash -ne $Hash) { Remove-Item $File; throw "$Url is not the expected file." }
    }
}
$hub = 'https://huggingface.co/ggerganov/whisper.cpp/resolve/main'
Get-Pinned "$hub/ggml-tiny.en-q5_1.bin" "$models\tiny.bin" 'c77c5766f1cef09b6b7d47f21b546cbddd4157886b3b5d6d4f709e91e66c7c2b'
Get-Pinned "$hub/ggml-base.en-q5_1.bin" "$models\base.bin" '4baf70dd0d7c4247ba2b81fafd9c01005ac77c2f9ef064e00dcf195d0e2fdd2f'
Get-Pinned 'https://github.com/ggml-org/whisper.cpp/archive/refs/tags/v1.9.6.tar.gz' "$work\src.tgz" '7ab15dc88022d2425ad94dcffd8abbf1b6d7018089b4e48d6b40780738e0b445'

if ($Force -or !(Test-Path "$lib\Android\libwhisper.a") -or !(Test-Path "$lib\Win64\whisper.lib")) {
    New-Item -ItemType Directory -Force "$work\src", "$lib\include", "$lib\Win64", "$lib\Android" | Out-Null
    # The tar that comes with Windows. Git's would read C: as a host name.
    & "$env:SystemRoot\System32\tar.exe" -xzf "$work\src.tgz" -C "$work\src" --strip-components=1
    if ($LASTEXITCODE) { throw 'Could not unpack whisper.cpp.' }
    $common = @('-S', "$work\src", '-DBUILD_SHARED_LIBS=OFF', '-DWHISPER_BUILD_TESTS=OFF', '-DWHISPER_BUILD_EXAMPLES=OFF',
        '-DWHISPER_BUILD_SERVER=OFF', '-DGGML_OPENMP=OFF', '-DGGML_NATIVE=OFF', '-DGGML_CCACHE=OFF')
    # Every Quest that Crossfade supports has these ARM instructions.
    & $cmake @common -B "$work\android" -G Ninja "-DCMAKE_MAKE_PROGRAM=$ninja" "-DCMAKE_TOOLCHAIN_FILE=$ndk\build\cmake\android.toolchain.cmake" `
        -DANDROID_ABI=arm64-v8a -DANDROID_PLATFORM=android-29 -DANDROID_STL=c++_static -DCMAKE_BUILD_TYPE=Release '-DGGML_CPU_ARM_ARCH=armv8.2-a+dotprod+fp16'
    if (!$LASTEXITCODE) { & $cmake --build "$work\android" -j 8 }
    if ($LASTEXITCODE) { throw 'Building whisper.cpp for Quest failed.' }
    & $cmake @common -B "$work\win" -G 'Visual Studio 17 2022' -A x64
    if (!$LASTEXITCODE) { & $cmake --build "$work\win" --config Release -j 8 }
    if ($LASTEXITCODE) { throw 'Building whisper.cpp for Windows failed.' }
    Get-ChildItem -Recurse "$work\android" -Filter *.a | Copy-Item -Destination "$lib\Android" -Force
    Get-ChildItem -Recurse "$work\win" -Filter *.lib | Copy-Item -Destination "$lib\Win64" -Force
    Copy-Item "$work\src\include\*.h", "$work\src\ggml\include\*.h" "$lib\include" -Force
    Copy-Item "$work\src\LICENSE" "$lib\LICENSE" -Force
}

$onnx = "$root\unreal\ThirdParty\Onnx"
$voice = "$root\unreal\Content\Spleeter"
if ($Force -or !(Test-Path "$onnx\arm64-v8a\libonnxruntime.so") -or !(Test-Path "$voice\voice.onnx") -or !(Test-Path "$voice\music.onnx")) {
    $get = "$root\artifacts\spleeter"
    Get-Pinned 'https://github.com/k2-fsa/sherpa-onnx/releases/download/source-separation-models/sherpa-onnx-spleeter-2stems-fp16.tar.bz2' "$get\spleeter.tar.bz2" 'd54561979bd2e08a51e7dbd99ac36bb47564e089eefd403636dbca93e811bba2'
    Get-Pinned 'https://repo1.maven.org/maven2/com/microsoft/onnxruntime/onnxruntime-android/1.24.3/onnxruntime-android-1.24.3.aar' "$get\ort.aar" '67397e4a970e75617f765d2015ceaf911917e1d822276cfb5792744e8085cbce'
    New-Item -ItemType Directory -Force "$get\model", "$get\ort", "$onnx\include", "$onnx\arm64-v8a", $voice | Out-Null
    & "$env:SystemRoot\System32\tar.exe" -xf "$get\spleeter.tar.bz2" -C "$get\model"
    if (!$LASTEXITCODE) { & "$env:SystemRoot\System32\tar.exe" -xf "$get\ort.aar" -C "$get\ort" }
    if ($LASTEXITCODE) { throw 'Could not unpack the voice model.' }
    Copy-Item "$get\model\*\vocals.fp16.onnx" "$voice\voice.onnx" -Force
    Copy-Item "$get\model\*\accompaniment.fp16.onnx" "$voice\music.onnx" -Force
    Copy-Item "$get\ort\headers\onnxruntime_c_api.h", "$get\ort\headers\onnxruntime_ep_c_api.h" "$onnx\include" -Force
    Copy-Item "$get\ort\jni\arm64-v8a\libonnxruntime.so" "$onnx\arm64-v8a" -Force
}
Write-Host 'The models are ready.'
