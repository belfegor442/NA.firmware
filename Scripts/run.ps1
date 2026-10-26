#Requires -Version 5.1
<#
.SYNOPSIS
    Launches QEMU with WS.firmware for testing.
.DESCRIPTION
    Finds the built firmware image and launches QEMU x86_64 with it.
    Uses the split pflash layout (OVMF_CODE.fd + OVMF_VARS.fd) so NVRAM
    writes never dirty the build tree.
.PARAMETER FirmwarePath
    Path to a firmware .fd file. Auto-detected when not specified.
.PARAMETER Disk
    Optional disk image to attach as the first hard disk.
.PARAMETER Headless
    Run without a display window; serial and debug output go to log files.
.PARAMETER Timeout
    Seconds to wait before terminating a headless run. 0 keeps it running.
.PARAMETER Memory
    Guest memory in megabytes. Defaults to 512.
.PARAMETER ExtraArgs
    Additional QEMU arguments.
#>

param(
    [string]$FirmwarePath,
    [string]$Disk,
    [switch]$Headless,
    [int]$Timeout = 0,
    [int]$Memory = 512,
    [string]$SerialLog,
    [string]$DebugLog,
    [string[]]$ExtraArgs = @()
)

$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "ws-env.ps1")

$WsRoot = Get-WsRoot

$qemu = Find-WsQemu
if (-not $qemu) {
    Write-Host "ERROR: qemu-system-x86_64 not found." -ForegroundColor Red
    Write-Host "Install QEMU or add it to PATH." -ForegroundColor Yellow
    exit 1
}

$Edk2Root = Find-WsEdk2Root -WsRoot $WsRoot
$ToolChain = if ($env:WS_TOOLCHAIN) { $env:WS_TOOLCHAIN } else { Find-WsToolchain -Edk2Root $Edk2Root }
$image = $null

if ($FirmwarePath) {
    if (-not (Test-Path $FirmwarePath)) {
        Write-Host "ERROR: Firmware image not found at $FirmwarePath" -ForegroundColor Red
        exit 1
    }
    $image = [pscustomobject]@{ Code = $null; Vars = $null; Combined = (Resolve-Path $FirmwarePath).Path }
} else {
    $image = Find-WsFirmwareImage -WsRoot $WsRoot -BuildTarget DEBUG -ToolChain $ToolChain
    if (-not $image) {
        # build.ps1 defaults to RELEASE; fall back so a fresh quick-start build runs.
        $image = Find-WsFirmwareImage -WsRoot $WsRoot -BuildTarget RELEASE -ToolChain $ToolChain
    }
}

if (-not $image) {
    Write-Host "ERROR: Firmware image not found." -ForegroundColor Red
    Write-Host "Build WS.firmware first with: .\Scripts\build.ps1" -ForegroundColor Yellow
    exit 1
}

$workDir = Join-Path $WsRoot "Build\QemuState"
if (-not (Test-Path $workDir)) {
    New-Item -ItemType Directory -Path $workDir -Force | Out-Null
}

$qemuArgs = @()

if ($image.Code) {
    # Writable NVRAM copy so repeated runs keep boot options across boots.
    $varsCopy = Join-Path $workDir "OVMF_VARS.fd"
    if (-not (Test-Path $varsCopy) -or $env:WS_FRESH_VARS) {
        Copy-Item $image.Vars $varsCopy -Force
    }
    $qemuArgs += @(
        "-drive", "if=pflash,format=raw,readonly=on,file=$($image.Code)",
        "-drive", "if=pflash,format=raw,file=$varsCopy"
    )
} else {
    $qemuArgs += @("-bios", $image.Combined)
}

$qemuArgs += @(
    "-machine", "q35",
    "-m", "$Memory",
    "-cpu", "qemu64",
    "-vga", "std",
    "-no-reboot"
)

if ($Disk) {
    if (-not (Test-Path $Disk)) {
        Write-Host "ERROR: Disk image not found at $Disk" -ForegroundColor Red
        exit 1
    }
    $qemuArgs += @("-drive", "if=virtio,format=raw,file=$Disk")
}

if ($Headless) {
    if (-not $SerialLog)    { $SerialLog    = Join-Path $workDir "serial.log" }
    if (-not $DebugLog)     { $DebugLog     = Join-Path $workDir "debugcon.log" }
    $qemuArgs += @(
        "-display", "none",
        "-serial", "file:$SerialLog",
        "-debugcon", "file:$DebugLog",
        "-global", "isa-debugcon.iobase=0x402"
    )
} else {
    $qemuArgs += @("-monitor", "stdio")
}

$qemuArgs += $ExtraArgs

Write-Host "========================================" -ForegroundColor Cyan
Write-Host "  WS.firmware QEMU Launch" -ForegroundColor Cyan
Write-Host "========================================" -ForegroundColor Cyan
Write-Host ""
if ($image.Code) {
    Write-Host "Firmware: $($image.Code)"
} else {
    Write-Host "Firmware: $($image.Combined)"
}
Write-Host "QEMU:     $qemu"
if ($Disk) { Write-Host "Disk:     $Disk" }
Write-Host ""
Write-Host "Command: $qemu $($qemuArgs -join ' ')"
Write-Host ""

if ($Headless) {
    Write-Host "Headless run (timeout ${Timeout}s)..." -ForegroundColor Green
    $proc = Start-Process -FilePath $qemu -ArgumentList $qemuArgs -PassThru -WindowStyle Hidden
    if ($Timeout -gt 0) {
        if (-not $proc.WaitForExit($Timeout * 1000)) {
            $proc.Kill()
            $proc.WaitForExit()
        }
    }
    Write-Host "Serial log: $SerialLog"
    Write-Host "Debug log:  $DebugLog"
    exit 0
}

Write-Host "Starting QEMU... (Ctrl+A, X to exit)" -ForegroundColor Green
& $qemu @qemuArgs
$exitCode = $LASTEXITCODE
Write-Host ""
Write-Host "QEMU exited with code: $exitCode"
exit $exitCode
