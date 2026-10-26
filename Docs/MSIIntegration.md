# NA.firmware on MSI PRO B650-S WIFI: verified scope

## Result

The original success criterion is **not met**: this project does not replace
the MSI POST screen or run during the board's early hardware initialization.
The technically supported approximation is a standalone UEFI boot-menu
application that can be started from a FAT/FAT32 USB device after the MSI
firmware has reached its boot-manager stage. It can run the existing real
checks against interfaces exposed by that firmware. QEMU tests cover the menu,
diagnostics, missing-Windows-entry recovery, and return to BDS. Successful
Windows handoff and firmware-setup entry remain untested.

No MSI firmware image is built, patched, flashed, or changed by this work. The
QEMU DXE scheduler is not included in an MSI image or used by the USB install
procedure. Click BIOS 5 and the Delete key path are not modified. This has not
been tested on a physical MSI PRO B650-S WIFI, Ryzen 5 7600X, DDR5, or RTX 5060
Ti; only QEMU/OVMF behavior can be reported as tested.

## What happens during boot

UEFI PI defines SEC, PEI, DXE, and BDS as firmware execution phases. On a
typical UEFI boot, board-specific initialization and device discovery happen
before BDS launches an EFI application or the operating-system loader. The
UEFI specification describes boot options, `BootOrder`, `BootNext`, EFI image
loading, and removable-media boot behavior; it does not provide a standard
interface for an external application to take ownership of a vendor's earlier
POST display.

For this board specifically:

| Question | Evidence-based conclusion |
|---|---|
| Which phase shows MSI's POST/logo screen? | **Unknown.** Publicly accessible material reviewed for this change does not identify the internal MSI component or exact phase. |
| Can a UEFI app replace that display without changing MSI firmware? | **Not demonstrated, and no standard mechanism was found.** A BDS-launched app runs after the firmware has already initialized enough hardware and connected a console to run it. |
| Can NA run before Windows? | Yes, as an EFI application selected by the firmware before Windows Boot Manager, subject to Secure Boot trust and the board's BDS behavior. This is not the early POST. |
| Is replacing the Windows loading logo equivalent? | No. That changes a later Windows presentation, not the vendor firmware POST. |
| Can NA run early diagnostics before MSI's firmware? | No. An external EFI application cannot run in SEC/PEI or before the firmware dispatches DXE/BDS. |
| Can the MSI splash be hidden or replaced by a UEFI-standard variable? | No standard replacement mechanism is established here. Any MSI-specific setting or hook is vendor-dependent and must not be assumed. |

The official MSI support page is listed below, but it returned HTTP 403 in the
research environment and its manual contents could not be verified here.
MSI's internal splash implementation and a supported OEM extension point remain
unknown. Demonstrating actual replacement would require manufacturer
documentation or a supported integration into the MSI firmware; neither is
part of this repository change.

## Project architecture and NVRAM audit

`WSFirmwarePostApp` is a `UEFI_APPLICATION`. It runs at BDS/application time
after console setup and returns `EFI_SUCCESS` when the operator exits or the
handoff timer expires. That return gives the firmware's boot manager a chance
to continue its boot flow. The EDK II BDS source in this repository consumes
and deletes `BootNext` before dispatching the one-shot option, then continues
with the normal boot-option handling if control returns. MSI uses its own
firmware implementation; equivalent return/fallback behavior on this board
remains to be verified.

`WSFirmwareBootMenuApp` is a separate UEFI application. Its Windows action
searches active entries exposed by EDK II's `EfiBootManagerGetLoadOptions` for
the device-path suffix `\EFI\Microsoft\Boot\bootmgfw.efi`, then calls
`EfiBootManagerBoot` on that existing entry. Firmware performs the normal EFI
image loading and Secure Boot verification; NA does not replace or copy
`bootmgfw.efi`. If no matching entry exists, or the load option returns, the
app reports the failure and remains in its menu. A successful build does not
prove Windows Boot Manager accepts this nested launch on a given firmware.
Successful transfer is not currently validated in QEMU or on MSI hardware; the
QEMU test only confirms that a missing Windows option is reported safely.

