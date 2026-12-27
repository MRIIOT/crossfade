param([string]$Serial)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$url = 'http://localhost:5173/'

function Find-AndroidBridge {
    $command = Get-Command adb.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1
    if ($command) { return $command.Source }
    foreach ($sdk in @($env:ANDROID_HOME, $env:ANDROID_SDK_ROOT, "$env:LOCALAPPDATA\Android\Sdk")) {
        if (!$sdk) { continue }
        $path = Join-Path $sdk 'platform-tools\adb.exe'
        if (Test-Path -LiteralPath $path -PathType Leaf) { return $path }
    }
    throw 'Install Android SDK Platform-Tools and add its folder to PATH. See docs/quest.md.'
}

if (!(Get-Command node.exe -CommandType Application -ErrorAction SilentlyContinue)) {
    throw 'Install Node.js with npm, then reopen PowerShell.'
}
foreach ($file in @('node_modules\vite\bin\vite.js', 'node_modules\three\package.json')) {
    if (!(Test-Path -LiteralPath (Join-Path $root $file) -PathType Leaf)) {
        throw "Missing dependencies. Run npm.cmd install in $root first."
    }
}

$adb = Find-AndroidBridge
$listing = & $adb devices
if ($LASTEXITCODE -ne 0) { throw 'adb devices failed. Check Android SDK Platform-Tools.' }
$devices = @{}
foreach ($line in $listing) {
    if ($line -match '^(\S+)\t(\S+)') { $devices[$Matches[1]] = $Matches[2] }
}
if (!$devices.Count) { throw 'Connect your Quest by USB and enable Developer Mode. See docs/quest.md.' }
if (!$Serial) {
    if ($devices.Count -gt 1) {
        throw "Multiple Android devices. Choose one with -Serial. Connected devices: $($devices.Keys -join ', ')"
    }
    $Serial = @($devices.Keys)[0]
}
if (!$devices.ContainsKey($Serial)) { throw "No device with serial $Serial. Check adb devices." }
if ($devices[$Serial] -eq 'unauthorized') { throw 'Allow USB debugging inside the headset, then try again.' }
if ($devices[$Serial] -ne 'device') { throw "Device $Serial is $($devices[$Serial]). Reconnect it and retry." }

# Reuse an identical tunnel, and never replace a different one.
$routes = & $adb -s $Serial reverse --list
if ($LASTEXITCODE -ne 0) { throw 'Could not inspect the adb reverse tunnels.' }
$mapped = $routes -match '(^|\s)tcp:5173\s+tcp:5173\s*$'
$created = $false
$ready = $false
Push-Location -LiteralPath $root
try {
    # Keep Vite in the foreground so Ctrl+C stops it and startup errors stay visible.
    & node.exe node_modules\vite\bin\vite.js --host 127.0.0.1 --port 5173 --strictPort --clearScreen false |
        ForEach-Object {
            Write-Host $_
            $line = $_ -replace "$([char]27)\[[0-9;]*m", ''
            if (!$ready -and $line.Contains('http://127.0.0.1:5173/')) {
                $ready = $true
                if (!$mapped) {
                    & $adb -s $Serial reverse --no-rebind tcp:5173 tcp:5173
                    if ($LASTEXITCODE -ne 0) { throw 'Could not map port 5173. Check adb reverse --list.' }
                    $created = $true
                }
                Write-Host "Opening Quest Browser on $Serial. If it does not open, visit $url in the headset."
                Write-Host 'Keep USB connected. Press Ctrl+C here to stop.'
                & $adb -s $Serial shell am start -a android.intent.action.VIEW -d $url -p com.oculus.browser
                if ($LASTEXITCODE -ne 0) { Write-Warning "Open $url manually in Quest Browser." }
            }
        }
    if ($LASTEXITCODE -ne 0 -or !$ready) { throw 'Vite did not run successfully. Check the output above.' }
} finally {
    Pop-Location
    if ($created) { & $adb -s $Serial reverse --remove tcp:5173 }
}
