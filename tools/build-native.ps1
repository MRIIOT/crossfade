# Package the native Unreal app for Quest. -Install puts it on a connected headset. -Content remakes the materials.
# -Distribution makes a release build, which can't be debugged. It needs a KeyStore in the Android settings.
param([switch]$Install, [switch]$Content, [switch]$Distribution, [string]$Serial, [string]$Unreal, [ValidateSet('Development', 'Shipping')][string]$Configuration = 'Development')
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = Split-Path -Parent $PSScriptRoot
$project = "$root\unreal\Jigga.uproject"
$engine = @($Unreal, "$HOME\Epic Games\UE_5.9", 'C:\Program Files\Epic Games\UE_5.9') |
    Where-Object { $_ -and (Test-Path "$_\Engine\Build\BatchFiles\RunUAT.bat") } | Select-Object -First 1
if (!$engine) { throw 'Install Unreal Engine 5.9 with Android support, or pass its folder with -Unreal.' }
function Invoke-Tool { param([string]$Exe, [string[]]$List)
    & $Exe @List
    if ($LASTEXITCODE -ne 0) { throw "$(Split-Path -Leaf $Exe) failed." }
}
if ($Content -or !(Test-Path "$root\unreal\Content\Jigga\M_Cube.uasset")) {
    Invoke-Tool "$engine\Engine\Build\BatchFiles\Build.bat" @('JiggaEditor', 'Win64', 'Development', "-Project=$project", '-WaitMutex')
    Invoke-Tool "$engine\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" @($project, '-run=pythonscript', "-script=$root\unreal\Scripts\make_content.py", '-AllowCommandletRendering', '-unattended', '-nosplash')
}
$out = "$root\unreal\Build\Quest"
Invoke-Tool "$engine\Engine\Build\BatchFiles\RunUAT.bat" (@('BuildCookRun', "-project=$project", '-platform=Android', '-cookflavor=ASTC',
    "-clientconfig=$Configuration", '-build', '-cook', '-stage', '-pak', '-package', '-archive', "-archivedirectory=$out", '-unattended', '-nop4', '-utf8output') + @(if ($Distribution) { '-distribution' }))
$apk = Get-ChildItem -Recurse $out -Filter *.apk | Sort-Object LastWriteTime | Select-Object -Last 1
if (!$apk) { throw 'Unreal finished without making an APK.' }
Write-Host "Built $($apk.FullName)"
if ($Install) {
    $sdk = @($env:ANDROID_HOME, "$env:LOCALAPPDATA\Android\Sdk") | Where-Object { $_ -and (Test-Path "$_\platform-tools\adb.exe") } | Select-Object -First 1
    $target = if ($Serial) { @('-s', $Serial) } else { @() }
    Invoke-Tool "$sdk\platform-tools\adb.exe" ($target + @('install', '-r', $apk.FullName))
    # Seed only the pinned track. Keep the player's saved music on upgrades.
    $starter = 'YTSave.to_YouTube_Media_xSCR9wkvvJE_Can-I-Get-A_007_256k.m4a'
    $music = '/sdcard/Android/data/com.jigga.game/files/Music'
    if (Test-Path -LiteralPath "$root\og_sounds\$starter") {
        Invoke-Tool "$sdk\platform-tools\adb.exe" ($target + @('shell', 'mkdir', '-p', $music))
        Invoke-Tool "$sdk\platform-tools\adb.exe" ($target + @('push', '--sync', "$root\og_sounds\$starter", "$music/"))
    } else {
        Write-Warning 'Can I Get A is missing from og_sounds. The install will keep any copy already on the headset.'
    }
}