The firmware-setup item checks `OsIndicationsSupported` for
`EFI_OS_INDICATIONS_BOOT_TO_FW_UI`, preserves the other `OsIndications` bits,
sets the request bit, and resets the platform. Unsupported requests are
reported. This behavior has not been runtime-tested against MSI Click BIOS 5.

`WSFirmwareCore` is a separate DXE driver and is present only in the QEMU/OVMF
DSC/FDF configuration. It:

1. creates a persistent `Boot####` load option pointing to an application in
   the firmware volume;
2. caches that option number in the NA `PostAppBootOption` variable; and
3. sets `BootNext` only when no `BootNext` already exists.

It calls EDK II `EfiBootManagerLoadOptionToVariable`, which writes the
`Boot####` variable. It does **not** call `EfiBootManagerAddLoadOptionVariable`,
which is the API in the inspected EDK II source that also updates `BootOrder`.
The existing `BootOrder` and an operator-provided `BootNext` are therefore not
rewritten by this NA driver. The NA `Boot####` and `PostAppBootOption` remain
persistent in the QEMU variable store. Each new QEMU boot can schedule another
one-shot run; EDK II BDS consumes `BootNext` before launching it, preventing
that same request from looping within the current boot. The QEMU test uses a
copy of the variable store so these changes do not affect the source OVMF
image.

The external USB boot-menu application does not use this DXE driver and does not create
`Boot####`, `BootNext`, or edit `BootOrder`. When the application is loaded
from a filesystem rather than a firmware volume, or its source cannot be
confirmed as a firmware volume, it disables NA POST history and settings
writes. It can read an existing NA settings variable, but won't create, update,
or delete its private variables in this mode. The normal
firmware-volume QEMU application keeps persistence enabled for emulator tests.

The POST boot stage reads `BootOrder` and its referenced `Boot####` values for
reporting; it does not write them. Its memory check writes and verifies 1 MiB
of firmware-allocated test memory and releases it; it is not a full DDR5 test
and does not reproduce the board's memory training.

## What the 13 POST stages can observe

The stages report data exposed through the running UEFI environment, including
UEFI tables and memory descriptors, CPUID/SMBIOS facts, PCI I/O devices,
Block I/O devices, GOP, input, USB, network, and boot-option observations.
Unavailable protocols are reported as unavailable instead of being fabricated.
These observations happen after the board firmware has already performed its
own initialization.

They do not verify the complete physical RAM, AMD AGESA training, CPU
microcode/platform initialization, GPU firmware bring-up, or MSI-specific
fan/temperature sensors. Standard UEFI protocols do not guarantee NVIDIA
temperature, utilization, or clock telemetry. A detected PCI device is not
proof that the corresponding device has been fully diagnosed.

## Windows USB test (no boot-variable changes)

The USB install script only copies the boot-menu `.efi` application. It does not
partition or format media, install a persistent boot entry, change
`BootOrder`/`BootNext`, disable Secure Boot, or touch Windows files. Use a
separate FAT/FAT32 USB device. The script refuses to overwrite an existing
`\EFI\BOOT\BOOTX64.EFI`.

From PowerShell at the repository root:

```powershell
.\Scripts\build.ps1 RELEASE
.\Scripts\install-uefi-usb.ps1 -UsbRoot E:\ -Target RELEASE
```

Then:

1. Leave the existing Windows boot configuration and firmware boot order
   unchanged.
2. Insert the USB and use the board's one-time boot-device menu to select its
   UEFI entry. The MSI manual describes the board setup/boot-menu keys; confirm
   the current manual for this board and do not save a new permanent order.
   Selecting a one-time override may use `BootNext` or vendor-specific
   temporary state; the install script itself writes neither, and the exact
   MSI implementation is unknown.
3. The USB installer checks Secure Boot before writing files. If Secure Boot
   is enabled, it refuses to install this unsigned build because the board is
   not known to trust it. Do **not** disable Secure Boot as a workaround. Use
   an EFI application signed by a key trusted by the PC before attempting this
   test. If the script cannot determine Secure Boot state, it fails closed
   before writing USB files; rerun PowerShell elevated and verify the state.
