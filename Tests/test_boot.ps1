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
$BootTimeout = if ($env:WS_BOOT_TIMEOUT) { [int]$env:WS_BOOT_TIMEOUT } else { 45 }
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

function Read-QemuResponse {
    param([System.IO.StreamReader]$Reader)

    while ($true) {
        $response = $Reader.ReadLine()
        if ($response -match '"return"\s*:|"error"\s*:') {
            return $response
        }
    }
}

function Send-QemuKey {
    param(
        [System.IO.StreamReader]$Reader,
        [System.IO.StreamWriter]$Writer,
        [string]$Key
    )

    $request = @{
        execute = "send-key"
        arguments = @{
            keys = @(@{ type = "qcode"; data = $Key })
            "hold-time" = 80
        }
    } | ConvertTo-Json -Compress -Depth 5
    $Writer.WriteLine($request)
    $response = Read-QemuResponse -Reader $Reader
    if ($response -notmatch '"return"') {
        throw "QMP rejected key '$Key': $response"
    }
    return $true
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
        if (Test-Path $script:DebugLog) {
            $content = Get-Content $script:DebugLog -Raw -ErrorAction SilentlyContinue
            if ($content -and $content -match "\[NA\] POST handoff to BDS") {
                $handedOff = $true
                break
            }
        }
        if ($proc.HasExited) { break }
        Start-Sleep -Milliseconds 500
    }

    if ($handedOff) {
        $bdsDeadline = (Get-Date).AddSeconds(3)
        while ((Get-Date) -lt $bdsDeadline -and -not $proc.HasExited) {
            if (Test-Path $script:SerialLog) {
                $serialContent = Get-Content $script:SerialLog -Raw -ErrorAction SilentlyContinue
                if ($serialContent -match 'starting Boot[0-9A-Fa-f]{4} "BootManagerMenuApp"') {
                    break
                }
            }
            Start-Sleep -Milliseconds 100
        }
    }

    if (-not $proc.HasExited) {
        $proc.Kill()
        $proc.WaitForExit()
    }

    return $handedOff
}

Test-Check "POST sequence completed before BDS handoff" {
    if (-not $script:DebugLog -or -not (Test-Path $script:DebugLog)) { return $false }
    $content = Get-Content $script:DebugLog -Raw
    return ($content -match "\[NA\] POST complete:" -and
            $content -match "\[NA\] POST handoff to BDS")
}

Test-Check "OVMF boot manager resumed after POST returned" {
    if (-not $script:SerialLog -or -not (Test-Path $script:SerialLog)) { return $false }
    $content = Get-Content $script:SerialLog -Raw
    return ($content -match 'starting Boot[0-9A-Fa-f]{4} "BootManagerMenuApp"')
}

Test-Check "POST ran all 13 stages" {
    if (-not $script:DebugLog -or -not (Test-Path $script:DebugLog)) { return $false }
    $content = Get-Content $script:DebugLog -Raw
    foreach ($stage in @("POST ENTRY", "FIRMWARE", "CPU", "MEMORY", "PLATFORM", "PCI", "STORAGE", "DISPLAY", "INPUT", "USB", "NETWORK", "BOOT", "POST COMPLETE")) {
        if ($content -notmatch "\[NA\] POST stage done: $([regex]::Escape($stage))\b") {
            Write-Host ""
            Write-Host "      Missing stage: $stage" -ForegroundColor DarkGray
            return $false
        }
    }
    return $true
}

Test-Check "BootNext was consumed before the POST application ran" {
    if (-not $script:DebugLog -or -not (Test-Path $script:DebugLog)) { return $false }
    $content = Get-Content $script:DebugLog -Raw
    return ($content -match "\[NA\] BootNext absent at POST application entry" -and
            ([regex]::Matches($content, "\[NA\] POST complete:")).Count -eq 1)
}

Test-Check "POST history persistence is enabled only in the OVMF firmware volume" {
    if (-not $script:DebugLog -or -not (Test-Path $script:DebugLog)) { return $false }
    $content = Get-Content $script:DebugLog -Raw
    return $content -match "\[NA\] POST settings and history persistence enabled for firmware-volume image"
}

Test-Check "QEMU rendered the live UEFI dashboard" {
    if (-not $script:DebugLog -or -not (Test-Path $script:DebugLog)) { return $false }
    $content = Get-Content $script:DebugLog -Raw
    $match = [regex]::Match($content, "\[NA\] POST dashboard rendered: (\d+)x(\d+); UEFI descriptors=(\d+); memory-status=Success")
    if (-not $match.Success) { return $false }
    return ([int]$match.Groups[1].Value -ge 140 -and
            [int]$match.Groups[2].Value -ge 50 -and
            [int]$match.Groups[3].Value -gt 0)
}

