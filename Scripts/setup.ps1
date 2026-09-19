#Requires -Version 5.1
<#
.SYNOPSIS
    Setup script for WS.firmware development environment on Windows.

.DESCRIPTION
    Clones EDK II, initializes submodules, and builds BaseTools.
    Uses MSYS2 UCRT64 GCC toolchain.

.NOTES
    Tested on Windows with MSYS2 UCRT64.
#>

$ErrorActionPreference = "Stop"

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$WsFirmwareRoot = Split-Path -Parent $ScriptDir
$Edk2Root = Join-Path (Split-Path -Parent $WsFirmwareRoot) "edk2"

Write-Host "========================================" -ForegroundColor Cyan
Write-Host "  WS.firmware Environment Setup" -ForegroundColor Cyan
Write-Host "========================================" -ForegroundColor Cyan
Write-Host ""
Write-Host "WS.firmware root: $WsFirmwareRoot"
Write-Host "EDK II target:    $Edk2Root"
Write-Host ""

# Check MSYS2
$msys2Path = "C:\msys64"
if (-not (Test-Path $msys2Path)) {
    Write-Host "ERROR: MSYS2 not found at $msys2Path" -ForegroundColor Red
    exit 1
}
Write-Host "[OK] MSYS2 found at $msys2Path" -ForegroundColor Green

# Check GCC
$gccPath = Join-Path $msys2Path "ucrt64\bin\gcc.exe"
if (-not (Test-Path $gccPath)) {
    Write-Host "ERROR: GCC not found at $gccPath" -ForegroundColor Red
    exit 1
}
$gccVersion = & $gccPath --version 2>&1 | Select-Object -First 1
Write-Host "[OK] GCC: $gccVersion" -ForegroundColor Green

# Check NASM
$nasmPath = Join-Path $msys2Path "mingw64\bin\nasm.exe"
if (-not (Test-Path $nasmPath)) {
    Write-Host "ERROR: NASM not found at $nasmPath" -ForegroundColor Red
    exit 1
} else {
    Write-Host "[OK] NASM found" -ForegroundColor Green
}

# Check Python
$pythonPath = Join-Path $msys2Path "ucrt64\bin\python.exe"
if (-not (Test-Path $pythonPath)) {
    Write-Host "ERROR: Python not found at $pythonPath" -ForegroundColor Red
    exit 1
} else {
    Write-Host "[OK] Python found" -ForegroundColor Green
}

# Check QEMU
$qemuPath = Join-Path $msys2Path "mingw64\bin\qemu-system-x86_64.exe"
if (-not (Test-Path $qemuPath)) {
    Write-Host "WARNING: QEMU not found at $qemuPath" -ForegroundColor Yellow
} else {
    Write-Host "[OK] QEMU found" -ForegroundColor Green
}

# Clone EDK II
if (-not (Test-Path $Edk2Root)) {
    Write-Host ""
    Write-Host "Cloning EDK II to $Edk2Root ..." -ForegroundColor Yellow
    git clone https://github.com/tianocore/edk2.git $Edk2Root
    if ($LASTEXITCODE -ne 0) {
        Write-Host "ERROR: Failed to clone EDK II" -ForegroundColor Red
        exit 1
    }
} else {
    Write-Host "[OK] EDK II already cloned" -ForegroundColor Green
}

# Initialize submodules
Write-Host ""
Write-Host "Initializing EDK II submodules ..." -ForegroundColor Yellow
Push-Location $Edk2Root
git submodule update --init --recursive
if ($LASTEXITCODE -ne 0) {
    Pop-Location
    Write-Host "ERROR: Failed to initialize EDK II submodules" -ForegroundColor Red
    exit $LASTEXITCODE
}
Pop-Location

# Setup environment variables
$env:WORKSPACE = $Edk2Root
$env:EDK2_BIN_TOOLS = Join-Path $Edk2Root "BaseTools\Bin\Win32"
$env:EDK_TOOLS_PATH = Join-Path $Edk2Root "BaseTools"
$packagesPath = "$WsFirmwareRoot\Firmware;$Edk2Root"
$env:PACKAGES_PATH = $packagesPath

Write-Host ""
Write-Host "Environment variables:" -ForegroundColor Cyan
Write-Host "  WORKSPACE     = $env:WORKSPACE"
Write-Host "  PACKAGES_PATH = $env:PACKAGES_PATH"
Write-Host "  EDK_TOOLS_PATH= $env:EDK_TOOLS_PATH"

# Run edksetup.bat
Write-Host ""
Write-Host "Running edksetup.bat ..." -ForegroundColor Yellow
$edksetupBat = Join-Path $Edk2Root "edksetup.bat"
if (-not (Test-Path $edksetupBat)) {
    Write-Host "ERROR: edksetup.bat not found at $edksetupBat" -ForegroundColor Red
    exit 1
}

# Source environment via cmd.exe
$envCmd = "set WORKSPACE=$Edk2Root&& set PACKAGES_PATH=$packagesPath&& set EDK_TOOLS_PATH=$Edk2Root\BaseTools&& `"$edksetupBat`"&& set"
$envOutput = cmd /c $envCmd 2>&1

# Parse environment variables from cmd output
foreach ($line in $envOutput) {
    if ($line -match "^WORKSPACE=(.*)$") { $env:WORKSPACE = $Matches[1] }
    if ($line -match "^EDK_TOOLS_PATH=(.*)$") { $env:EDK_TOOLS_PATH = $Matches[1] }
    if ($line -match "^PACKAGES_PATH=(.*)$") { $env:PACKAGES_PATH = $Matches[1] }
}

Write-Host "[OK] Environment sourced" -ForegroundColor Green

# Build BaseTools through the official EDK II setup path.
Write-Host ""
Write-Host "Building BaseTools ..." -ForegroundColor Yellow
Push-Location $Edk2Root
cmd /c "edksetup.bat Rebuild"
if ($LASTEXITCODE -ne 0) {
    Pop-Location
    Write-Host "ERROR: EDK II BaseTools rebuild failed." -ForegroundColor Red
    exit $LASTEXITCODE
}
Pop-Location

$buildExe = Join-Path $Edk2Root "BaseTools\Bin\Win32\build.exe"
if (-not (Test-Path $buildExe)) {
    Write-Host "ERROR: build.exe was not produced at $buildExe" -ForegroundColor Red
    exit 1
}
Write-Host "[OK] BaseTools ready" -ForegroundColor Green

Write-Host ""
Write-Host "========================================" -ForegroundColor Green
Write-Host "  Setup complete!" -ForegroundColor Green
Write-Host "========================================" -ForegroundColor Green
Write-Host ""
Write-Host "To build WS.firmware, run:"
Write-Host "  .\Scripts\build.ps1"
Write-Host ""