4. Select diagnostics to run POST and return to the NA menu. Select
   **Continue to Windows** to attempt a handoff through the existing Windows
   Boot Manager load option. This path is not runtime-tested; if it fails,
   return to the original firmware boot menu and choose Windows Boot Manager.
   Escape returns to firmware BDS, whose fallback behavior on MSI is also
   unverified. NA has not installed a persistent boot option; do not assume
   MSI's transient one-time-override bookkeeping without testing the board.
5. To undo the USB change, remove only the `BOOTX64.EFI` file created on that
   dedicated USB. If the script reports that it already existed, it did not
   overwrite it. The script verifies a temporary copy's SHA-256 before moving it
   to the fallback name; an interrupted copy may leave only
   `BOOTX64.EFI.na-tmp`, which is not the firmware fallback. The script creates
   no motherboard boot option or boot-variable change.

The one-time USB test can change measured boot state. With BitLocker enabled,
keep the recovery key available before testing and follow Microsoft's recovery
guidance if Windows requests it. Firmware, Secure Boot, TPM, or boot-path
changes can affect measured boot; this procedure does not suspend BitLocker or
alter its protectors.

For convenience on every boot, users sometimes move a USB device to the front
of `BootOrder`; that is a persistent configuration change and is deliberately
not performed here. It can change the Windows boot path and trigger BitLocker
recovery. Do not do that without explicit authorization, a recorded original
order, and a tested recovery route.

## Internal ESP installation status

`Scripts/install-uefi-internal.ps1` implements internal ESP installation,
image update, verification, and removal. It detects the system-disk ESP without
requiring a drive letter, verifies the x64 EFI image by SHA-256, records its
owned files and boot-option number, and refuses to overwrite an existing NA
directory. The `Update` action additionally validates the existing manifest,
file hash, GPT partition, `Boot####` target and `BootOrder` membership before
replacing only the NA EFI image. It stages and verifies the new image and
manifest, keeps temporary rollback copies during replacement, and restores the
old files if verification fails. It does not modify firmware variables or
Windows files. It requires elevated PowerShell.

First-time installation is still **blocked for physical use** until the
acceptance gates below are met:

1. The Windows handoff must be tested with a real Windows Boot Manager. The
   app's use of `EfiBootManagerBoot` is grounded in the included EDK II
   implementation, but compilation alone does not validate Windows' behavior
   when started this way.
2. A `Boot####` variable not referenced by `BootOrder` is not guaranteed to be
   offered for selection. By default, the installer asks for confirmation
   before appending its entry after existing `BootOrder` entries, leaving
   Windows first. Passing `-MakeDefault` explicitly requests that NA be placed
   first; the installer asks for confirmation before the NVRAM write and
   preserves every existing entry's relative order. Uninstall filters only the
   recorded NA option and preserves other entries, rather than restoring an
   old order over later user changes.
3. The current EFI image is unsigned and is not shown to be trusted by the
   target firmware. The current installer blocks internal installation unless
   the firmware's `SecureBoot` variable reports `Disabled`; it does not
   support or certify signed EFI images. Do not disable Secure Boot or change
   its keys as a workaround.
4. The internal installer has only offline serialization and read-only
   simulation coverage here. A real ESP install/uninstall and the firmware's
   response to the new entry have not been tested on the MSI board.

The USB installer remains a separate removable-media test path and does not
change the Windows system ESP or NVRAM.

For a controlled internal test, first build and inspect the image, ensure the
BitLocker recovery key is available, and run PowerShell as Administrator:

```powershell
.\Scripts\build.ps1 DEBUG
Get-AuthenticodeSignature .\Build\WSFirmwareQemu\DEBUG_VS2022\X64\Firmware\Core\WSFirmwareBootMenuApp\OUTPUT\WSFirmwareBootMenuApp.efi
.\Scripts\install-uefi-internal.ps1 -Action Plan -MakeDefault
.\Scripts\install-uefi-internal.ps1 -Action Install -MakeDefault
# For an already-installed NA entry, update only its EFI application:
.\Scripts\install-uefi-internal.ps1 -Action Update
```

