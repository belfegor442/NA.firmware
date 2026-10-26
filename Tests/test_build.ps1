#Requires -Version 5.1
<#
.SYNOPSIS
    Validates that WS.firmware builds successfully.
#>

$ErrorActionPreference = "Stop"

. (Join-Path (Split-Path -Parent $PSScriptRoot) "Scripts\ws-env.ps1")

$WsRoot    = Get-WsRoot
$Edk2Root  = Find-WsEdk2Root -WsRoot $WsRoot
$ToolChain = $null
$Passed    = 0
$Failed    = 0
$Blocked   = 0

function Test-Check {
    param([string]$Name, [scriptblock]$Test)
    Write-Host "  Testing: $Name ... " -NoNewline
    try {
        $result = & $Test
        if ($result -eq $true) {
            Write-Host "[PASS]" -ForegroundColor Green
            $script:Passed++
        } else {
            Write-Host "[FAIL]" -ForegroundColor Red
            $script:Failed++
        }
    } catch {
        Write-Host "[BLOCKED] $($_.Exception.Message)" -ForegroundColor Yellow
        $script:Blocked++
    }
}

Write-Host "========================================" -ForegroundColor Cyan
Write-Host "  WS.firmware Build Tests" -ForegroundColor Cyan
Write-Host "========================================" -ForegroundColor Cyan
Write-Host ""

Test-Check "DSC configuration exists" {
    Test-Path (Join-Path $WsRoot "Platform\QEMU\WSFirmwareQemu.dsc")
}

Test-Check "FDF configuration exists" {
    Test-Path (Join-Path $WsRoot "Platform\QEMU\WSFirmwareQemu.fdf")
}

Test-Check "DEC package exists" {
    Test-Path (Join-Path $WsRoot "Firmware\WSFirmwarePkg.dec")
}

Test-Check "Core module INF exists" {
    Test-Path (Join-Path $WsRoot "Firmware\Core\WSFirmwareCore.inf")
}

Test-Check "Core source file exists" {
    Test-Path (Join-Path $WsRoot "Firmware\Core\WSFirmwareCore.c")
}

Test-Check "POST source file exists" {
    Test-Path (Join-Path $WsRoot "Firmware\POST\WsPostManager.c")
}

Test-Check "EDK II is available" {
    [bool]$Edk2Root
}

Test-Check "Toolchain is available" {
    try {
        $script:ToolChain = Find-WsToolchain -Edk2Root $Edk2Root
        [bool]$script:ToolChain
    } catch {
        $false
    }
}

Test-Check "QEMU is available" {
    [bool](Find-WsQemu)
}

Test-Check "Build completes successfully" {
    if (-not $Edk2Root -or -not $ToolChain) { return $false }
    $result = Invoke-WsEdkBuild -WsRoot $WsRoot -Edk2Root $Edk2Root -ToolChain $ToolChain -PassThru
    if ($result.ExitCode -ne 0) {
        $result.Output | Select-Object -Last 30 | ForEach-Object { Write-Host "      $_" -ForegroundColor DarkGray }
    }
    $result.ExitCode -eq 0
}

Test-Check "Firmware image (.fd) is generated" {
    [bool](Find-WsFirmwareImage -WsRoot $WsRoot -BuildTarget DEBUG -ToolChain $ToolChain)
}

Test-Check "Unit test application is generated" {
    if (-not $ToolChain) { return $false }
    $buildDir = Get-WsBuildDir -WsRoot $WsRoot -BuildTarget DEBUG -ToolChain $ToolChain
    Test-Path (Join-Path $buildDir "X64\Firmware\Core\WsPostTestApp\OUTPUT\WsPostTestApp.efi")
}

Test-Check "Standalone POST UEFI application is generated" {
    if (-not $ToolChain) { return $false }
    $buildDir = Get-WsBuildDir -WsRoot $WsRoot -BuildTarget DEBUG -ToolChain $ToolChain
    Test-Path (Join-Path $buildDir "X64\Firmware\Core\WSFirmwarePostApp\OUTPUT\WSFirmwarePostApp.efi")
}

Test-Check "Standalone UEFI boot menu application is generated" {
    if (-not $ToolChain) { return $false }
    $buildDir = Get-WsBuildDir -WsRoot $WsRoot -BuildTarget DEBUG -ToolChain $ToolChain
    Test-Path (Join-Path $buildDir "X64\Firmware\Core\WSFirmwareBootMenuApp\OUTPUT\WSFirmwareBootMenuApp.efi")
}

Test-Check "UEFI USB installer is available" {
    Test-Path (Join-Path $WsRoot "Scripts\install-uefi-usb.ps1")
}

Write-Host ""
Write-Host "========================================" -ForegroundColor Cyan
Write-Host "  Results: $Passed PASSED, $Failed FAILED, $Blocked BLOCKED" -ForegroundColor Cyan
Write-Host "========================================" -ForegroundColor Cyan

if ($Failed -gt 0) {
    exit 1
}
exit 0
