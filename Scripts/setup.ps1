#Requires -Version 5.1
<#
.SYNOPSIS
    Setup script for the WS.firmware development environment on Windows.
.DESCRIPTION
    Verifies prerequisites, clones EDK II into the repository, initializes
    submodules, materializes Conf files and builds BaseTools.
    Toolchain agnostic: Visual Studio Build Tools 2022 or GCC are accepted.
#>

$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "ws-env.ps1")

$WsRoot = Get-WsRoot

Write-Host "========================================" -ForegroundColor Cyan
Write-Host "  WS.firmware Environment Setup" -ForegroundColor Cyan
Write-Host "========================================" -ForegroundColor Cyan
Write-Host ""
Write-Host "WS.firmware root: $WsRoot"

# --- Prerequisite checks -----------------------------------------------------

$failures = @()

$python = Get-Command python -ErrorAction SilentlyContinue
if ($python) {
    Write-Host "[OK] Python: $(& $python.Source --version 2>&1)" -ForegroundColor Green
} else {
    $failures += "Python 3 not found on PATH"
}

$nasm = Get-Command nasm -ErrorAction SilentlyContinue
if ($nasm -or (Test-Path (Join-Path $WsRoot "tools\nasm.exe"))) {
    Write-Host "[OK] NASM found" -ForegroundColor Green
} else {
    $failures += "NASM not found (install it or place tools\nasm.exe)"
}

$iasl = Get-Command iasl -ErrorAction SilentlyContinue
if ($iasl -or (Test-Path (Join-Path $WsRoot "tools\iasl.exe"))) {
    Write-Host "[OK] iasl found" -ForegroundColor Green
} else {
    $failures += "iasl not found (install it or place tools\iasl.exe)"
}

$git = Get-Command git -ErrorAction SilentlyContinue
if (-not $git) {
    $failures += "git not found on PATH"
}

$qemu = Find-WsQemu
if ($qemu) {
    Write-Host "[OK] QEMU: $qemu" -ForegroundColor Green
} else {
    Write-Host "[WARN] QEMU not found; needed to run the firmware" -ForegroundColor Yellow
}

$toolChain = $null
try {
    $toolChain = Find-WsToolchain
    Write-Host "[OK] Toolchain: $toolChain" -ForegroundColor Green
} catch {
    $failures += $_.Exception.Message
}

if ($failures.Count -gt 0) {
    Write-Host ""
    Write-Host "Missing prerequisites:" -ForegroundColor Red
    $failures | ForEach-Object { Write-Host "  - $_" -ForegroundColor Red }
    exit 1
}

# --- EDK II ------------------------------------------------------------------

$Edk2Root = Join-Path $WsRoot "edk2"

if (-not (Test-Path (Join-Path $Edk2Root "edksetup.bat"))) {
    Write-Host ""
    Write-Host "Cloning EDK II to $Edk2Root ..." -ForegroundColor Yellow
    git clone --depth 1 https://github.com/tianocore/edk2.git $Edk2Root
    if ($LASTEXITCODE -ne 0) {
        Write-Host "ERROR: Failed to clone EDK II" -ForegroundColor Red
        exit 1
    }
} else {
    Write-Host "[OK] EDK II already present" -ForegroundColor Green
}

Write-Host ""
Write-Host "Initializing EDK II submodules ..." -ForegroundColor Yellow
Push-Location $Edk2Root
git submodule update --init --recursive --depth 1
$submoduleExit = $LASTEXITCODE
Pop-Location
if ($submoduleExit -ne 0) {
    Write-Host "ERROR: Failed to initialize EDK II submodules" -ForegroundColor Red
    exit $submoduleExit
}

# --- Conf + BaseTools --------------------------------------------------------

Set-WsEnvironment -WsRoot $WsRoot -Edk2Root $Edk2Root -ToolChain $toolChain

Write-Host ""
Write-Host "Environment:" -ForegroundColor Cyan
Write-Host "  WORKSPACE     = $env:WORKSPACE"
Write-Host "  PACKAGES_PATH = $env:PACKAGES_PATH"
Write-Host "  EDK_TOOLS_PATH= $env:EDK_TOOLS_PATH"
Write-Host "  CONF_PATH     = $env:CONF_PATH"

Write-Host ""
Write-Host "Building BaseTools ..." -ForegroundColor Yellow

$batPath = Join-Path ([System.IO.Path]::GetTempPath()) ("wsfirmware-setup-{0}.bat" -f ([guid]::NewGuid().ToString("N")))
$lines = @(
    "@echo off",
    "setlocal",
    "set `"WORKSPACE=$WsRoot`"",
    "set `"PACKAGES_PATH=$WsRoot;$Edk2Root`"",
    "set `"EDK_TOOLS_PATH=$($Edk2Root)\BaseTools`"",
    "set `"CONF_PATH=$WsRoot\Conf`"",
    "set PYTHON_COMMAND=python",
    "set `"PATH=$WsRoot\tools;%PATH%`"",
    "call `"$($Edk2Root)\edksetup.bat`" Rebuild"
)

try {
    Set-Content -Path $batPath -Value $lines -Encoding ASCII
    & cmd /c "`"$batPath`""
    $exitCode = $LASTEXITCODE
} finally {
    Remove-Item $batPath -ErrorAction SilentlyContinue
}

if ($exitCode -ne 0) {
    Write-Host "ERROR: BaseTools rebuild failed (exit $exitCode)." -ForegroundColor Red
    exit $exitCode
}

# The Python build path works without the prebuilt C tools, so only warn here.
if (-not (Test-Path (Join-Path $Edk2Root "BaseTools\Bin\Win32\build.exe"))) {
    Write-Host "[WARN] build.exe missing; the scripts fall back to the Python build." -ForegroundColor Yellow
}

Write-Host ""
Write-Host "========================================" -ForegroundColor Green
Write-Host "  Setup complete!" -ForegroundColor Green
Write-Host "========================================" -ForegroundColor Green
Write-Host ""
Write-Host "Next steps:"
Write-Host "  .\Scripts\build.ps1        # build the firmware"
Write-Host "  .\Scripts\run.ps1          # run it in QEMU"
Write-Host "  .\Tests\test_build.ps1     # validate the build"
Write-Host "  .\Tests\test_boot.ps1      # validate POST in QEMU"
Write-Host ""
exit 0
