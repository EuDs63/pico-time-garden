# Update the single attached Space Pro with the locally signed build.
[CmdletBinding(SupportsShouldProcess)]
param()
$ErrorActionPreference='Stop'
$adb="$PSScriptRoot/../.tools/platform-tools/adb.exe"
if (!(Test-Path $adb)) { $adb="$PSScriptRoot/.tools/platform-tools/adb.exe" }
if (!(Test-Path $adb)) { $adb=(Get-Command adb.exe -ErrorAction Stop).Source }
$apk="$PSScriptRoot/TimeGarden.apk"
if (!(Test-Path $apk)) { throw "First run ./build.ps1" }
$targets=@(& $adb devices -l | ForEach-Object {
    if ($_ -match '^(\S+)\s+device\s+.*\bmodel:B3110\b') { $Matches[1] }
})
if ($targets.Count -ne 1) {throw "Expected exactly one authorized PICO B3110. Found $($targets.Count)."}
$device=$targets[0]
if ($PSCmdlet.ShouldProcess('PICO Space Pro','Install and launch TimeGarden')) {
    & $adb -s $device install --no-incremental -r $apk
    if ($LASTEXITCODE -ne 0) {throw 'Installation failed. The existing install has not been removed.'}
    $remote = (& $adb -s $device shell pm path com.euds.timegarden).Trim()
    if ($remote -notmatch '^package:(/data/app/[^ ]+/base\.apk)$') {throw 'Cannot locate the installed package'}
    $hash = (& $adb -s $device shell sha256sum $Matches[1]).Split(' ')[0]
    if ($hash -ne (Get-FileHash -LiteralPath $apk -Algorithm SHA256).Hash) {throw 'APK checksum mismatch'}
    Write-Output "Verified TimeGarden.apk ($hash)"
    & $adb -s $device shell am start -W -n com.euds.timegarden/.TimeGardenActivity
    if ($LASTEXITCODE -ne 0) {throw 'Launch failed'}
    $appId = & $adb -s $device shell pidof com.euds.timegarden
    if (!$appId) {Write-Warning 'Launch is pending. Put on the headset and open the app in your library.'}
}
