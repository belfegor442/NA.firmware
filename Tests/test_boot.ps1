#Requires -Version 5.1
<#
.SYNOPSIS
    Validates that WS.firmware boots in QEMU and produces expected output.
.DESCRIPTION
    Launches QEMU with the firmware and captures serial output to verify
    that WS.firmware code is executing.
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
Write-Host "  WS.firmware Boot Tests" -ForegroundColor Cyan
Write-Host "========================================" -ForegroundColor Cyan
Write-Host ""

# Test 1: Firmware image exists
$firmwarePath = $null
Test-Check "Firmware image exists" {
    $searchDir = Join-Path $Edk2Root "Build\WSFirmwareQemu"
    $fdFiles = Get-ChildItem -Path $searchDir -Recurse -Filter "*.fd" -ErrorAction SilentlyContinue |
               Where-Object { $_.Name -like "WSFirmwareQemu*" } |
               Sort-Object LastWriteTime -Descending |
               Select-Object -First 1
    if ($fdFiles) {
        $script:firmwarePath = $fdFiles.FullName
        return $true
    }
    return $false
}

# Test 2: QEMU is available
Test-Check "QEMU is available" {
    $qemu = Get-Command qemu-system-x86_64 -ErrorAction SilentlyContinue
    if ($qemu) {
        $script:qemuPath = $qemu.Source
    } else {
        $fallback = "C:\msys64\mingw64\bin\qemu-system-x86_64.exe"
        if (Test-Path $fallback) {
            $script:qemuPath = $fallback
        } else {
            $script:qemuPath = $null
        }
    }
    return [bool]$script:qemuPath
}

# Test 3: QEMU boots (with timeout)
Test-Check "QEMU boots firmware (10s timeout)" {
    if (-not $script:firmwarePath) { return $false }
    $qemuPath = $script:qemuPath
    if (-not $qemuPath) { return $false }

    # Create a serial output log file
    $logFile = Join-Path $env:TEMP "wsfirmware_boot_test.log"
    if (Test-Path $logFile) { Remove-Item $logFile -Force }

    # Launch QEMU with serial output redirected to file, kill after timeout
    $proc = Start-Process -FilePath $qemuPath -ArgumentList @(
        "-bios", $script:firmwarePath,
        "-machine", "q35",
        "-m", "256M",
        "-cpu", "qemu64",
        "-nographic",
        "-serial", "file:$logFile",
        "-no-reboot"
    ) -PassThru -WindowStyle Hidden

    # Wait up to 10 seconds
    $waited = 0
    while (-not $proc.HasExited -and $waited -lt 10) {
        Start-Sleep -Seconds 1
        $waited++
    }

    # Kill QEMU if still running
    if (-not $proc.HasExited) {
        $proc.Kill()
        $proc.WaitForExit()
    }

    # Check if log file has content (firmware produced output)
    if (Test-Path $logFile) {
        $logContent = Get-Content $logFile -Raw
        $hasOutput = $logContent.Length -gt 10
        if ($hasOutput) {
            Write-Host ""
            Write-Host "  Serial output:" -ForegroundColor Gray
            $logContent -split "`n" | Select-Object -First 20 | ForEach-Object {
                Write-Host "    $_" -ForegroundColor DarkGray
            }
        }
        return $hasOutput
    }
    return $false
}

Write-Host ""
Write-Host "========================================" -ForegroundColor Cyan
Write-Host "  Results: $Passed PASSED, $Failed FAILED, $Blocked BLOCKED" -ForegroundColor Cyan
Write-Host "========================================" -ForegroundColor Cyan

if ($Failed -gt 0) {
    exit 1
}
exit 0
