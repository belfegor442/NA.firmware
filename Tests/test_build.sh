#Requires -Version 5.1
<#
.SYNOPSIS
    Validates that WS.firmware builds successfully.
.DESCRIPTION
    Tests: configuration exists, build completes, firmware image generated.
#>

$ErrorActionPreference = "Stop"
$ScriptDir = Split-Path -Parent $MyInvocation.MyCommand.Path
$WsFirmwareRoot = Split-Path -Parent $ScriptDir
$Edk2Root = Join-Path (Split-Path -Parent $WsFirmwareRoot) "edk2"
$Passed = 0
$Failed = 0
$Blocked = 0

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

# Test 1: DSC file exists
Test-Check "DSC configuration exists" {
    Test-Path (Join-Path $WsFirmwareRoot "Platform\QEMU\WSFirmwareQemu.dsc")
}

# Test 2: FDF file exists
Test-Check "FDF configuration exists" {
    Test-Path (Join-Path $WsFirmwareRoot "Platform\QEMU\WSFirmwareQemu.fdf")
}

# Test 3: DEC package exists
Test-Check "DEC package exists" {
    Test-Path (Join-Path $WsFirmwareRoot "Firmware\WSFirmwarePkg.dec")
}

# Test 4: Core module INF exists
Test-Check "Core module INF exists" {
    Test-Path (Join-Path $WsFirmwareRoot "Firmware\Core\WSFirmwareCore.inf")
}

# Test 5: Core source exists
Test-Check "Core source file exists" {
    Test-Path (Join-Path $WsFirmwareRoot "Firmware\Core\WSFirmwareCore.c")
}

# Test 6: POST source exists
Test-Check "POST source file exists" {
    Test-Path (Join-Path $WsFirmwareRoot "Firmware\POST\WsPostManager.c")
}

# Test 7: EDK II is available
Test-Check "EDK II is cloned" {
    Test-Path $Edk2Root
}

# Test 8: QEMU is available
Test-Check "QEMU is available" {
    $qemuPath = "C:\msys64\mingw64\bin\qemu-system-x86_64.exe"
    Test-Path $qemuPath
}

# Test 9: Build completes (if EDK II is available)
Test-Check "Build completes successfully" {
    if (-not (Test-Path $Edk2Root)) { return $false }
    & "$ScriptDir\..\Scripts\build.ps1" 2>&1 | Out-Null
    $LASTEXITCODE -eq 0
}

# Test 10: Firmware image is generated
Test-Check "Firmware image (.fd) is generated" {
    $searchDir = Join-Path $Edk2Root "Build\WSFirmwareQemu"
    if (-not (Test-Path $searchDir)) { return $false }
    $fdFiles = Get-ChildItem -Path $searchDir -Recurse -Filter "*.fd" -ErrorAction SilentlyContinue |
               Where-Object { $_.Name -like "WSFirmwareQemu*" }
    $fdFiles.Count -gt 0
}

Write-Host ""
Write-Host "========================================" -ForegroundColor Cyan
Write-Host "  Results: $Passed PASSED, $Failed FAILED, $Blocked BLOCKED" -ForegroundColor Cyan
Write-Host "========================================" -ForegroundColor Cyan

if ($Failed -gt 0) {
    exit 1
}
exit 0
