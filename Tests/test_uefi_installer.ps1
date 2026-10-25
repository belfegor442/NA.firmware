#Requires -Version 5.1
<#
.SYNOPSIS
    Runs offline UEFI installer encoding and no-write simulation tests.
#>

$ErrorActionPreference = "Stop"
$repoRoot = Split-Path -Parent $PSScriptRoot
$installer = Join-Path $repoRoot "Scripts\install-uefi-internal.ps1"

Write-Host "Testing UEFI Boot#### and BootOrder encoding."
& $installer -Action SelfTest

Write-Host "Testing non-elevated internal ESP simulation; no system writes are permitted."
$planOutput = & $installer -Action Install -WhatIf 2>&1 | Out-String
if ($planOutput -notmatch "PLAN ONLY:") {
    throw "Internal ESP -WhatIf simulation failed: $planOutput"
}
Write-Host $planOutput

$corruptImage = Join-Path ([IO.Path]::GetTempPath()) ("na-corrupt-" + [guid]::NewGuid().ToString("N") + ".efi")
try {
    [IO.File]::WriteAllBytes($corruptImage, [byte[]](1, 2, 3, 4))
    $corruptOutput = ""
    try {
        $corruptOutput = & $installer -Action Install -WhatIf -ApplicationPath $corruptImage 2>&1 | Out-String
    } catch {
        $corruptOutput = $_.Exception.Message
    }
    if ($corruptOutput -notmatch "not a valid PE image") {
        throw "Corrupt EFI image was not rejected before changes: $corruptOutput"
    }
    Write-Host "PASS: Corrupt EFI application rejected before any write."
} finally {
    if (Test-Path -LiteralPath $corruptImage) {
        Remove-Item -LiteralPath $corruptImage -Force
    }
}

Write-Host "Internal installer offline/simulation tests passed. No Boot####/BootOrder writes were performed."