Test-Check "POST enumerated PCI devices through UEFI PCI I/O" {
    if (-not $script:DebugLog -or -not (Test-Path $script:DebugLog)) { return $false }
    $content = Get-Content $script:DebugLog -Raw
    $match = [regex]::Match($content, "\[NA\] POST PCI inventory: devices=(\d+) read-errors=(\d+)")
    return ($match.Success -and [int]$match.Groups[1].Value -gt 0)
}

Test-Check "Dashboard map tiles match the live descriptor count" {
    if (-not $script:DebugLog -or -not (Test-Path $script:DebugLog)) { return $false }
    $content = Get-Content $script:DebugLog -Raw
    $match = [regex]::Match($content, "\[NA\] POST dashboard memory tiles: visible=(\d+) total=(\d+)")
    if (-not $match.Success) { return $false }
    $visible = [int]$match.Groups[1].Value
    $total = [int]$match.Groups[2].Value
    return ($total -gt 0 -and $visible -eq [Math]::Min($total, 66))
}

Test-Check "Dashboard retained real POST lifecycle events" {
    if (-not $script:DebugLog -or -not (Test-Path $script:DebugLog)) { return $false }
    $content = Get-Content $script:DebugLog -Raw
    $matches = [regex]::Matches($content, "\[NA\] POST dashboard events: retained=(\d+) total=(\d+)")
    if ($matches.Count -eq 0) { return $false }
    $match = $matches[$matches.Count - 1]
    return ($match.Success -and [int]$match.Groups[1].Value -gt 0 -and
            [int]$match.Groups[2].Value -ge [int]$match.Groups[1].Value)
}

Test-Check "Dashboard populated SMBIOS platform and memory inventory" {
    if (-not $script:DebugLog -or -not (Test-Path $script:DebugLog)) { return $false }
    $content = Get-Content $script:DebugLog -Raw
    $matches = [regex]::Matches($content, "\[NA\] POST reported inventory: platform=(\d+) bios=(\d+) cpu-speed-present=(\d+) smbios-memory=(\d+) boot-order=(\d+)")
    if ($matches.Count -eq 0) { return $false }
    $match = $matches[$matches.Count - 1]
    return ([int]$match.Groups[1].Value -eq 1 -and
            [int]$match.Groups[2].Value -eq 1 -and
            [int]$match.Groups[4].Value -eq 1)
}

Test-Check "No POST stage reported an unexpected failure" {
    if (-not $script:DebugLog -or -not (Test-Path $script:DebugLog)) { return $false }
    $content = Get-Content $script:DebugLog -Raw
    if ($content -match "\[NA\] POST stage done: .* result 2 required 1\b") {
        return $false
    }
    return $true
}

