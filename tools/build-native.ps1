# Package the native Unreal app for Quest. -Install puts it on a connected headset. -Content remakes the materials.
# -Distribution makes a release build, which can't be debugged. It needs a KeyStore in the Android settings.
param([switch]$Install, [switch]$Content, [switch]$Distribution, [string]$Serial, [string]$Unreal, [ValidateSet('Development', 'Shipping')][string]$Configuration = 'Development')
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = Split-Path -Parent $PSScriptRoot
$project = "$root\unreal\Crossfade.uproject"
$engine = @($Unreal, "$HOME\Epic Games\UE_5.9", 'C:\Program Files\Epic Games\UE_5.9') |
    Where-Object { $_ -and (Test-Path "$_\Engine\Build\BatchFiles\RunUAT.bat") } | Select-Object -First 1
if (!$engine) { throw 'Install Unreal Engine 5.9 with Android support, or pass its folder with -Unreal.' }
function Invoke-Tool { param([string]$Exe, [string[]]$List)
    & $Exe @List
    if ($LASTEXITCODE -ne 0) { throw "$(Split-Path -Leaf $Exe) failed." }
}
if ($Content -or !(Test-Path "$root\unreal\Content\Crossfade\M_Cube.uasset")) {
    Invoke-Tool "$engine\Engine\Build\BatchFiles\Build.bat" @('CrossfadeEditor', 'Win64', 'Development', "-Project=$project", '-WaitMutex')
    Invoke-Tool "$engine\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" @($project, '-run=pythonscript', "-script=$root\unreal\Scripts\make_content.py", '-AllowCommandletRendering', '-unattended', '-nosplash')
}
$out = "$root\unreal\Build\Quest"
Invoke-Tool "$engine\Engine\Build\BatchFiles\RunUAT.bat" (@('BuildCookRun', "-project=$project", '-platform=Android', '-cookflavor=ASTC',
    "-clientconfig=$Configuration", '-build', '-cook', '-stage', '-pak', '-package', '-archive', "-archivedirectory=$out", '-unattended', '-nop4', '-utf8output') + @(if ($Distribution) { '-distribution' }))
# The archive can also contain earlier projects, other configurations and Unreal's file server.
$targetName = [System.IO.Path]::GetFileNameWithoutExtension($project)
if ($Configuration -eq 'Shipping') { $targetName += '-Android-Shipping' }
$apk = Get-ChildItem -LiteralPath $out -Recurse -File -Filter "$targetName*.apk" |
    Where-Object { $_.Name -in "$targetName-arm64.apk", "$targetName.apk" } |
    Sort-Object LastWriteTimeUtc -Descending | Select-Object -First 1
if (!$apk) { throw "Could not find the $targetName APK in $out." }
Write-Host "Built $($apk.FullName)"
if ($Install) {
    $sdk = @($env:ANDROID_HOME, "$env:LOCALAPPDATA\Android\Sdk") | Where-Object { $_ -and (Test-Path "$_\platform-tools\adb.exe") } | Select-Object -First 1
    $target = if ($Serial) { @('-s', $Serial) } else { @() }
    Invoke-Tool "$sdk\platform-tools\adb.exe" ($target + @('install', '-r', $apk.FullName))
}
