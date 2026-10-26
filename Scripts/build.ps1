#Requires -Version 5.1
<#
.SYNOPSIS
    Build script for WS.firmware on Windows.
.DESCRIPTION
    Builds the WS.firmware platform for QEMU x86_64 using EDK II.
    Auto-detects EDK II and the active toolchain.
.PARAMETER Target
    Build target: RELEASE (default), DEBUG or NOOPT.
.PARAMETER ToolChain
    Override the toolchain tag. Auto-detected when omitted.
#>

param(
    [Parameter(Position = 0)]
    [ValidateSet("DEBUG", "RELEASE", "NOOPT")]
    [string]$Target = "RELEASE",

    [string]$ToolChain
)

$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "ws-env.ps1")

$WsRoot   = Get-WsRoot
$Edk2Root = Find-WsEdk2Root -WsRoot $WsRoot

Write-Host "========================================" -ForegroundColor Cyan
Write-Host "  WS.firmware Build" -ForegroundColor Cyan
Write-Host "========================================" -ForegroundColor Cyan

if (-not $Edk2Root) {
    Write-Host "ERROR: EDK II not found." -ForegroundColor Red
    Write-Host "Run Scripts\setup.ps1 first, or set EDK2_ROOT." -ForegroundColor Yellow
    exit 1
}

if (-not $ToolChain) {
    $ToolChain = Find-WsToolchain -Edk2Root $Edk2Root
}

Write-Host "Workspace: $WsRoot"
Write-Host "EDK II:    $Edk2Root"
Write-Host "Target:    $Target"
Write-Host "Toolchain: $ToolChain"
Write-Host ""

$result = Invoke-WsEdkBuild -WsRoot $WsRoot -Edk2Root $Edk2Root `
    -ToolChain $ToolChain -BuildTarget $Target -PassThru

$result.Output | ForEach-Object { Write-Host $_ }

if ($result.ExitCode -ne 0) {
    Write-Host ""
    Write-Host "BUILD FAILED with exit code $($result.ExitCode)" -ForegroundColor Red
    exit $result.ExitCode
}

$image = Find-WsFirmwareImage -WsRoot $WsRoot -BuildTarget $Target -ToolChain $ToolChain
if (-not $image) {
    Write-Host ""
    Write-Host "ERROR: Build completed without producing a firmware image." -ForegroundColor Red
    exit 1
}

Write-Host ""
Write-Host "========================================" -ForegroundColor Green
Write-Host "  BUILD SUCCESSFUL" -ForegroundColor Green
Write-Host "========================================" -ForegroundColor Green
Write-Host ""
if ($image.Combined) {
    Write-Host "Firmware image: $($image.Combined)"
} else {
    Write-Host "Firmware code:  $($image.Code)"
    Write-Host "Firmware vars:  $($image.Vars)"
}
Write-Host ""
Write-Host "To run in QEMU:"
Write-Host "UEFI application: $(Join-Path (Get-WsBuildDir -WsRoot $WsRoot -BuildTarget $Target -ToolChain $ToolChain) \"X64\Firmware\Core\WSFirmwareBootMenuApp\OUTPUT\WSFirmwareBootMenuApp.efi\")"
$appPath = Join-Path (Get-WsBuildDir -WsRoot $WsRoot -BuildTarget $Target -ToolChain $ToolChain) "X64\Firmware\Core\WSFirmwareBootMenuApp\OUTPUT\WSFirmwareBootMenuApp.efi"
if (Test-Path -LiteralPath $appPath -PathType Leaf) {
    $app = Get-Item -LiteralPath $appPath
    Write-Host ("UEFI application size: {0:N0} bytes ({1:N2} MiB)" -f $app.Length, ($app.Length / 1MB))
} else {
    Write-Host "WARNING: standalone UEFI application artifact not found at expected path: $appPath" -ForegroundColor Yellow
}
Write-Host "  .\Scripts\run.ps1"
exit 0
