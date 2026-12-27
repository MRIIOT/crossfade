# Build a signed debug APK with the Android SDK alone. -Install puts it on a connected Quest.
param([switch]$Install, [string]$Serial)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $false
$root = Split-Path -Parent $PSScriptRoot
$sdk = @($env:ANDROID_HOME, $env:ANDROID_SDK_ROOT, "$env:LOCALAPPDATA\Android\Sdk") |
    Where-Object { $_ -and (Test-Path "$_\build-tools") } | Select-Object -First 1
if (!$sdk) { throw 'Install the Android SDK with build-tools and a platform.' }
$tools = (Get-ChildItem "$sdk\build-tools" -Directory | Sort-Object { [version]$_.Name } | Select-Object -Last 1).FullName
$platform = (Get-ChildItem "$sdk\platforms" -Directory |
    Sort-Object { [version](($_.Name -replace 'android-', '') + $(if ($_.Name -match '\.') { '' } else { '.0' })) } |
    Select-Object -Last 1).FullName + '\android.jar'
$app = "$root\android"
$out = "$app\build"
$apk = "$out\jigga.apk"
function Invoke-Tool { param([string]$Exe, [string[]]$List)
    & $Exe @List
    if ($LASTEXITCODE -ne 0) { throw "$(Split-Path -Leaf $Exe) failed." }
}

Push-Location $root
try {
    Invoke-Tool 'npm.cmd' @('run', 'build')
    if (Test-Path $out) { Remove-Item -Recurse -Force $out }
    New-Item -ItemType Directory -Force "$out\assets\www", "$out\gen", "$out\classes" | Out-Null
    Copy-Item -Recurse "$root\dist\*" "$out\assets\www"
    Invoke-Tool "$tools\aapt2.exe" @('compile', '--dir', "$app\res", '-o', "$out\res.zip")
    Invoke-Tool "$tools\aapt2.exe" @('link', '-I', $platform, '--manifest', "$app\AndroidManifest.xml", '--java', "$out\gen", '-o', "$out\base.apk", "$out\res.zip")
    $sources = Get-ChildItem -Recurse -Filter *.java "$app\src", "$out\gen" | ForEach-Object FullName
    Invoke-Tool 'javac.exe' (@('-nowarn', '--release', '11', '-cp', $platform, '-d', "$out\classes") + $sources)
    $classes = Get-ChildItem -Recurse -Filter *.class "$out\classes" | ForEach-Object FullName
    Invoke-Tool "$tools\d8.bat" (@('--release', '--min-api', '29', '--lib', $platform, '--output', $out) + $classes)
    # jar writes forward slashes. aapt2 on Windows stores asset paths Android cannot open.
    Push-Location $out
    try { Invoke-Tool 'jar.exe' @('-uf', 'base.apk', 'classes.dex', 'assets') } finally { Pop-Location }
    Invoke-Tool "$tools\zipalign.exe" @('-f', '4', "$out\base.apk", "$out\aligned.apk")
    $key = "$HOME\.android\debug.keystore"
    if (!(Test-Path $key)) { throw "Missing $key. Android Studio or keytool can create it." }
    Invoke-Tool "$tools\apksigner.bat" @('sign', '--ks', $key, '--ks-pass', 'pass:android', '--out', $apk, "$out\aligned.apk")
    Invoke-Tool "$tools\apksigner.bat" @('verify', $apk)
    Write-Host "Built $apk"
    if ($Install) {
        $target = if ($Serial) { @('-s', $Serial) } else { @() }
        Invoke-Tool "$sdk\platform-tools\adb.exe" ($target + @('install', '-r', $apk))
    }
} finally { Pop-Location }
