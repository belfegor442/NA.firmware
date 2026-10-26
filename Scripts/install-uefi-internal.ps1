#Requires -Version 5.1
<#
.SYNOPSIS
    Installs, updates, verifies, or removes the NA UEFI startup application on the Windows system ESP.
.DESCRIPTION
    Installation writes only EFI\NorthAssembly, one Boot#### variable, and
    adds that option to BootOrder. Without -MakeDefault it is appended after
    existing options; with -MakeDefault it is placed first. The ShouldProcess
    confirmation is mandatory for installation and removal.
    Secure Boot enabled or unreadable, untrusted signing, invalid ESP layout,
    or an unverified installed image blocks installation.
.PARAMETER Action
    Install, MakeDefault, Update, Verify, ReadLog, Uninstall, Plan, or SelfTest.
    MakeDefault moves the verified NA entry to the front of BootOrder and
    removes duplicate NA references while preserving all other entries.
    Update replaces only the manifest-owned NA EFI image and does not modify
    firmware variables. ReadLog temporarily mounts the ESP and displays NA's
    boot-diagnostic.log. Plan is read-only; -WhatIf previews installation.
.PARAMETER ApplicationPath
    Optional x64 EFI application to install. Defaults to the DEBUG build output.
.PARAMETER Target
    Build target used to locate the default application.
.PARAMETER MakeDefault
    Explicitly place North Assembly before existing entries in BootOrder.
    Without this switch, the entry is appended and Windows remains first.
#>

[CmdletBinding(SupportsShouldProcess = $true, ConfirmImpact = "High")]
param(
    [ValidateSet("Install", "MakeDefault", "Update", "Verify", "ReadLog", "Uninstall", "Plan", "SelfTest")]
    [string]$Action = "Install",

    [string]$ApplicationPath,

    [ValidateSet("DEBUG", "RELEASE", "NOOPT")]
    [string]$Target = "DEBUG",

    [switch]$MakeDefault
)

Set-StrictMode -Version Latest
$ErrorActionPreference = "Stop"

$script:FirmwareGuid = "{8BE4DF61-93CA-11D2-AA0D-00E098032B8C}"
$script:SecureBootGuid = "{8BE4DF61-93CA-11D2-AA0D-00E098032B8C}"
$script:VariableAttributes = 7
$script:EntryDescription = "North Assembly"
$script:RelativeDirectory = "EFI\NorthAssembly"
$script:RelativeImage = "EFI\NorthAssembly\WSFirmwareBootMenuApp.efi"
$script:ManifestName = "install-state.json"
$script:NativeTypeName = "NaFirmwareEnvironmentNative"