The plan/install commands must report Secure Boot as `Disabled`; otherwise the
installer refuses. `Install -MakeDefault` requests NA first in `BootOrder` and
requires interactive confirmation. This changes the selected boot path and
may trigger BitLocker recovery. To back out, enter firmware setup or the
one-time boot menu and select Windows Boot Manager, then run
`.\Scripts\install-uefi-internal.ps1 -Action Uninstall` from elevated
PowerShell. The uninstaller removes only the manifest-owned NA files and boot
option. Do not proceed without a known-good Windows Boot Manager recovery path.
`Update` requires the existing installation to be intact and verified, requests
confirmation, and does not change `BootOrder`; it is not an installation action.

## Validation and remaining work

The build and QEMU boot tests validate the OVMF image, its embedded DXE
scheduler, all 13 stage records, dashboard/input handling, one-shot `BootNext`
consumption, and resumption of the EDK II boot manager after the application
returns. They do **not** prove
behavior on MSI hardware, prove MSI splash replacement, test Secure Boot with
the board's keys, demonstrate a successful Windows handoff, or runtime-test
the firmware-setup request. The menu QEMU test verifies boot-menu startup,
diagnostics, recovery when the Windows entry is absent, and return to BDS; it
does not emulate a real Windows Boot Manager. The menu returns to BDS after 10
seconds without input rather than automatically chainloading Windows; the
explicit Windows action remains available. The QEMU test verifies timeout
return to the virtual boot picker but does not establish display behavior on
MSI or diagnose the physical black screen. The menu uses UEFI Simple
Text Output and returns to the firmware boot manager if a console operation
fails; the QEMU test validates the text-console call path, but MSI console
output still requires physical verification. The diagnostic application keeps
its separate GOP dashboard renderer. The boot menu does not clear the
framebuffer before writing text, so a text-console rendering failure does not
deliberately turn the display black.
With the operator's authorization, the standalone app also overwrites a
diagnostic log beside its own EFI image, capped at 4 KiB. For the internal
installation, read it from elevated PowerShell after one boot attempt with
`.\Scripts\install-uefi-internal.ps1 -Action ReadLog`. The action temporarily
mounts the system ESP, reads only `EFI\NorthAssembly\boot-diagnostic.log`, and
removes its temporary mount point; it does not write firmware variables.

The timeout behavior is intentionally separated from Windows chainloading so a
black screen is not followed by an invisible automatic Windows attempt. The
exact behavior after returning from a manually selected entry remains
platform-dependent and must be confirmed on the board.

Internal ESP installation still requires a tested Windows handoff and an EFI
image accepted by the target Secure Boot policy. To meet the original MSI
POST-replacement criterion, an MSI-supported firmware integration or
documented OEM hook is still required to replace the vendor POST presentation
while preserving platform initialization and Click BIOS 5. Without that, NA is
a manually selected pre-Windows EFI app, not a replacement POST.

## Technical references

- [UEFI specifications](https://uefi.org/specifications) — boot manager and EFI
  application model. The official specification download was not accessible
  from the research environment during this change.
- [EDK II `BdsEntry.c`](https://github.com/tianocore/edk2/blob/master/MdeModulePkg/Universal/BdsDxe/BdsEntry.c)
  — reference implementation consuming `BootNext` before dispatch and then
  proceeding to normal boot options.
- [EDK II `BmLoadOption.c`](https://github.com/tianocore/edk2/blob/master/MdeModulePkg/Library/UefiBootManagerLib/BmLoadOption.c)
  — distinction between storing a `Boot####` variable and adding a load option
  to the order variable.
- [MSI PRO B650-S WIFI support and manuals](https://www.msi.com/Motherboard/PRO-B650-S-WIFI/support)
  — official board-specific source; it returned HTTP 403 in the research
  environment, so its manual contents were not verified for this review.
- [Microsoft Secure Boot overview](https://learn.microsoft.com/en-us/windows-hardware/design/device-experiences/oem-secure-boot)
  — EFI application signature verification.
- [Microsoft BitLocker recovery overview](https://learn.microsoft.com/en-us/windows/security/operating-system-security/data-protection/bitlocker/recovery-overview)
  — recovery considerations for changed boot/measured-boot state.