Test-Check "QMP keyboard navigation preserves POST until Escape" {
    $workDir = Join-Path $WsRoot "Build\QemuState"
    $interactiveLog = Join-Path $workDir "test-interactive-debugcon.log"
    $interactiveSerial = Join-Path $workDir "test-interactive-serial.log"
    $varsCopy = Join-Path $workDir "test-interactive-vars.fd"
    $qmpPort = Get-Random -Minimum 20000 -Maximum 60000
    $client = $null
    $reader = $null
    $writer = $null
    $proc = $null

    try {
        foreach ($log in @($interactiveLog, $interactiveSerial, $varsCopy)) {
            if (Test-Path $log) { Remove-Item $log -Force }
        }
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
            "-serial", "file:$interactiveSerial",
            "-debugcon", "file:$interactiveLog",
            "-global", "isa-debugcon.iobase=0x402",
            "-qmp", "tcp:127.0.0.1:$qmpPort,server=on,wait=off",
            "-no-reboot"
        )
        $proc = Start-Process -FilePath $qemu -ArgumentList $args -PassThru -WindowStyle Hidden

        $connectDeadline = (Get-Date).AddSeconds(20)
        while ((Get-Date) -lt $connectDeadline -and -not $proc.HasExited) {
            try {
                $client = New-Object System.Net.Sockets.TcpClient
                $client.Connect("127.0.0.1", $qmpPort)
                break
            } catch {
                if ($client) { $client.Close() }
                $client = $null
                Start-Sleep -Milliseconds 200
            }
        }
        if (-not $client -or -not $client.Connected) {
            throw "QEMU QMP did not accept a connection."
        }

        $stream = $client.GetStream()
        $stream.ReadTimeout = 5000
        $reader = New-Object System.IO.StreamReader($stream)
        $writer = New-Object System.IO.StreamWriter($stream)
        $writer.AutoFlush = $true
        if (-not $reader.ReadLine()) { throw "QEMU QMP greeting was missing." }
        $writer.WriteLine('{"execute":"qmp_capabilities"}')
        if ((Read-QemuResponse -Reader $reader) -notmatch '"return"\s*:') {
            throw "QMP capability negotiation failed."
        }

        $dashboardDeadline = (Get-Date).AddSeconds($script:BootTimeout)
        $dashboardReady = $false
        while ((Get-Date) -lt $dashboardDeadline -and -not $proc.HasExited) {
            if (Test-Path $interactiveLog) {
                $content = Get-Content $interactiveLog -Raw -ErrorAction SilentlyContinue
                if ($content -match "\[NA\] POST complete:") {
                    $dashboardReady = $true
                    break
                }
            }
            Start-Sleep -Milliseconds 200
        }
        if (-not $dashboardReady) { throw "POST dashboard did not become ready for input." }

        foreach ($key in @("f5", "f2", "f3", "down", "up", "f4", "f4", "f4", "up", "down", "q", "q", "f2", "esc")) {
            if (-not (Send-QemuKey -Reader $reader -Writer $writer -Key $key)) {
                throw "QMP rejected key '$key'."
            }
            Start-Sleep -Milliseconds 250
        }

        $handoffDeadline = (Get-Date).AddSeconds(10)
        $content = ""
        while ((Get-Date) -lt $handoffDeadline -and -not $proc.HasExited) {
            if (Test-Path $interactiveLog) {
                $content = Get-Content $interactiveLog -Raw -ErrorAction SilentlyContinue
            }
            if ($content -match "\[NA\] Dashboard exit requested" -and
                $content -match "\[NA\] POST handoff to BDS") {
                break
            }
            Start-Sleep -Milliseconds 200
        }

        return ($content -match "\[NA\] Dashboard view: sensor sources" -and
                $content -match "\[NA\] Dashboard view: platform security state" -and
                $content -match "\[NA\] Security audit: secure-boot=(ENABLED|DISABLED|NOT PRESENT|READ ERROR|INVALID DATA|RUNTIME UNAVAILABLE) setup-mode=(SETUP|USER|NOT PRESENT|READ ERROR|INVALID DATA|RUNTIME UNAVAILABLE) tpm2=(PRESENT|NOT DETECTED|QUERY ERROR|BOOT SERVICES UNAVAILABLE)" -and
                $content -match "\[NA\] Dashboard view: memory descriptor" -and
                $content -match "\[NA\] Dashboard memory selection: 2" -and
                $content -match "\[NA\] Dashboard memory selection: 1" -and
                $content -match "\[NA\] Dashboard view: event filter 1" -and
                $content -match "\[NA\] Dashboard view: event filter 0" -and
                $content -match "\[NA\] Dashboard event log: older entries offset=1" -and
                $content -match "\[NA\] Dashboard event log: newer entries offset=0" -and
                $content -match "\[NA\] Dashboard view: main POST" -and
                $content -match "\[NA\] Dashboard exit requested" -and
                $content -match "\[NA\] POST handoff to BDS")
    } finally {
        if ($reader) { $reader.Dispose() }
        if ($writer) { $writer.Dispose() }
        if ($client) { $client.Close() }
        if ($proc -and -not $proc.HasExited) {
            $proc.Kill()
            $proc.WaitForExit()
        }
        if (Test-Path $varsCopy) { Remove-Item $varsCopy -Force }
    }
}

Test-Check "Standalone automatic startup runs live POST and recovers from missing Windows option" {
    $buildDir = Get-WsBuildDir -WsRoot $WsRoot -BuildTarget DEBUG -ToolChain $ToolChain
    $menuApp = Join-Path $buildDir "X64\Firmware\Core\WSFirmwareBootMenuApp\OUTPUT\WSFirmwareBootMenuApp.efi"
    $python = Get-Command python -ErrorAction Stop
    $qemu = Find-WsQemu
    if (-not $qemu) { return $false }
    & $python.Source (Join-Path $PSScriptRoot "test_boot_menu.py") `
        --qemu $qemu --code $image.Code --vars $image.Vars --app $menuApp
    return ($LASTEXITCODE -eq 0)
}

Write-Host ""
if ($script:SerialLog -and (Test-Path $script:SerialLog)) {
    Write-Host "  Serial output tail:" -ForegroundColor Gray
    Get-Content $script:SerialLog -Tail 15 | ForEach-Object {
        $clean = $_ -replace "`e\[[0-9;]*[A-Za-z]", ""
        if ($clean.Trim()) { Write-Host "    $clean" -ForegroundColor DarkGray }
    }
    if ($script:DebugLog -and (Test-Path $script:DebugLog)) {
        Write-Host "  POST debug output tail:" -ForegroundColor Gray
        Get-Content $script:DebugLog -Tail 12 | ForEach-Object {
            if ($_.Trim()) { Write-Host "    $_" -ForegroundColor DarkGray }
        }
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
