# Check the native game's beat and block code on this PC, without Unreal.
# With -Songs, also compare the block patterns of the songs in a folder (needs ffmpeg).
param([string]$Songs, [ValidateSet('Easy', 'Normal', 'Hard')][string]$Level = 'Normal')
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = Split-Path -Parent $PSScriptRoot
$out = "$root\unreal\Intermediate\RhythmTest"
New-Item -ItemType Directory -Force $out | Out-Null
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (!(Test-Path $vswhere)) { throw 'Install Visual Studio Build Tools with C++.' }
$studio = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$studio) { throw 'Install the C++ tools for Visual Studio.' }
$core = "$root\unreal\Source\Jigga\Core"
Set-Content "$out\build.bat" @"
@call "$studio\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul
@cd /d "$out"
@cl /nologo /std:c++20 /O2 /EHsc /W4 "/I$core" "$root\unreal\Tests\rhythm.cpp" "$core\JiggaCore.cpp" "$core\JiggaPattern.cpp" /Fe:rhythm.exe
"@
& cmd /c "$out\build.bat"
if ($LASTEXITCODE -ne 0) { throw 'The rhythm code did not compile.' }
& "$out\rhythm.exe" test
if ($LASTEXITCODE -ne 0) { throw 'A rhythm check failed.' }
if ($Songs) {
    $files = foreach ($song in Get-ChildItem $Songs -File | Where-Object Extension -in '.mp3', '.m4a', '.wav', '.flac', '.ogg', '.opus', '.aac') {
        $pcm = "$out\$($song.BaseName -replace '^YTSave.*_Media_.{11}_' -replace '[^\w-]+', '_').f32"
        if (!(Test-Path $pcm)) { & ffmpeg -v error -i $song.FullName -vn -ac 2 -ar 44100 -f f32le $pcm }
        if ($LASTEXITCODE -ne 0) { throw "ffmpeg could not read $($song.Name)." }
        $pcm
    }
    & "$out\rhythm.exe" report @{ Easy = 0; Normal = 1; Hard = 2 }[$Level] @files
    if ($LASTEXITCODE -ne 0) { throw 'A song has blocks that are not playable.' }
}
