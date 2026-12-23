# -Release builds against the deployed server; the default uses the development server.
param([switch]$Release)

$adb = "$env:LOCALAPPDATA\Android\Sdk\platform-tools\adb.exe"
$emu = "$env:LOCALAPPDATA\Android\Sdk\emulator\emulator.exe"
$gradle = "$env:USERPROFILE\.gradle\gradle-9.2.1\bin\gradle.bat"

if (-not (& $adb devices | Select-String "emulator-")) {
    Start-Process $emu -ArgumentList "-avd Medium_Phone_API_37.0 -gpu angle_indirect"
    & $adb wait-for-device
    while ((& $adb shell getprop sys.boot_completed).Trim() -ne "1") {
        Start-Sleep -Seconds 2
    }
}

$task = if ($Release) { "installRelease" } else { "installDebug" }
& $gradle $task
if ($LASTEXITCODE -eq 0) {
    & $adb shell am start -n com.example.myapplication/.MainActivity
}
