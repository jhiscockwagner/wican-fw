# Build the WiCAN firmware for the WeAct ESP32-C5 CAN-FD DevBoard V1 (Windows PowerShell).
# Run from an "ESP-IDF 5.5 PowerShell" (or after running export.ps1).
# Usage:  .\tools\weact_c5\build.ps1 [clean]
$ErrorActionPreference = "Stop"
Set-Location (Join-Path $PSScriptRoot "..\..")

$BuildDir = "build_c5"
$env:WICAN_BOARD = "weact_esp32c5_canfd"

$IdfArgs = @("-B", $BuildDir,
             "-DSDKCONFIG=$(Join-Path $PWD 'sdkconfig.weact_c5')",
             "-DSDKCONFIG_DEFAULTS=$(Join-Path $PWD 'sdkconfig.defaults.weact_esp32c5')",
             "-DWICAN_BOARD=$($env:WICAN_BOARD)")

if ($args.Count -gt 0 -and $args[0] -eq "clean") {
    Remove-Item -Recurse -Force $BuildDir, "sdkconfig.weact_c5" -ErrorAction SilentlyContinue
}

if (-not (Test-Path "$BuildDir\CMakeCache.txt")) {
    idf.py @IdfArgs set-target esp32c5
    if ($LASTEXITCODE -ne 0) { throw "set-target failed" }
}
idf.py @IdfArgs build
if ($LASTEXITCODE -ne 0) { throw "build failed" }

Push-Location $BuildDir
esptool.py --chip esp32c5 merge_bin -o ..\wican-weact-c5-merged.bin "@flash_args"
if ($LASTEXITCODE -ne 0) { throw "merge_bin failed" }
Pop-Location
Copy-Item wican-weact-c5-merged.bin web-flasher\wican-weact-c5-merged.bin -Force

Write-Host "Done: $PWD\wican-weact-c5-merged.bin (flash at 0x0)"
