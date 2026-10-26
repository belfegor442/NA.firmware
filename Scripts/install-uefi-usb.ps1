#Requires -Version 5.1
<#
.SYNOPSIS
    Copies the standalone NA boot menu application to a UEFI x64 USB fallback path.
.DESCRIPTION
    This script copies the built EFI application only. It does not format the
    USB drive or alter firmware boot variables. Existing fallback applications
    are never overwritten. Windows Boot Manager handoff and Secure Boot
    acceptance remain platform-dependent and are not certified by this script.
.PARAMETER UsbRoot
    Root of a FAT/FAT32 USB volume, for example E:\.
.PARAMETER Target
    EDK II build target to install: RELEASE (default), DEBUG or NOOPT.
#>

param(
    [Parameter(Mandatory = $true)]
    [string]$UsbRoot,

    [ValidateSet("DEBUG", "RELEASE", "NOOPT")]
    [string]$Target = "RELEASE"
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

function Test-NaEfiX64Application {
    param([Parameter(Mandatory = $true)][string]$Path)

    $bytes = [IO.File]::ReadAllBytes($Path)
    if ($bytes.Length -lt 256 -or $bytes[0] -ne 0x4D -or $bytes[1] -ne 0x5A) {
        throw "EFI image is not a valid PE/COFF file (missing MZ header): $Path"
    }

    $peOffset = [BitConverter]::ToUInt32($bytes, 0x3C)
    if ($peOffset -gt ($bytes.Length - 24) -or
        $bytes[$peOffset] -ne 0x50 -or $bytes[$peOffset + 1] -ne 0x45 -or
        $bytes[$peOffset + 2] -ne 0 -or $bytes[$peOffset + 3] -ne 0) {
        throw "EFI image has an invalid PE signature: $Path"
    }

    $machine = [BitConverter]::ToUInt16($bytes, [int]$peOffset + 4)
    $optionalSize = [BitConverter]::ToUInt16($bytes, [int]$peOffset + 20)
    $optionalOffset = [int]$peOffset + 24
    if ($machine -ne 0x8664 -or $optionalSize -lt 70 -or
        $optionalOffset -gt ($bytes.Length - $optionalSize)) {
        throw "EFI image is not a complete x64 PE image. No USB files were written."
    }

    $optionalMagic = [BitConverter]::ToUInt16($bytes, $optionalOffset)
    $subsystem = [BitConverter]::ToUInt16($bytes, $optionalOffset + 68)
    if ($optionalMagic -ne 0x20B -or $subsystem -ne 10) {
        throw "Image must be an x64 PE32+ EFI application (subsystem 10). No USB files were written."
    }

    return $true
}

. (Join-Path $PSScriptRoot "ws-env.ps1")

$WsRoot = Get-WsRoot
$Edk2Root = Find-WsEdk2Root -WsRoot $WsRoot
if (-not $Edk2Root) {
    throw "EDK II not found. Run Scripts\setup.ps1 first or set EDK2_ROOT."
}

$ToolChain = Find-WsToolchain -Edk2Root $Edk2Root
$BuildDir = Get-WsBuildDir -WsRoot $WsRoot -BuildTarget $Target -ToolChain $ToolChain
$Application = Join-Path $BuildDir "X64\Firmware\Core\WSFirmwareBootMenuApp\OUTPUT\WSFirmwareBootMenuApp.efi"
if (-not (Test-Path -LiteralPath $Application -PathType Leaf)) {
    throw "Standalone boot menu application not found at '$Application'. Build it first with .\Scripts\build.ps1 $Target."
}

[Test-NaEfiX64Application -Path $Application] | Out-Null
$ApplicationInfo = Get-Item -LiteralPath $Application
Write-Host ("Validated x64 EFI application: {0} ({1:N0} bytes / {2:N2} MiB)" -f $Application, $ApplicationInfo.Length, ($ApplicationInfo.Length / 1MB))

# The repository's published app is unsigned. Do not silently suggest that it
# can boot when firmware Secure Boot policy is enabled.
try {
    $SecureBootEnabled = Confirm-SecureBootUEFI -ErrorAction Stop
    if ($SecureBootEnabled) {
        throw "Secure Boot is enabled. This repository's EFI application is unsigned and may be rejected by firmware. No USB files have been written. Use a build signed by a key trusted by your firmware; do not disable Secure Boot as an automatic workaround."
    }
    Write-Host "Secure Boot: disabled (unsigned test image may be eligible to load; firmware behavior is still not guaranteed)."
} catch {
    if ($_.Exception.Message -like "Secure Boot is enabled.*") {
        throw
    }
    throw "Could not verify Secure Boot state. No USB files have been written. Run PowerShell elevated on a UEFI-booted Windows installation and verify Secure Boot manually. Original error: $($_.Exception.Message)"
}

try {
    $ResolvedRoot = (Resolve-Path -LiteralPath $UsbRoot -ErrorAction Stop).Path
} catch {
    throw "USB root '$UsbRoot' does not exist."
}

$DriveRoot = [System.IO.Path]::GetPathRoot($ResolvedRoot)
if (-not [string]::Equals(
        $ResolvedRoot.TrimEnd('\') + '\',
        $DriveRoot,
        [System.StringComparison]::OrdinalIgnoreCase)) {
    throw "UsbRoot must be a drive root such as E:\; no partitioning or formatting is performed."
}

$Drive = [System.IO.DriveInfo]::new($DriveRoot)
if (-not $Drive.IsReady) {
    throw "USB volume '$DriveRoot' is not ready."
}

# The current repository build is unsigned. Do not pretend it is bootable when
# Secure Boot is enabled; do not change Secure Boot settings automatically.
try {
    $SecureBootEnabled = Confirm-SecureBootUEFI -ErrorAction Stop
    if ($SecureBootEnabled) {
        throw "Secure Boot is enabled. This NA.firmware EFI application is unsigned and is not known to be trusted by your firmware. No USB files were written. Do not disable Secure Boot as a workaround; use an EFI image signed by a key trusted by this PC, then retry."
    }
    Write-Host "Secure Boot: disabled (unsigned test image may be attempted; physical boot is still unverified)." -ForegroundColor Yellow
} catch {
    if ($_.Exception.Message -like "Secure Boot is enabled.*") {
        throw
    }
    throw "Could not determine Secure Boot state: $($_.Exception.Message). No USB files were written. Run PowerShell elevated and verify Secure Boot status before retrying."
}
if ($DriveRoot -notmatch '^[A-Za-z]:\\$') {
    throw "UsbRoot must be a local drive-letter root such as E:\."
}
$DriveLetter = $DriveRoot.Substring(0, 1)
$Partition = Get-Partition -DriveLetter $DriveLetter -ErrorAction Stop
$Disk = Get-Disk -Number $Partition.DiskNumber -ErrorAction Stop
if ($Disk.BusType -ne "USB" -or $Partition.IsBoot -or $Partition.IsSystem) {
    throw "The selected volume is not a non-system USB partition. No files were written."
}
if ($Drive.DriveFormat -notin @("FAT", "FAT32")) {
    throw "UEFI USB installation requires a FAT/FAT32 volume; '$DriveRoot' is $($Drive.DriveFormat). No formatting was performed."
}

$BootDirectory = Join-Path $DriveRoot "EFI\BOOT"
$Destination = Join-Path $BootDirectory "BOOTX64.EFI"
$TemporaryDestination = Join-Path $BootDirectory "BOOTX64.EFI.na-tmp"
if (Test-Path -LiteralPath $Destination) {
    throw "Refusing to overwrite existing '$Destination'. Use a separate USB or preserve and move that file yourself."
}
if (Test-Path -LiteralPath $TemporaryDestination) {
    throw "Refusing to overwrite prior temporary file '$TemporaryDestination'. Inspect it and remove it manually before retrying."
}

New-Item -ItemType Directory -Path $BootDirectory -Force | Out-Null
Copy-Item -LiteralPath $Application -Destination $TemporaryDestination

$SourceHash = (Get-FileHash -LiteralPath $Application -Algorithm SHA256).Hash
$TemporaryHash = (Get-FileHash -LiteralPath $TemporaryDestination -Algorithm SHA256).Hash
if ($SourceHash -ne $TemporaryHash) {
    Remove-Item -LiteralPath $TemporaryDestination
    throw "Copied file hash does not match; temporary copy removed and the existing boot path was left unchanged."
}

Move-Item -LiteralPath $TemporaryDestination -Destination $Destination -NoClobber

Write-Host "Installed standalone NA boot menu application: $Destination"
Write-Host "SHA-256: $SourceHash"
Write-Host "No firmware boot variables were changed."
Write-Host "Use the motherboard's one-time boot menu to select this USB; do not change BootOrder for this test."
Write-Warning "Windows chaining has not been validated on the target firmware. Keep the original Windows Boot Manager entry available."