if (-not ("$($script:NativeTypeName)" -as [type])) {
    Add-Type -TypeDefinition @"
using System;
using System.Runtime.InteropServices;

public static class NaFirmwareEnvironmentNative
{
    [DllImport("kernel32.dll", EntryPoint = "GetFirmwareEnvironmentVariableExW",
        CharSet = CharSet.Unicode, SetLastError = true)]
    public static extern uint GetFirmwareEnvironmentVariableEx(
        string name, string guid, byte[] buffer, uint size, out uint attributes);

    [DllImport("kernel32.dll", EntryPoint = "SetFirmwareEnvironmentVariableExW",
        CharSet = CharSet.Unicode, SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    public static extern bool SetFirmwareEnvironmentVariableEx(
        string name, string guid, byte[] buffer, uint size, uint attributes);

    [DllImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    public static extern bool CloseHandle(IntPtr handle);

    [DllImport("kernel32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    public static extern bool OpenProcessToken(IntPtr process, uint access, out IntPtr token);

    [DllImport("advapi32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    public static extern bool LookupPrivilegeValue(
        string systemName, string name, out Luid luid);

    [DllImport("advapi32.dll", SetLastError = true)]
    [return: MarshalAs(UnmanagedType.Bool)]
    public static extern bool AdjustTokenPrivileges(
        IntPtr token, [MarshalAs(UnmanagedType.Bool)] bool disableAll,
        ref TokenPrivileges newState, uint bufferLength,
        IntPtr previousState, IntPtr returnLength);

    [StructLayout(LayoutKind.Sequential)]
    public struct Luid
    {
        public uint LowPart;
        public int HighPart;
    }

    [StructLayout(LayoutKind.Sequential)]
    public struct TokenPrivileges
    {
        public uint PrivilegeCount;
        public Luid Luid;
        public uint Attributes;
    }
}
"@
}

function Get-FileSha256 {
    param([Parameter(Mandatory = $true)][string]$Path)
    $stream = [IO.File]::OpenRead($Path)
    $sha = [Security.Cryptography.SHA256]::Create()
    try {
        return ([BitConverter]::ToString($sha.ComputeHash($stream))).Replace("-", "")
    } finally {
        $sha.Dispose()
        $stream.Dispose()
    }
}

function Test-Administrator {
    $identity = [Security.Principal.WindowsIdentity]::GetCurrent()
    $principal = New-Object Security.Principal.WindowsPrincipal($identity)
    return $principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

function Enable-FirmwareWritePrivilege {
    $token = [IntPtr]::Zero
    $process = [System.Diagnostics.Process]::GetCurrentProcess().Handle
    if (-not [NaFirmwareEnvironmentNative]::OpenProcessToken($process, 0x0028, [ref]$token)) {
        throw "Cannot open the process token to enable SeSystemEnvironmentPrivilege (Win32 $([Runtime.InteropServices.Marshal]::GetLastWin32Error()))."
    }

    try {
        $luid = New-Object NaFirmwareEnvironmentNative+Luid
        if (-not [NaFirmwareEnvironmentNative]::LookupPrivilegeValue($null, "SeSystemEnvironmentPrivilege", [ref]$luid)) {
            throw "Cannot resolve SeSystemEnvironmentPrivilege (Win32 $([Runtime.InteropServices.Marshal]::GetLastWin32Error()))."
        }

        $state = New-Object NaFirmwareEnvironmentNative+TokenPrivileges
        $state.PrivilegeCount = 1
        $state.Luid = $luid
        $state.Attributes = 2
        if (-not [NaFirmwareEnvironmentNative]::AdjustTokenPrivileges($token, $false, [ref]$state, 0, [IntPtr]::Zero, [IntPtr]::Zero)) {
            throw "Cannot enable SeSystemEnvironmentPrivilege (Win32 $([Runtime.InteropServices.Marshal]::GetLastWin32Error()))."
        }
        $lastError = [Runtime.InteropServices.Marshal]::GetLastWin32Error()
        if ($lastError -eq 1300) {
            throw "SeSystemEnvironmentPrivilege is not assigned to this elevated account."
        }
    } finally {
        [void][NaFirmwareEnvironmentNative]::CloseHandle($token)
    }
}

function Get-FirmwareVariable {
    param(
        [Parameter(Mandatory = $true)][string]$Name,
        [string]$Guid = $script:FirmwareGuid
    )

    $buffer = New-Object byte[] 65536
    [uint32]$attributes = 0
    $size = [NaFirmwareEnvironmentNative]::GetFirmwareEnvironmentVariableEx(
        $Name, $Guid, $buffer, [uint32]$buffer.Length, [ref]$attributes)
    if ($size -eq 0) {
        $errorCode = [Runtime.InteropServices.Marshal]::GetLastWin32Error()
        if ($errorCode -in @(2, 203)) {
            return $null
        }
        throw "Cannot read UEFI variable '$Name' (Win32 $errorCode)."
    }

    $data = New-Object byte[] $size
    [Array]::Copy($buffer, $data, $size)
    return [pscustomobject]@{ Data = $data; Attributes = $attributes }
}

function Set-FirmwareVariable {
    param(
        [Parameter(Mandatory = $true)][string]$Name,
        [AllowNull()][byte[]]$Data,
        [uint32]$Attributes = $script:VariableAttributes,
        [string]$Guid = $script:FirmwareGuid
    )

    $size = if ($null -eq $Data) { [uint32]0 } else { [uint32]$Data.Length }
    if (-not [NaFirmwareEnvironmentNative]::SetFirmwareEnvironmentVariableEx(
            $Name, $Guid, $Data, $size, $Attributes)) {
        $errorCode = [Runtime.InteropServices.Marshal]::GetLastWin32Error()
        throw "Cannot write UEFI variable '$Name' (Win32 $errorCode)."
    }
}

function Get-SystemEsp {
    $systemDrive = $env:SystemDrive.TrimEnd(":")
    $windowsPartition = Get-Partition -DriveLetter $systemDrive -ErrorAction Stop
    $efiPartitions = @(Get-Partition -DiskNumber $windowsPartition.DiskNumber |
        Where-Object { $_.GptType -eq "{C12A7328-F81F-11D2-BA4B-00A0C93EC93B}" })
    if ($efiPartitions.Count -ne 1) {
        throw "Expected exactly one GPT EFI System Partition on the Windows system disk; found $($efiPartitions.Count). No changes made."
    }

    $partition = $efiPartitions[0]
    $volume = Get-Volume -Partition $partition -ErrorAction Stop
    if ($null -eq $volume -or
        -not $volume.PSObject.Properties["FileSystem"] -or
        -not $volume.PSObject.Properties["SizeRemaining"]) {
        throw "Windows Storage could not provide filesystem and free-space metadata for ESP partition $($partition.PartitionNumber). Run this check from an elevated 64-bit PowerShell session; no changes made."
    }
    if ($volume.FileSystem -notin @("FAT", "FAT32")) {
        throw "The system EFI partition filesystem is '$($volume.FileSystem)', not FAT/FAT32. No changes made."
    }
    if ($volume.SizeRemaining -lt 2MB) {
        throw "The system EFI partition has less than 2 MiB free. No changes made."
    }
    if ($partition.Size -le 0 -or $partition.Offset -lt 0) {
        throw "The EFI partition has invalid geometry. No changes made."
    }

    return [pscustomobject]@{
        Partition = $partition
        Volume = $volume
        Disk = Get-Disk -Number $partition.DiskNumber -ErrorAction Stop
        WindowsPartition = $windowsPartition
    }
}

function Get-BootOrder {
    $variable = Get-FirmwareVariable -Name "BootOrder"
    if ($null -eq $variable) {
        return [pscustomobject]@{ Numbers = [uint16[]]@(); Attributes = [uint32]$script:VariableAttributes }
    }
    if (($variable.Data.Length -eq 0) -or (($variable.Data.Length % 2) -ne 0)) {
        throw "UEFI BootOrder is empty or malformed. No changes made."
    }

    $numbers = New-Object 'System.Collections.Generic.List[UInt16]'
    for ($offset = 0; $offset -lt $variable.Data.Length; $offset += 2) {
        $numbers.Add([BitConverter]::ToUInt16($variable.Data, $offset))
    }
    return [pscustomobject]@{ Numbers = [uint16[]]$numbers.ToArray(); Attributes = [uint32]$variable.Attributes }
}

function ConvertTo-BootOrderBytes {
    param([uint16[]]$Numbers)
    $bytes = New-Object byte[] ($Numbers.Length * 2)
    for ($index = 0; $index -lt $Numbers.Length; $index++) {
        [Array]::Copy([BitConverter]::GetBytes($Numbers[$index]), 0, $bytes, $index * 2, 2)
    }
    return ,$bytes
}

function Get-InstalledBootOrder {
    param(
        [Parameter(Mandatory = $true)][uint16[]]$OriginalNumbers,
        [Parameter(Mandatory = $true)][uint16]$BootOptionNumber,
        [uint16[]]$RemoveNumbers = @(),
        [switch]$MakeDefault
    )
    $remainingNumbers = @($OriginalNumbers | Where-Object {
        $_ -ne $BootOptionNumber -and $_ -notin $RemoveNumbers
    })
    if ($MakeDefault) {
        return ,([uint16[]](@($BootOptionNumber) + $remainingNumbers))
    }
    return ,([uint16[]]($remainingNumbers + @($BootOptionNumber)))
}

function Test-BootOrderEquals {
    param(
        [Parameter(Mandatory = $true)][uint16[]]$Left,
        [Parameter(Mandatory = $true)][uint16[]]$Right
    )
    if ($Left.Length -ne $Right.Length) { return $false }
    for ($index = 0; $index -lt $Left.Length; $index++) {
        if ($Left[$index] -ne $Right[$index]) { return $false }
    }
    return $true
}

function ConvertTo-EfiLoadOption {
    param(
        [Parameter(Mandatory = $true)]$Partition,
        [Parameter(Mandatory = $true)][string]$Path
    )

    $sectorSize = [uint64]$Partition.Disk.LogicalSectorSize
    if ($sectorSize -eq 0 -or ($Partition.Partition.Offset % $sectorSize) -ne 0 -or
        ($Partition.Partition.Size % $sectorSize) -ne 0) {
        throw "EFI partition geometry is not aligned to the disk logical sector size."
    }
    $startLba = [uint64]($Partition.Partition.Offset / $sectorSize)
    $endLba = [uint64]($startLba + ($Partition.Partition.Size / $sectorSize) - 1)
    $partitionGuid = [guid]$Partition.Partition.Guid

    $devicePath = New-Object byte[] 0
    $hdNode = New-Object byte[] 42
    $hdNode[0] = 4
    $hdNode[1] = 1
    [Array]::Copy([BitConverter]::GetBytes([uint16]42), 0, $hdNode, 2, 2)
    [Array]::Copy([BitConverter]::GetBytes([uint32]$Partition.Partition.PartitionNumber), 0, $hdNode, 4, 4)
    [Array]::Copy([BitConverter]::GetBytes($startLba), 0, $hdNode, 8, 8)
    [Array]::Copy([BitConverter]::GetBytes($endLba), 0, $hdNode, 16, 8)
    [Array]::Copy($partitionGuid.ToByteArray(), 0, $hdNode, 24, 16)
    $hdNode[40] = 2
    $hdNode[41] = 2

    $pathBytes = [Text.Encoding]::Unicode.GetBytes($Path + [char]0)
    $fileNodeLength = [uint16](4 + $pathBytes.Length)
    $fileNode = New-Object byte[] $fileNodeLength
    $fileNode[0] = 4
    $fileNode[1] = 4
    [Array]::Copy([BitConverter]::GetBytes($fileNodeLength), 0, $fileNode, 2, 2)
    [Array]::Copy($pathBytes, 0, $fileNode, 4, $pathBytes.Length)

    $endNode = [byte[]](0x7F, 0xFF, 0x04, 0x00)
    $devicePath = $hdNode + $fileNode + $endNode
    $description = [Text.Encoding]::Unicode.GetBytes($script:EntryDescription + [char]0)
    $option = New-Object byte[] (6 + $description.Length + $devicePath.Length)
    [Array]::Copy([BitConverter]::GetBytes([uint32]1), 0, $option, 0, 4)
    [Array]::Copy([BitConverter]::GetBytes([uint16]$devicePath.Length), 0, $option, 4, 2)
    [Array]::Copy($description, 0, $option, 6, $description.Length)
    [Array]::Copy($devicePath, 0, $option, 6 + $description.Length, $devicePath.Length)
    return ,$option
}

function Test-EfiLoadOption {
    param([byte[]]$Data, [string]$ExpectedPath, [string]$ExpectedPartitionGuid)
    if ($null -eq $Data -or $Data.Length -lt 56) { return $false }
    $filePathLength = [BitConverter]::ToUInt16($Data, 4)
    $offset = 6
    while (($offset + 2) -le $Data.Length -and
        -not (($Data[$offset] -eq 0) -and ($Data[$offset + 1] -eq 0))) {
        $offset += 2
    }
    if ($offset + 2 -gt $Data.Length) { return $false }
    $description = [Text.Encoding]::Unicode.GetString($Data, 6, $offset - 6)
    if (-not [string]::Equals($description, $script:EntryDescription, [StringComparison]::Ordinal)) {
        return $false
    }
    $offset += 2
    if ($offset + $filePathLength -gt $Data.Length -or $filePathLength -lt 50) { return $false }

    $hdNode = $Data[$offset..($offset + 41)]
    if ($hdNode[0] -ne 4 -or $hdNode[1] -ne 1 -or
        [BitConverter]::ToUInt16($hdNode, 2) -ne 42 -or
        $hdNode[40] -ne 2 -or $hdNode[41] -ne 2) {
        return $false
    }
    $actualGuid = [guid]::new([byte[]]$hdNode[24..39])
    if ($actualGuid -ne [guid]$ExpectedPartitionGuid) { return $false }

    $cursor = $offset + 42
    $pathText = $null
    while ($cursor + 4 -le $offset + $filePathLength) {
        $nodeType = $Data[$cursor]
        $nodeSubType = $Data[$cursor + 1]
        $nodeLength = [BitConverter]::ToUInt16($Data, $cursor + 2)
        if ($nodeLength -lt 4 -or $cursor + $nodeLength -gt $offset + $filePathLength) { return $false }
        if ($nodeType -eq 4 -and $nodeSubType -eq 4) {
            $pathText = [Text.Encoding]::Unicode.GetString($Data, $cursor + 4, $nodeLength - 4).TrimEnd([char]0)
        }
        $cursor += $nodeLength
    }
    return ($cursor -eq $offset + $filePathLength -and
        [string]::Equals($pathText, $ExpectedPath, [StringComparison]::OrdinalIgnoreCase))
}

function Get-NorthAssemblyBootOptionNumbers {
    param(
        [Parameter(Mandatory = $true)][uint16[]]$Numbers,
        [Parameter(Mandatory = $true)][string]$PartitionGuid,
        [uint16]$ExcludeNumber = [uint16]::MaxValue
    )
    $matches = New-Object 'System.Collections.Generic.List[UInt16]'
    foreach ($number in $Numbers) {
        if ($number -eq $ExcludeNumber) { continue }
        $variable = Get-FirmwareVariable -Name ("Boot{0:X4}" -f [int]$number)
        if ($null -ne $variable -and
            (Test-EfiLoadOption -Data $variable.Data `
                -ExpectedPath ("\EFI\NorthAssembly\WSFirmwareBootMenuApp.efi") `
                -ExpectedPartitionGuid $PartitionGuid)) {
            $matches.Add([uint16]$number)
        }
    }
    return ,([uint16[]]$matches.ToArray())
}

function Get-FreeBootOptionNumber {
    param([uint16[]]$ReservedNumbers = @())
    for ($number = 0; $number -le 0xFFFF; $number++) {
        if ([uint16]$number -in $ReservedNumbers) { continue }
        $variableName = "Boot{0:X4}" -f $number
        if ($null -eq (Get-FirmwareVariable -Name $variableName)) {
            return [uint16]$number
        }
    }
    throw "No unused Boot#### variable is available."
}

function Get-SecureBootState {
    try {
        Enable-FirmwareWritePrivilege
        $variable = Get-FirmwareVariable -Name "SecureBoot" -Guid $script:SecureBootGuid
    } catch {
        return "Unreadable: $($_.Exception.Message)"
    }
    if ($null -eq $variable -or $variable.Data.Length -ne 1) {
        return "Unknown"
    }
    if ($variable.Data[0] -eq 0) { return "Disabled" }
    if ($variable.Data[0] -eq 1) { return "Enabled" }
    return "Invalid"
}

function Get-DefaultApplication {
    if ($ApplicationPath) {
        $fullPath = [IO.Path]::GetFullPath($ApplicationPath)
        if (-not [IO.File]::Exists($fullPath)) {
            throw "EFI application file does not exist at '$fullPath'."
        }
        return $fullPath
    }
    . (Join-Path $PSScriptRoot "ws-env.ps1")
    $wsRoot = Get-WsRoot
    $edk2Root = Find-WsEdk2Root -WsRoot $wsRoot
    if (-not $edk2Root) {
        throw "EDK II not found; build the project first or pass -ApplicationPath."
    }
    $toolchain = Find-WsToolchain -Edk2Root $edk2Root
    $buildDir = Get-WsBuildDir -WsRoot $wsRoot -BuildTarget $Target -ToolChain $toolchain
    $path = Join-Path $buildDir "X64\Firmware\Core\WSFirmwareBootMenuApp\OUTPUT\WSFirmwareBootMenuApp.efi"
    $fullPath = [IO.Path]::GetFullPath($path)
    if (-not [IO.File]::Exists($fullPath)) {
        throw "Standalone UEFI boot menu application not found at '$fullPath'. Build it first."
    }
    return $fullPath
}

function Test-EfiX64Application {
    param([string]$Path)
    $bytes = [IO.File]::ReadAllBytes($Path)
    if ($bytes.Length -lt 256 -or $bytes[0] -ne 0x4D -or $bytes[1] -ne 0x5A) {
        throw "EFI application is not a valid PE image."
    }
    $peOffset = [BitConverter]::ToInt32($bytes, 0x3C)
    if ($peOffset -lt 64 -or $peOffset + 24 -gt $bytes.Length -or
        $bytes[$peOffset] -ne 0x50 -or $bytes[$peOffset + 1] -ne 0x45 -or
        $bytes[$peOffset + 2] -ne 0 -or $bytes[$peOffset + 3] -ne 0) {
        throw "EFI application has an invalid PE header."
    }
    if ([BitConverter]::ToUInt16($bytes, $peOffset + 4) -ne 0x8664) {
        throw "EFI application is not x64."
    }
    $optionalSize = [BitConverter]::ToUInt16($bytes, $peOffset + 20)
    $optionalOffset = $peOffset + 24
    if ($optionalSize -lt 112 -or $optionalOffset + $optionalSize -gt $bytes.Length -or
        [BitConverter]::ToUInt16($bytes, $optionalOffset) -ne 0x20B) {
        throw "EFI application does not have a valid PE32+ optional header."
    }
    if ([BitConverter]::ToUInt16($bytes, $optionalOffset + 68) -ne 10) {
        throw "PE image is not an EFI application (IMAGE_SUBSYSTEM_EFI_APPLICATION)."
    }
    return $bytes
}

function Get-EspMount {
    param($SystemEsp)
    $mountPoint = Join-Path $env:TEMP ("NA-ESP-" + [guid]::NewGuid().ToString("N"))
    [void](New-Item -ItemType Directory -Path $mountPoint)
    try {
        Add-PartitionAccessPath -InputObject $SystemEsp.Partition -AccessPath ($mountPoint + "\") -ErrorAction Stop
    } catch {
        Remove-Item -LiteralPath $mountPoint -Force -ErrorAction SilentlyContinue
        throw "Could not temporarily mount the Windows system ESP: $($_.Exception.Message)"
    }
    return [pscustomobject]@{ Root = $mountPoint; AccessPath = ($mountPoint + "\") }
}

function Remove-EspMount {
    param($Mount)
    if ($null -eq $Mount) { return }
    Remove-PartitionAccessPath -InputObject $script:SystemEsp.Partition -AccessPath $Mount.AccessPath -ErrorAction Stop
    Remove-Item -LiteralPath $Mount.Root -Force -ErrorAction Stop
}

function Read-InstallManifest {
    param([string]$ManifestPath)
    if (-not (Test-Path -LiteralPath $ManifestPath -PathType Leaf)) {
        throw "NA install manifest is missing at '$ManifestPath'; refusing to infer file/entry ownership."
    }
    try {
        $manifest = Get-Content -LiteralPath $ManifestPath -Raw | ConvertFrom-Json -ErrorAction Stop
    } catch {
        throw "NA install manifest is invalid; refusing to remove files or UEFI entries."
    }
    if ($manifest.Schema -ne 1 -or $manifest.Description -ne $script:EntryDescription -or
        $manifest.ImagePath -ne $script:RelativeImage -or
        $manifest.PartitionGuid -ne [string]$script:SystemEsp.Partition.Guid -or
        $manifest.BootOptionNumber -lt 0 -or $manifest.BootOptionNumber -gt 65535) {
        throw "NA install manifest identity does not match this ESP; refusing to modify it."
    }
    return $manifest
}

function Invoke-Verify {
    param($Mount)
    Enable-FirmwareWritePrivilege
    $directory = Join-Path $Mount.Root $script:RelativeDirectory
    $manifestPath = Join-Path $directory $script:ManifestName
    $manifest = Read-InstallManifest -ManifestPath $manifestPath
    $imagePath = Join-Path $Mount.Root $script:RelativeImage
    if (-not (Test-Path -LiteralPath $imagePath -PathType Leaf)) {
        throw "Installed NA EFI image is missing."
    }
    $actualHash = Get-FileSha256 -Path $imagePath
    if ($actualHash -ne $manifest.Sha256) { throw "Installed EFI image hash does not match the install manifest." }

    $bootVariableName = "Boot{0:X4}" -f [int]$manifest.BootOptionNumber
    $bootVariable = Get-FirmwareVariable -Name $bootVariableName
    if ($null -eq $bootVariable -or
        -not (Test-EfiLoadOption -Data $bootVariable.Data -ExpectedPath ("\EFI\NorthAssembly\WSFirmwareBootMenuApp.efi") -ExpectedPartitionGuid ([string]$script:SystemEsp.Partition.Guid))) {
        throw "UEFI entry $bootVariableName is missing or does not point to this NA image and ESP."
    }
    $order = Get-BootOrder
    if ($manifest.BootOptionNumber -notin $order.Numbers) {
        throw "UEFI entry exists but is not present in BootOrder and is not guaranteed selectable."
    }
    Write-Host "Verified x64 EFI image SHA-256: $actualHash"
    Write-Host "Verified UEFI entry $bootVariableName targets $script:RelativeImage on ESP $($script:SystemEsp.Partition.Guid)."
    Write-Host "Existing Windows Boot Manager files were not accessed or modified."
}

function Invoke-MakeDefault {
    if (-not (Test-Administrator)) {
        throw "MakeDefault requires an elevated Administrator PowerShell session. No firmware changes made."
    }

    Enable-FirmwareWritePrivilege
    $script:SystemEsp = Get-SystemEsp
    $mount = Get-EspMount -SystemEsp $script:SystemEsp
    try {
        $directory = Join-Path $mount.Root $script:RelativeDirectory
        $manifest = Read-InstallManifest -ManifestPath (Join-Path $directory $script:ManifestName)
        if ($manifest.State -ne "Installed") {
            throw "NA installation is not in the Installed state; refusing to change BootOrder."
        }

        $imagePath = Join-Path $mount.Root $script:RelativeImage
        if (-not (Test-Path -LiteralPath $imagePath -PathType Leaf) -or
            (Get-FileSha256 -Path $imagePath) -ne $manifest.Sha256) {
            throw "NA EFI image is missing or does not match its manifest; refusing to change BootOrder."
        }

        $bootNumber = [uint16]$manifest.BootOptionNumber
        $bootVariableName = "Boot{0:X4}" -f [int]$bootNumber
        $bootVariable = Get-FirmwareVariable -Name $bootVariableName
        if ($null -eq $bootVariable -or
            -not (Test-EfiLoadOption -Data $bootVariable.Data `
                -ExpectedPath ("\EFI\NorthAssembly\WSFirmwareBootMenuApp.efi") `
                -ExpectedPartitionGuid ([string]$script:SystemEsp.Partition.Guid))) {
            throw "UEFI entry $bootVariableName does not identify this NA image and ESP."
        }

        $originalOrder = Get-BootOrder
        if ($bootNumber -notin $originalOrder.Numbers) {
            throw "UEFI entry $bootVariableName is not in BootOrder; refusing to add an unverified firmware entry."
        }
        $duplicateNumbers = Get-NorthAssemblyBootOptionNumbers `
            -Numbers $originalOrder.Numbers `
            -PartitionGuid ([string]$script:SystemEsp.Partition.Guid) `
            -ExcludeNumber $bootNumber
        $newOrder = Get-InstalledBootOrder `
            -OriginalNumbers $originalOrder.Numbers `
            -BootOptionNumber $bootNumber `
            -RemoveNumbers $duplicateNumbers `
            -MakeDefault

        $description = "place verified North Assembly first in BootOrder and remove only duplicate NA references; preserve all other entries"
        if (-not $PSCmdlet.ShouldProcess("BootOrder", $description)) { return }

        try {
            Set-FirmwareVariable -Name "BootOrder" `
                -Data (ConvertTo-BootOrderBytes -Numbers $newOrder) `
                -Attributes $originalOrder.Attributes
            $verifiedOrder = Get-BootOrder
            if (-not (Test-BootOrderEquals -Left $verifiedOrder.Numbers -Right $newOrder)) {
                throw "BootOrder read-back did not match the requested NA-first order."
            }
        } catch {
            $updateError = $_
            try {
                $currentOrder = Get-BootOrder
                if (Test-BootOrderEquals -Left $currentOrder.Numbers -Right $newOrder) {
                    Set-FirmwareVariable -Name "BootOrder" `
                        -Data (ConvertTo-BootOrderBytes -Numbers $originalOrder.Numbers) `
                        -Attributes $originalOrder.Attributes
                    $restoredOrder = Get-BootOrder
                    if (-not (Test-BootOrderEquals -Left $restoredOrder.Numbers -Right $originalOrder.Numbers)) {
                        throw "BootOrder rollback read-back did not match the original order."
                    }
                } elseif (-not (Test-BootOrderEquals -Left $currentOrder.Numbers -Right $originalOrder.Numbers)) {
                    throw "BootOrder changed concurrently; refusing to overwrite the current order."
                }
            } catch {
                throw "Could not safely set North Assembly first: $($updateError.Exception.Message) Rollback needs inspection: $($_.Exception.Message)"
            }
            throw "Could not set North Assembly first; the original BootOrder was preserved: $($updateError.Exception.Message)"
        }

        Write-Host "Verified NA EFI image and entry."
        Write-Host "North Assembly is first in BootOrder; $($duplicateNumbers.Count) duplicate NA reference(s) were removed."
        Write-Host "All non-NA BootOrder entries retain their relative order."
    } finally {
        Remove-EspMount -Mount $mount
    }
}

function Invoke-ReadDiagnosticLog {
    if (-not (Test-Administrator)) {
        throw "ReadLog requires an elevated Administrator PowerShell session to mount the ESP. No firmware changes are made."
    }

    $script:SystemEsp = Get-SystemEsp
    $mount = Get-EspMount -SystemEsp $script:SystemEsp
    try {
        $logPath = Join-Path $mount.Root "EFI\NorthAssembly\boot-diagnostic.log"
        if (-not (Test-Path -LiteralPath $logPath -PathType Leaf)) {
            throw "NA boot diagnostic log not found at '$logPath'. Select North Assembly once and wait at least 10 seconds before reading it."
        }
        $log = Get-Content -LiteralPath $logPath -Raw -ErrorAction Stop
        Write-Host "NA UEFI boot diagnostic log ($($script:SystemEsp.Partition.Guid)):"
        Write-Output $log
    } finally {
        Remove-EspMount -Mount $mount
    }
}

function Invoke-Update {
    $application = Get-DefaultApplication
    [void](Test-EfiX64Application -Path $application)
    $sourceHash = Get-FileSha256 -Path $application

    if (-not (Test-Administrator)) {
        throw "Update requires an elevated Administrator PowerShell session. No system changes made."
    }
    $secureBoot = Get-SecureBootState
    if ($secureBoot -ne "Disabled") {
        throw "Update blocked: Secure Boot state is '$secureBoot'. The unsigned EFI image is not certified for this policy; no files or firmware variables changed."
    }

    Enable-FirmwareWritePrivilege
    $systemEsp = Get-SystemEsp
    $script:SystemEsp = $systemEsp
    $mount = $null
    $updated = $false
    $mount = Get-EspMount -SystemEsp $systemEsp
    try {
        $directory = Join-Path $mount.Root $script:RelativeDirectory
        $manifestPath = Join-Path $directory $script:ManifestName
        $imagePath = Join-Path $mount.Root $script:RelativeImage
        $manifest = Read-InstallManifest -ManifestPath $manifestPath

        if ($manifest.State -ne "Installed") {
            throw "Existing NA installation is not in the Installed state; refusing to update it."
        }
        if (-not (Test-Path -LiteralPath $imagePath -PathType Leaf)) {
            throw "Installed NA EFI image is missing; refusing to update an incomplete installation."
        }

        $installedHash = Get-FileSha256 -Path $imagePath
        if ($installedHash -ne $manifest.Sha256) {
            throw "Installed NA EFI image hash does not match its manifest; refusing to overwrite an unverified file."
        }

        $bootNumber = [uint16]$manifest.BootOptionNumber
        $bootVariableName = "Boot{0:X4}" -f [int]$bootNumber
        $bootVariable = Get-FirmwareVariable -Name $bootVariableName
        if ($null -eq $bootVariable -or
            -not (Test-EfiLoadOption -Data $bootVariable.Data `
                    -ExpectedPath ("\EFI\NorthAssembly\WSFirmwareBootMenuApp.efi") `
                    -ExpectedPartitionGuid ([string]$systemEsp.Partition.Guid))) {
            throw "UEFI entry $bootVariableName is missing or does not target this NA image and ESP; refusing update."
        }
        $order = Get-BootOrder
        if ($bootNumber -notin $order.Numbers) {
            throw "UEFI entry $bootVariableName is not in BootOrder; refusing update because the installation is not selectable."
        }

        $stagedImage = $imagePath + ".na-update"
        $backupImage = $imagePath + ".na-backup"
        $stagedManifest = $manifestPath + ".na-update"
        $backupManifest = $manifestPath + ".na-backup"
        foreach ($temporaryPath in @($stagedImage, $backupImage, $stagedManifest, $backupManifest)) {
            if (Test-Path -LiteralPath $temporaryPath) {
                throw "Update recovery file already exists at '$temporaryPath'; inspect it before retrying."
            }
        }

        $processDescription = "replace only the verified NA EFI image; preserve BootOrder, all UEFI variables, and Windows files"
        if (-not $PSCmdlet.ShouldProcess($imagePath, $processDescription)) {
            return
        }

        $manifest.Sha256 = $sourceHash
        $updateUtc = [DateTime]::UtcNow.ToString("o")
        $manifest | Add-Member -NotePropertyName UpdatedUtc -NotePropertyValue $updateUtc -Force
        try {
            Copy-Item -LiteralPath $application -Destination $stagedImage
            if ((Get-FileSha256 -Path $stagedImage) -ne $sourceHash) {
                throw "Staged EFI image failed SHA-256 verification."
            }
            [IO.File]::WriteAllText(
                $stagedManifest,
                ($manifest | ConvertTo-Json -Depth 5),
                (New-Object Text.UTF8Encoding($false)))

            [IO.File]::Move($imagePath, $backupImage)
            [IO.File]::Move($stagedImage, $imagePath)
            if ((Get-FileSha256 -Path $imagePath) -ne $sourceHash) {
                throw "Updated EFI image failed post-replacement SHA-256 verification."
            }

            [IO.File]::Move($manifestPath, $backupManifest)
            [IO.File]::Move($stagedManifest, $manifestPath)
            $verifiedManifest = Read-InstallManifest -ManifestPath $manifestPath
            if ($verifiedManifest.Sha256 -ne $sourceHash -or
                (Get-FileSha256 -Path $imagePath) -ne $verifiedManifest.Sha256) {
                throw "Updated image and install manifest did not verify after replacement."
            }
            $updated = $true
        } catch {
            $updateError = $_
            $rollbackErrors = New-Object System.Collections.Generic.List[string]

            if (Test-Path -LiteralPath $backupManifest -PathType Leaf) {
                try {
                    if (Test-Path -LiteralPath $manifestPath -PathType Leaf) {
                        $currentManifest = Read-InstallManifest -ManifestPath $manifestPath
                        if ($currentManifest.Sha256 -ne $sourceHash -or
                            $currentManifest.UpdatedUtc -ne $updateUtc) {
                            throw "Current manifest changed during update; preserving it for manual inspection."
                        }
                        Remove-Item -LiteralPath $manifestPath -Force
                    }
                    [IO.File]::Move($backupManifest, $manifestPath)
                } catch {
                    $rollbackErrors.Add("manifest rollback failed: $($_.Exception.Message)")
                }
            }
            if (Test-Path -LiteralPath $backupImage -PathType Leaf) {
                try {
                    if (Test-Path -LiteralPath $imagePath -PathType Leaf) {
                        if ((Get-FileSha256 -Path $imagePath) -ne $sourceHash) {
                            throw "Current EFI image changed during update; preserving it for manual inspection."
                        }
                        Remove-Item -LiteralPath $imagePath -Force
                    }
                    [IO.File]::Move($backupImage, $imagePath)
                } catch {
                    $rollbackErrors.Add("EFI image rollback failed: $($_.Exception.Message)")
                }
            }
            foreach ($temporaryPath in @($stagedImage, $stagedManifest)) {
                if (Test-Path -LiteralPath $temporaryPath -PathType Leaf) {
                    try {
                        Remove-Item -LiteralPath $temporaryPath -Force
                    } catch {
                        $rollbackErrors.Add("temporary file cleanup failed for '$temporaryPath': $($_.Exception.Message)")
                    }
                }
            }
            if ($rollbackErrors.Count -gt 0) {
                throw "Update failed: $($updateError.Exception.Message) Rollback needs manual attention: $($rollbackErrors -join '; ')"
            }
            throw "Update failed and the prior NA image/manifest were restored: $($updateError.Exception.Message)"
        } finally {
            if ($updated) {
                foreach ($backupPath in @($backupImage, $backupManifest)) {
                    if (Test-Path -LiteralPath $backupPath -PathType Leaf) {
                        Remove-Item -LiteralPath $backupPath -Force -ErrorAction Stop
                    }
                }
            }
        }

        Write-Host "Updated and verified $script:RelativeImage (SHA-256 $sourceHash)."
        Write-Host "Boot####, BootOrder, Windows Boot Manager, and all other firmware variables were not changed."
    } finally {
        Remove-EspMount -Mount $mount
    }
}

function Invoke-Install {
    $application = Get-DefaultApplication
    $imageBytes = Test-EfiX64Application -Path $application
    $sourceHash = Get-FileSha256 -Path $application
    if ($Action -ne "Plan" -and -not $WhatIfPreference -and -not (Test-Administrator)) {
        throw "Install requires an elevated Administrator PowerShell session. No system changes made."
    }

    $secureBoot = Get-SecureBootState
    $systemEsp = Get-SystemEsp
    $directory = Join-Path $systemEsp.Volume.UniqueId $script:RelativeDirectory
    Write-Host "Windows system disk: $($systemEsp.Disk.Number) ($($systemEsp.Disk.FriendlyName))"
    Write-Host "EFI System Partition: GPT $($systemEsp.Partition.Guid), $($systemEsp.Volume.FileSystem), $($systemEsp.Volume.SizeRemaining) bytes free"
    Write-Host "UEFI image: $application"
    Write-Host "Image SHA-256: $sourceHash"
    Write-Host "Secure Boot: $secureBoot"

    if (Test-Path -LiteralPath $directory -PathType Container) {
        throw "An NA install directory already exists at '$directory'. No changes made. Run -Action Verify to check the current installation, or -Action Update -Target $Target to replace its EFI image without changing BootOrder."
    }

    if ($Action -eq "Plan" -or $WhatIfPreference) {
        if ($secureBoot -ne "Disabled") {
            Write-Warning "INSTALL BLOCKED: Secure Boot is '$secureBoot'; this EFI image is unsigned and is not certified as trusted by the target firmware."
        }
        if ($MakeDefault) {
            Write-Host "PLAN ONLY: would create $script:RelativeImage, verify its hash, create a unique Boot#### entry, and place NA first in BootOrder."
            Write-Host "This changes the default boot option only after ShouldProcess confirmation. Windows Boot Manager remains in its original relative position."
        } else {
            Write-Host "PLAN ONLY: would create $script:RelativeImage, verify its hash, create a unique Boot#### entry, and append it after the existing BootOrder entries."
            Write-Host "The existing Windows-first order is preserved; BootOrder is backed up in the NA install manifest for recovery."
        }
        return
    }
    if ($secureBoot -ne "Disabled") {
        throw "Installation blocked: Secure Boot state is '$secureBoot'. This EFI image is unsigned and is not certified as trusted by the target firmware. Secure Boot and its keys will not be changed."
    }
    $orderDescription = if ($MakeDefault) {
        "place North Assembly first in BootOrder while preserving every existing entry's relative order"
    } else {
        "append North Assembly after existing BootOrder entries"
    }
    $processDescription = "Install NA files, create Boot#### and $orderDescription. BitLocker may request a recovery key."
    if (-not $PSCmdlet.ShouldProcess($directory, $processDescription)) { return }

    Enable-FirmwareWritePrivilege
    $systemEsp = Get-SystemEsp
    $script:SystemEsp = $systemEsp
    $mount = $null
    $bootVariableName = $null
    $bootVariableWriteAttempted = $false
    $bootNumber = $null
    $originalOrder = Get-BootOrder
    if ($originalOrder.Numbers.Count -eq 0) {
        throw "UEFI BootOrder is missing or empty; refusing to install an entry that cannot be safely ordered."
    }
    if ($originalOrder.Numbers | Where-Object { $_ -eq 0xFFFF }) {
        throw "UEFI BootOrder contains an invalid option identifier."
    }
    $supersededBootNumbers = Get-NorthAssemblyBootOptionNumbers `
        -Numbers $originalOrder.Numbers `
        -PartitionGuid ([string]$systemEsp.Partition.Guid)

    try {
        $mount = Get-EspMount -SystemEsp $systemEsp
        $installDirectory = Join-Path $mount.Root $script:RelativeDirectory
        if (Test-Path -LiteralPath $installDirectory) {
            throw "An NA install directory already exists. Verify or uninstall that installation before retrying; existing files will not be overwritten."
        }

        $bootNumber = Get-FreeBootOptionNumber -ReservedNumbers $originalOrder.Numbers
        $bootVariableName = "Boot{0:X4}" -f [int]$bootNumber
        $targetFile = Join-Path $mount.Root $script:RelativeImage
        if (Test-Path -LiteralPath (Join-Path $mount.Root "EFI\Microsoft\Boot\bootmgfw.efi") -PathType Leaf) {
            $windowsLoaderHashBefore = Get-FileSha256 -Path (Join-Path $mount.Root "EFI\Microsoft\Boot\bootmgfw.efi")
        } else {
            throw "Windows Boot Manager file is missing from the system ESP; installation is blocked."
        }

        [void](New-Item -ItemType Directory -Path $installDirectory)
        $temporaryImage = Join-Path $installDirectory "WSFirmwareBootMenuApp.efi.na-tmp"
        Copy-Item -LiteralPath $application -Destination $temporaryImage
        $copiedHash = Get-FileSha256 -Path $temporaryImage
        if ($copiedHash -ne $sourceHash) { throw "Copied EFI image hash mismatch." }
        [IO.File]::Move($temporaryImage, $targetFile)
        if ((Get-FileSha256 -Path $targetFile) -ne $sourceHash) {
            throw "Installed EFI image failed post-copy hash verification."
        }

        $manifest = [ordered]@{
            Schema = 1
            Description = $script:EntryDescription
            ImagePath = $script:RelativeImage
            Sha256 = $sourceHash
            PartitionGuid = [string]$systemEsp.Partition.Guid
            BootOptionNumber = [int]$bootNumber
            OriginalBootOrder = @($originalOrder.Numbers | ForEach-Object { [int]$_ })
            OriginalBootOrderAttributes = [uint32]$originalOrder.Attributes
            SupersededBootOptionNumbers = @($supersededBootNumbers | ForEach-Object { [int]$_ })
            RequestedAsDefault = [bool]$MakeDefault
            InstalledUtc = [DateTime]::UtcNow.ToString("o")
            State = "Prepared"
        }
        $manifestPath = Join-Path $installDirectory $script:ManifestName
        [IO.File]::WriteAllText(
            $manifestPath,
            ($manifest | ConvertTo-Json -Depth 5),
            (New-Object Text.UTF8Encoding($false)))

        $loadOption = ConvertTo-EfiLoadOption -Partition $systemEsp -Path ("\EFI\NorthAssembly\WSFirmwareBootMenuApp.efi")
        $bootVariableWriteAttempted = $true
        Set-FirmwareVariable -Name $bootVariableName -Data $loadOption
        $readBack = Get-FirmwareVariable -Name $bootVariableName
        if ($null -eq $readBack -or
            -not (Test-EfiLoadOption -Data $readBack.Data -ExpectedPath ("\EFI\NorthAssembly\WSFirmwareBootMenuApp.efi") -ExpectedPartitionGuid ([string]$systemEsp.Partition.Guid))) {
            throw "UEFI entry read-back did not match the installed image and ESP."
        }

        $newOrder = Get-InstalledBootOrder -OriginalNumbers $originalOrder.Numbers `
            -BootOptionNumber ([uint16]$bootNumber) `
            -RemoveNumbers $supersededBootNumbers `
            -MakeDefault:$MakeDefault
        Set-FirmwareVariable -Name "BootOrder" -Data (ConvertTo-BootOrderBytes -Numbers $newOrder) -Attributes $originalOrder.Attributes
        $verifiedOrder = Get-BootOrder
        $orderMatches = $verifiedOrder.Numbers.Count -eq $newOrder.Count
        for ($index = 0; $orderMatches -and $index -lt $newOrder.Count; $index++) {
            $orderMatches = $verifiedOrder.Numbers[$index] -eq $newOrder[$index]
        }
        if (-not $orderMatches) {
            throw "BootOrder read-back did not match the appended NA entry."
        }

        $windowsLoaderHashAfter = Get-FileSha256 -Path (Join-Path $mount.Root "EFI\Microsoft\Boot\bootmgfw.efi")
        if ($windowsLoaderHashAfter -ne $windowsLoaderHashBefore) {
            throw "Windows Boot Manager hash changed during installation; refusing to report success."
        }
        $manifest.State = "Installed"
        [IO.File]::WriteAllText(
            $manifestPath,
            ($manifest | ConvertTo-Json -Depth 5),
            (New-Object Text.UTF8Encoding($false)))

        Write-Host "Installed and verified $script:RelativeImage (SHA-256 $sourceHash)."
        if ($MakeDefault) {
            Write-Host "Created $bootVariableName and placed North Assembly first in BootOrder. Windows and all other entries retain their relative order."
        } else {
            Write-Host "Created $bootVariableName after existing BootOrder entries; the prior default remains first."
        }
        Write-Host "BitLocker recovery may be requested on next boot. Keep the recovery key available."
        Write-Host "Windows Boot Manager hash unchanged: $windowsLoaderHashAfter"
    } catch {
        $failure = $_
        $rollbackErrors = New-Object System.Collections.Generic.List[string]
        $safeToRemoveBootOption = $true
        if ($bootVariableWriteAttempted -and $null -ne $bootNumber) {
            try {
                $currentOrder = Get-BootOrder
                if ($bootNumber -in $currentOrder.Numbers) {
                    $expectedOrder = Get-InstalledBootOrder -OriginalNumbers $originalOrder.Numbers `
                        -BootOptionNumber ([uint16]$bootNumber) `
                        -RemoveNumbers $supersededBootNumbers `
                        -MakeDefault:$MakeDefault
                    if (Test-BootOrderEquals -Left $currentOrder.Numbers -Right $expectedOrder) {
                        Set-FirmwareVariable -Name "BootOrder" `
                            -Data (ConvertTo-BootOrderBytes -Numbers $originalOrder.Numbers) `
                            -Attributes $originalOrder.Attributes
                        $restoredOrder = Get-BootOrder
                        if (-not (Test-BootOrderEquals -Left $restoredOrder.Numbers -Right $originalOrder.Numbers)) {
                            throw "BootOrder read-back did not match the original order."
                        }
                    } else {
                        $safeToRemoveBootOption = $false
                        $rollbackErrors.Add("BootOrder changed during installation and still references $bootVariableName.")
                    }
                }
            } catch {
                $safeToRemoveBootOption = $false
                $rollbackErrors.Add("BootOrder rollback failed: $($_.Exception.Message)")
            }
        }

        if ($bootVariableWriteAttempted -and $safeToRemoveBootOption) {
            try {
                $currentOption = Get-FirmwareVariable -Name $bootVariableName
                if ($null -ne $currentOption) {
                    if (-not (Test-EfiLoadOption -Data $currentOption.Data `
                                -ExpectedPath ("\EFI\NorthAssembly\WSFirmwareBootMenuApp.efi") `
                                -ExpectedPartitionGuid ([string]$systemEsp.Partition.Guid))) {
                        throw "UEFI variable $bootVariableName no longer identifies this NA installation."
                    }
                    Set-FirmwareVariable -Name $bootVariableName -Data $null
                    if ($null -ne (Get-FirmwareVariable -Name $bootVariableName)) {
                        throw "UEFI variable $bootVariableName remains after rollback."
                    }
                }
            } catch {
                $safeToRemoveBootOption = $false
                $rollbackErrors.Add("Boot#### rollback failed: $($_.Exception.Message)")
            }
        }

        if ($mount -and $safeToRemoveBootOption) {
            $ownedDirectory = Join-Path $mount.Root $script:RelativeDirectory
            if (Test-Path -LiteralPath $ownedDirectory -PathType Container) {
                foreach ($ownedFile in @(
                        (Join-Path $ownedDirectory "WSFirmwareBootMenuApp.efi.na-tmp"),
                        (Join-Path $ownedDirectory "WSFirmwareBootMenuApp.efi"),
                        (Join-Path $ownedDirectory $script:ManifestName))) {
                    if (Test-Path -LiteralPath $ownedFile -PathType Leaf) {
                        Remove-Item -LiteralPath $ownedFile -Force
                    }
                }
                if ((Get-ChildItem -LiteralPath $ownedDirectory -Force | Measure-Object).Count -eq 0) {
                    Remove-Item -LiteralPath $ownedDirectory -Force
                } else {
                    Write-Warning "Unexpected files remain in the NA directory after failed installation; preserving them for inspection."
                }
            }
        } elseif (-not $safeToRemoveBootOption) {
            $rollbackErrors.Add("The NA EFI files and $bootVariableName were preserved to avoid leaving BootOrder pointing to a missing application.")
            Write-Warning ($rollbackErrors -join " ")
        }
        if ($rollbackErrors.Count -gt 0) {
            throw "Install failed: $($failure.Exception.Message) Rollback needs inspection: $($rollbackErrors -join '; ')"
        }
        throw $failure
    } finally {
        if ($mount) { Remove-EspMount -Mount $mount }
    }
}

function Invoke-Uninstall {
    if (-not (Test-Administrator)) {
        throw "Uninstall requires an elevated Administrator PowerShell session."
    }
    $systemEsp = Get-SystemEsp
    $script:SystemEsp = $systemEsp
    $mount = $null
    try {
        $mount = Get-EspMount -SystemEsp $systemEsp
        $directory = Join-Path $mount.Root $script:RelativeDirectory
        $manifest = Read-InstallManifest -ManifestPath (Join-Path $directory $script:ManifestName)
        $imagePath = Join-Path $mount.Root $script:RelativeImage
        $windowsLoaderPath = Join-Path $mount.Root "EFI\Microsoft\Boot\bootmgfw.efi"
        if (-not (Test-Path -LiteralPath $windowsLoaderPath -PathType Leaf)) {
            throw "Windows Boot Manager is missing; refusing to change the boot configuration."
        }
        $windowsLoaderHashBefore = Get-FileSha256 -Path $windowsLoaderPath
        if (Test-Path -LiteralPath $imagePath -PathType Leaf) {
            $actualHash = Get-FileSha256 -Path $imagePath
            if ($actualHash -ne $manifest.Sha256) {
                throw "Installed image hash differs from the manifest; refusing to delete modified or replaced files."
            }
        }

        $bootNumber = [uint16]$manifest.BootOptionNumber
        $bootVariableName = "Boot{0:X4}" -f [int]$bootNumber
        Enable-FirmwareWritePrivilege
        $bootVariable = Get-FirmwareVariable -Name $bootVariableName
        if ($null -ne $bootVariable -and
            -not (Test-EfiLoadOption -Data $bootVariable.Data -ExpectedPath ("\EFI\NorthAssembly\WSFirmwareBootMenuApp.efi") -ExpectedPartitionGuid ([string]$systemEsp.Partition.Guid))) {
            throw "UEFI variable $bootVariableName no longer identifies this NA installation; refusing to delete it."
        }

        if (-not $PSCmdlet.ShouldProcess(
                "$script:RelativeDirectory and $bootVariableName",
                "Remove only the verified NA EFI files and entry; preserve Windows and unrelated BootOrder entries")) {
            return
        }

        $order = Get-BootOrder
        $remainingOrder = @($order.Numbers | Where-Object { $_ -ne $bootNumber })
        if ($remainingOrder.Count -ne $order.Numbers.Count) {
            Set-FirmwareVariable -Name "BootOrder" -Data (ConvertTo-BootOrderBytes -Numbers $remainingOrder) -Attributes $order.Attributes
        }
        if ($null -ne $bootVariable) {
            Set-FirmwareVariable -Name $bootVariableName -Data $null
            if ($null -ne (Get-FirmwareVariable -Name $bootVariableName)) {
                throw "UEFI entry $bootVariableName remains after deletion."
            }
        }

        if (Test-Path -LiteralPath $imagePath -PathType Leaf) {
            Remove-Item -LiteralPath $imagePath -Force
        }
        Remove-Item -LiteralPath (Join-Path $directory $script:ManifestName) -Force
        if ((Get-ChildItem -LiteralPath $directory -Force | Measure-Object).Count -ne 0) {
            throw "Unexpected files remain in the NA-owned directory; preserving them for manual inspection."
        }
        Remove-Item -LiteralPath $directory -Force

        $orderAfter = Get-BootOrder
        if ($bootNumber -in $orderAfter.Numbers) {
            throw "NA option remains referenced by BootOrder after uninstall."
        }
        if ($null -ne (Get-FirmwareVariable -Name $bootVariableName)) {
            throw "NA Boot#### remains after uninstall."
        }
        if (-not (Test-Path -LiteralPath $windowsLoaderPath -PathType Leaf) -or
            (Get-FileSha256 -Path $windowsLoaderPath) -ne $windowsLoaderHashBefore) {
            throw "Windows Boot Manager changed during uninstall; inspect recovery state before rebooting."
        }
        Write-Host "Removed NA EFI files and $bootVariableName. Unrelated entries were preserved."
        Write-Host "The pre-install BootOrder is recorded in the deleted NA manifest; the current order was filtered, not wholesale restored, to preserve later changes."
        Write-Host "Windows Boot Manager files were not modified."
    } finally {
        if ($mount) { Remove-EspMount -Mount $mount }
    }
}

function Invoke-SelfTest {
    $script:SelfTestPassed = 0
    $script:SelfTestFailed = 0
    function Assert-Test {
        param([string]$Name, [bool]$Condition)
        if ($Condition) {
            Write-Host "PASS: $Name"
            $script:SelfTestPassed++
        } else {
            Write-Host "FAIL: $Name"
            $script:SelfTestFailed++
        }
    }

    $partitionGuid = [guid]"CAFECAFE-1234-5678-9ABC-DEF012345678"
    $partition = [pscustomobject]@{
        Partition = [pscustomobject]@{
            Offset = [uint64]1048576
            Size = [uint64](100MB)
            Guid = $partitionGuid
            PartitionNumber = 2
        }
        Disk = [pscustomobject]@{ LogicalSectorSize = 512 }
    }
    $path = "\EFI\NorthAssembly\WSFirmwareBootMenuApp.efi"
    $option = ConvertTo-EfiLoadOption -Partition $partition -Path $path
    Assert-Test "Boot#### load option encodes the exact GPT ESP and EFI path" (
        Test-EfiLoadOption -Data $option -ExpectedPath $path -ExpectedPartitionGuid ([string]$partitionGuid))
    Assert-Test "Boot#### path verification rejects a different EFI path" (
        -not (Test-EfiLoadOption -Data $option -ExpectedPath "\EFI\Microsoft\Boot\bootmgfw.efi" -ExpectedPartitionGuid ([string]$partitionGuid)))
    Assert-Test "Boot#### path verification rejects a different ESP GUID" (
        -not (Test-EfiLoadOption -Data $option -ExpectedPath $path -ExpectedPartitionGuid "12345678-1234-1234-1234-123456789ABC"))
    $orderBytes = ConvertTo-BootOrderBytes -Numbers ([uint16[]]@(1, 0xABCD))
    Assert-Test "BootOrder serialization preserves little-endian option numbers" (
        ($orderBytes.Length -eq 4) -and ($orderBytes[0] -eq 1) -and ($orderBytes[1] -eq 0) -and
        ($orderBytes[2] -eq 0xCD) -and ($orderBytes[3] -eq 0xAB))
    $originalOrder = [uint16[]]@(1, 7, 0xABCD)
    $defaultOrder = Get-InstalledBootOrder -OriginalNumbers $originalOrder -BootOptionNumber 3 -MakeDefault
    $appendedOrder = Get-InstalledBootOrder -OriginalNumbers $originalOrder -BootOptionNumber 3
    $cleanedDefaultOrder = Get-InstalledBootOrder `
        -OriginalNumbers $originalOrder `
        -BootOptionNumber 3 `
        -RemoveNumbers ([uint16[]]@(7)) `
        -MakeDefault
    Assert-Test "MakeDefault places NA first without reordering existing entries" (
        ($defaultOrder.Count -eq 4) -and ($defaultOrder[0] -eq 3) -and
        ($defaultOrder[1] -eq 1) -and ($defaultOrder[2] -eq 7) -and ($defaultOrder[3] -eq 0xABCD))
    Assert-Test "Default install mode appends NA without changing the existing default" (
        ($appendedOrder.Count -eq 4) -and ($appendedOrder[0] -eq 1) -and
        ($appendedOrder[1] -eq 7) -and ($appendedOrder[2] -eq 0xABCD) -and
        ($appendedOrder[3] -eq 3))
    Assert-Test "MakeDefault removes duplicate NA references and preserves other entry order" (
        ($cleanedDefaultOrder.Count -eq 3) -and ($cleanedDefaultOrder[0] -eq 3) -and
        ($cleanedDefaultOrder[1] -eq 1) -and ($cleanedDefaultOrder[2] -eq 0xABCD))
    Assert-Test "BootOrder comparison detects unchanged sequences" (
        (Test-BootOrderEquals -Left $originalOrder -Right ([uint16[]]@(1, 7, 0xABCD))))
    Assert-Test "BootOrder comparison detects concurrent ordering changes" (
        -not (Test-BootOrderEquals -Left $originalOrder -Right ([uint16[]]@(3, 1, 7, 0xABCD))))
    Assert-Test "EFI load option flags are active and path length is bounded" (
        ([BitConverter]::ToUInt32($option, 0) -eq 1) -and
        ([BitConverter]::ToUInt16($option, 4) -gt 0) -and
        ((6 + [BitConverter]::ToUInt16($option, 4)) -lt $option.Length))
    $wrongDescriptionOption = [byte[]]$option.Clone()
    $wrongDescriptionOption[6] = [byte][char]'X'
    Assert-Test "Load-option validation rejects a different boot-entry description" (
        -not (Test-EfiLoadOption -Data $wrongDescriptionOption -ExpectedPath $path -ExpectedPartitionGuid ([string]$partitionGuid)))
    $manifestFixture = [pscustomobject]@{
        Schema = 1
        Sha256 = "OLDHASH"
        State = "Installed"
    }
    $existingTimestampFixture = [pscustomobject]@{
        Schema = 1
        Sha256 = "OLDHASH"
        State = "Installed"
        UpdatedUtc = "OLDTIMESTAMP"
    }
    $updatedUtcFixture = [DateTime]::UtcNow.ToString("o")
    $manifestFixture.Sha256 = "NEWHASH"
    $manifestFixture | Add-Member -NotePropertyName UpdatedUtc -NotePropertyValue $updatedUtcFixture
    $existingTimestampFixture.Sha256 = "NEWHASH"
    $existingTimestampFixture | Add-Member -NotePropertyName UpdatedUtc -NotePropertyValue $updatedUtcFixture -Force
    $manifestRoundTrip = $manifestFixture | ConvertTo-Json | ConvertFrom-Json
    $existingTimestampRoundTrip = $existingTimestampFixture | ConvertTo-Json | ConvertFrom-Json
    Assert-Test "Update metadata can be added when the existing manifest has no update timestamp" (
        ($manifestRoundTrip.Sha256 -eq "NEWHASH") -and
        ($manifestRoundTrip.UpdatedUtc -eq $updatedUtcFixture))
    Assert-Test "Update metadata replaces an existing update timestamp" (
        ($existingTimestampRoundTrip.Sha256 -eq "NEWHASH") -and
        ($existingTimestampRoundTrip.UpdatedUtc -eq $updatedUtcFixture))
    if ($script:SelfTestFailed -gt 0) {
        throw "Installer self-tests: $($script:SelfTestPassed) passed, $($script:SelfTestFailed) failed."
    }
    Write-Host "Installer self-tests: $($script:SelfTestPassed) passed, $($script:SelfTestFailed) failed."
}

$script:SystemEsp = $null
switch ($Action) {
    "Install" { Invoke-Install }
    "MakeDefault" { Invoke-MakeDefault }
    "Update" { Invoke-Update }
    "ReadLog" { Invoke-ReadDiagnosticLog }
    "Plan" { Invoke-Install }
    "Verify" {
        if (-not (Test-Administrator)) { throw "Verify requires an elevated Administrator PowerShell session to mount the ESP temporarily." }
        $script:SystemEsp = Get-SystemEsp
        $mount = Get-EspMount -SystemEsp $script:SystemEsp
        try { Invoke-Verify -Mount $mount } finally { Remove-EspMount -Mount $mount }
    }
    "Uninstall" { Invoke-Uninstall }
    "SelfTest" { Invoke-SelfTest }
}
