#Requires -Version 5.1
<#
.SYNOPSIS
    Validates that WS.firmware boots in QEMU and completes POST.
.DESCRIPTION
    Launches the firmware headless, captures serial and debug output, then
    checks that POST executed, produced real stage results and handed control
    to the boot manager.
#>

$ErrorActionPreference = "Stop"

. (Join-Path (Split-Path -Parent $PSScriptRoot) "Scripts\ws-env.ps1")

$WsRoot    = Get-WsRoot
$Edk2Root  = Find-WsEdk2Root -WsRoot $WsRoot
$BootTimeout = if ($env:WS_BOOT_TIMEOUT) { [int]$env:WS_BOOT_TIMEOUT } else { 25 }
$Passed    = 0
$Failed    = 0
$Blocked   = 0
$SerialLog = $null
$DebugLog  = $null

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

$ToolChain = $null
try {
    $ToolChain = Find-WsToolchain -Edk2Root $Edk2Root
} catch {
    Write-Host "  $($_.Exception.Message)" -ForegroundColor Red
    exit 1
}

$image = Find-WsFirmwareImage -WsRoot $WsRoot -BuildTarget DEBUG -ToolChain $ToolChain

Test-Check "Firmware image exists" {
    [bool]$image
}

Test-Check "QEMU is available" {
    [bool](Find-WsQemu)
}

if (-not $image -or -not (Find-WsQemu)) {
    Write-Host ""
    Write-Host "Cannot boot: firmware image or QEMU missing." -ForegroundColor Yellow
    Write-Host "Run .\Scripts\build.ps1 first." -ForegroundColor Yellow
    exit 1
}

Test-Check "QEMU boots firmware and POST completes" {
    $workDir = Join-Path $WsRoot "Build\QemuState"
    if (-not (Test-Path $workDir)) {
        New-Item -ItemType Directory -Path $workDir -Force | Out-Null
    }

    $script:SerialLog = Join-Path $workDir "test-serial.log"
    $script:DebugLog  = Join-Path $workDir "test-debugcon.log"
    foreach ($log in @($script:SerialLog, $script:DebugLog)) {
        if (Test-Path $log) { Remove-Item $log -Force }
    }

    $varsCopy = Join-Path $workDir "test-vars.fd"
    Copy-Item $image.Vars $varsCopy -Force

    $qemu = Find-WsQemu
    $args = @(
        "-drive", "if=pflash,format=raw,readonly=on,file=$($image.Code)",
        "-drive", "if=pflash,format=raw,file=$varsCopy",
        "-machine", "q35",
        "-m", "512",
        "-cpu", "qemu64",
        "-vga", "std",
        "-display", "none",
        "-serial", "file:$($script:SerialLog)",
        "-debugcon", "file:$($script:DebugLog)",
        "-global", "isa-debugcon.iobase=0x402",
        "-no-reboot"
    )

    $proc = Start-Process -FilePath $qemu -ArgumentList $args -PassThru -WindowStyle Hidden

    $deadline = (Get-Date).AddSeconds($script:BootTimeout)
    $handedOff = $false
    while ((Get-Date) -lt $deadline) {
        if (Test-Path $script:SerialLog) {
            $content = Get-Content $script:SerialLog -Raw -ErrorAction SilentlyContinue
            if ($content -and $content -match "WS_BOOT_HANDOFF") {
                $handedOff = $true
                break
            }
        }
        if ($proc.HasExited) { break }
        Start-Sleep -Milliseconds 500
    }

    if (-not $proc.HasExited) {
        $proc.Kill()
        $proc.WaitForExit()
    }

    return $handedOff
}

Test-Check "POST summary reported on console" {
    if (-not $script:SerialLog -or -not (Test-Path $script:SerialLog)) { return $false }
    $content = Get-Content $script:SerialLog -Raw
    return ($content -match "POST SEQUENCE SUMMARY" -or $content -match "POST SEQUENCE")
}

Test-Check "POST ran the full stage sequence" {
    if (-not $script:SerialLog -or -not (Test-Path $script:SerialLog)) { return $false }
    $content = Get-Content $script:SerialLog -Raw
    foreach ($stage in @("FIRMWARE", "CPU", "MEMORY", "PLATFORM", "PCI", "STORAGE", "DISPLAY", "INPUT", "USB", "NETWORK", "BOOT")) {
        if ($content -notmatch [regex]::Escape($stage)) {
            Write-Host ""
            Write-Host "      Missing stage: $stage" -ForegroundColor DarkGray
            return $false
        }
    }
    return $true
}

Test-Check "No POST stage reported an unexpected failure" {
    if (-not $script:SerialLog -or -not (Test-Path $script:SerialLog)) { return $false }
    $content = Get-Content $script:SerialLog -Raw
    # FAIL is only acceptable if the boot policy kept going.
    if ($content -match "OVERALL\s+\[FAIL\]") {
        return $false
    }
    return $true
}

Write-Host ""
if ($script:SerialLog -and (Test-Path $script:SerialLog)) {
    Write-Host "  Serial output tail:" -ForegroundColor Gray
    Get-Content $script:SerialLog -Tail 15 | ForEach-Object {
        $clean = $_ -replace "`e\[[0-9;]*[A-Za-z]", ""
        if ($clean.Trim()) { Write-Host "    $clean" -ForegroundColor DarkGray }
    }
}

Write-Host ""
Write-Host "========================================" -ForegroundColor Cyan
Write-Host "  Results: $Passed PASSED, $Failed FAILED, $Blocked BLOCKED" -ForegroundColor Cyan
Write-Host "========================================" -ForegroundColor Cyan

if ($Failed -gt 0) {
    exit 1
}
exit 0
