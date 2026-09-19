#Requires -Version 5.1
<#
.SYNOPSIS
    Build script for WS.firmware on Windows.
.DESCRIPTION
    Builds the WS.firmware platform for QEMU x86_64 using EDK II GCC5 toolchain.
#>

$ErrorActionPreference = "Stop"

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$WsFirmwareRoot = Split-Path -Parent $ScriptDir
$Edk2Root = Join-Path (Split-Path -Parent $WsFirmwareRoot) "edk2"
$BuildTarget = if ($args[0]) { $args[0] } else { "DEBUG" }
$BuildArch = "X64"
$ToolChain = "GCC5"

Write-Host "========================================" -ForegroundColor Cyan
Write-Host "  WS.firmware Build" -ForegroundColor Cyan
Write-Host "========================================" -ForegroundColor Cyan
Write-Host "Target:  $BuildTarget"
Write-Host "Arch:    $BuildArch"
Write-Host "Toolchain: $ToolChain"
Write-Host ""

# Verify EDK II exists
if (-not (Test-Path $Edk2Root)) {
    Write-Host "ERROR: EDK II not found at $Edk2Root" -ForegroundColor Red
    Write-Host "Run Scripts\setup.ps1 first." -ForegroundColor Yellow
    exit 1
}

# Setup environment
$env:WORKSPACE = $Edk2Root
$env:EDK_TOOLS_PATH = Join-Path $Edk2Root "BaseTools"
$env:PACKAGES_PATH = "$WsFirmwareRoot\Firmware;$Edk2Root"

# Source EDK II environment
$edksetupBat = Join-Path $Edk2Root "edksetup.bat"
$envCmd = "set WORKSPACE=$Edk2Root&& set PACKAGES_PATH=$env:PACKAGES_PATH&& set EDK_TOOLS_PATH=$env:EDK_TOOLS_PATH&& `"$edksetupBat`"&& set"
$envOutput = cmd /c $envCmd 2>&1

foreach ($line in $envOutput) {
    if ($line -match "^WORKSPACE=(.*)$") { $env:WORKSPACE = $Matches[1] }
    if ($line -match "^EDK_TOOLS_PATH=(.*)$") { $env:EDK_TOOLS_PATH = $Matches[1] }
    if ($line -match "^PACKAGES_PATH=(.*)$") { $env:PACKAGES_PATH = $Matches[1] }
}

# DSC path
$DscPath = Join-Path $WsFirmwareRoot "Platform\QEMU\WSFirmwareQemu.dsc"
if (-not (Test-Path $DscPath)) {
    Write-Host "ERROR: DSC file not found at $DscPath" -ForegroundColor Red
    exit 1
}

Write-Host "Building WS.firmware ..." -ForegroundColor Yellow
Write-Host "DSC: $DscPath"
Write-Host ""

# Run build
$buildCmd = Join-Path $Edk2Root "BaseTools\Bin\Win32\build.exe"
if (-not (Test-Path $buildCmd)) {
    Write-Host "WARNING: build.exe not found, trying Python build..." -ForegroundColor Yellow
    $buildCmd = "python"
    $buildArgs = @((Join-Path $Edk2Root "BaseTools\Source\Python\build\build.py"), "-p", $DscPath, "-a", $BuildArch, "-t", $ToolChain, "-b", $BuildTarget)
} else {
    $buildArgs = @("-p", $DscPath, "-a", $BuildArch, "-t", $ToolChain, "-b", $BuildTarget)
}

Write-Host "Command: $buildCmd $($buildArgs -join ' ')"
& $buildCmd @buildArgs
if ($LASTEXITCODE -ne 0) {
    Write-Host ""
    Write-Host "BUILD FAILED with exit code $LASTEXITCODE" -ForegroundColor Red
    exit $LASTEXITCODE
}

# Find output firmware
$outputDir = Join-Path $Edk2Root "Build\WSFirmwareQemu\${BuildTarget}_${BuildArch}"
$fdfOutput = Get-ChildItem -Path $outputDir -Recurse -Filter "WSFirmwareQemu*.fd" -ErrorAction SilentlyContinue | Select-Object -First 1

if ($fdfOutput) {
    Write-Host ""
    Write-Host "========================================" -ForegroundColor Green
    Write-Host "  BUILD SUCCESSFUL" -ForegroundColor Green
    Write-Host "========================================" -ForegroundColor Green
    Write-Host ""
    Write-Host "Firmware image: $($fdfOutput.FullName)"
    Write-Host ""
    Write-Host "To run in QEMU:"
    Write-Host "  .\Scripts\run.ps1"
} else {
    Write-Host ""
    Write-Host "ERROR: Build completed without producing a firmware image." -ForegroundColor Red
    if (Test-Path $outputDir) {
        Get-ChildItem -Path $outputDir -Recurse -Filter "*.fd" -ErrorAction SilentlyContinue | ForEach-Object {
            Write-Host "  Found: $($_.FullName)"
        }
    }
    exit 1
}

Write-Host ""
