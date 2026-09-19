#Requires -Version 5.1
<#
.SYNOPSIS
    Launches QEMU with WS.firmware for testing.
.DESCRIPTION
    Finds the built firmware image and launches QEMU x86_64 with it.
.PARAMETER FirmwarePath
    Path to the firmware .fd file. Auto-detected if not specified.
.PARAMETER ExtraArgs
    Additional QEMU arguments.
#>

param(
    [string]$FirmwarePath,
    [string[]]$ExtraArgs
)

$ErrorActionPreference = "Stop"

$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$WsFirmwareRoot = Split-Path -Parent $ScriptDir
$Edk2Root = Join-Path (Split-Path -Parent $WsFirmwareRoot) "edk2"

# Find QEMU
$qemuSearchPaths = @(
    "C:\Program Files\qemu\qemu-system-x86_64.exe",
    "C:\msys64\mingw64\bin\qemu-system-x86_64.exe"
)
$qemuPath = $null
foreach ($p in $qemuSearchPaths) {
    if (Test-Path $p) { $qemuPath = $p; break }
}
if (-not $qemuPath) {
    $qemuPath = "qemu-system-x86_64"
}

# Find firmware image
if (-not $FirmwarePath) {
    $searchDir = Join-Path $Edk2Root "Build\WSFirmwareQemu"
    if (Test-Path $searchDir) {
        $fdFiles = Get-ChildItem -Path $searchDir -Recurse -Filter "*.fd" -ErrorAction SilentlyContinue |
                   Where-Object { $_.Name -like "WSFirmwareQemu*" } |
                   Sort-Object LastWriteTime -Descending |
                   Select-Object -First 1
        if ($fdFiles) {
            $FirmwarePath = $fdFiles.FullName
        }
    }
}

if (-not $FirmwarePath -or -not (Test-Path $FirmwarePath)) {
    Write-Host "ERROR: Firmware image not found." -ForegroundColor Red
    Write-Host "Build WS.firmware first with: .\Scripts\build.ps1" -ForegroundColor Yellow
    exit 1
}

Write-Host "========================================" -ForegroundColor Cyan
Write-Host "  WS.firmware QEMU Launch" -ForegroundColor Cyan
Write-Host "========================================" -ForegroundColor Cyan
Write-Host ""
Write-Host "Firmware: $FirmwarePath"
Write-Host "QEMU:     $qemuPath"
Write-Host ""

# Build QEMU command
$qemuArgs = @(
    "-bios", $FirmwarePath,
    "-machine", "q35",
    "-m", "256M",
    "-cpu", "qemu64",
    "-vga", "std",
    "-monitor", "stdio",
    "-no-reboot",
    "-serial", "none"
) + $ExtraArgs

Write-Host "Command: $qemuPath $($qemuArgs -join ' ')"
Write-Host ""
Write-Host "Starting QEMU... (Ctrl+A, X to exit)" -ForegroundColor Green
Write-Host ""

& $qemuPath @qemuArgs
$exitCode = $LASTEXITCODE

Write-Host ""
Write-Host "QEMU exited with code: $exitCode"
exit $exitCode
