#Requires -Version 5.1
<#
.SYNOPSIS
    Cleans build artifacts for WS.firmware.
.DESCRIPTION
    Removes EDK II build output for WS.firmware. Does NOT delete source code.
#>

$ErrorActionPreference = "Stop"

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$WsFirmwareRoot = Split-Path -Parent $ScriptDir
$Edk2Root = Join-Path (Split-Path -Parent $WsFirmwareRoot) "edk2"

Write-Host "========================================" -ForegroundColor Cyan
Write-Host "  WS.firmware Clean" -ForegroundColor Cyan
Write-Host "========================================" -ForegroundColor Cyan
Write-Host ""

# Clean EDK II build output for WS.firmware
$buildDir = Join-Path $Edk2Root "Build\WSFirmwareQemu"
if (Test-Path $buildDir) {
    Write-Host "Removing: $buildDir" -ForegroundColor Yellow
    Remove-Item -Recurse -Force $buildDir
    Write-Host "[OK] Build directory removed" -ForegroundColor Green
} else {
    Write-Host "[OK] No build artifacts to clean" -ForegroundColor Green
}

# Clean Conf directory in EDK II (generated files)
$confDir = Join-Path $Edk2Root "Conf"
if (Test-Path $confDir) {
    $confFiles = Get-ChildItem $confDir -File -ErrorAction SilentlyContinue |
                 Where-Object { $_.Name -in @("target.txt", "tools_def.txt", "build_rule.txt") }
    foreach ($f in $confFiles) {
        Write-Host "Removing: $($f.Name)" -ForegroundColor Yellow
        Remove-Item -Force $f.FullName
    }
}

Write-Host ""
Write-Host "========================================" -ForegroundColor Green
Write-Host "  Clean complete!" -ForegroundColor Green
Write-Host "========================================" -ForegroundColor Green
Write-Host ""
Write-Host "To rebuild: .\Scripts\build.ps1"
