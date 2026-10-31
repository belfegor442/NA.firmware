# WS.firmware

Custom UEFI firmware and POST environment by Weird Stuff.

> Experimental firmware project. Development starts in QEMU/OVMF; real hardware flashing is intentionally out of scope until the firmware is validated in a virtual platform.

## Project Goals

- Custom pre-OS POST experience
- Real hardware enumeration through UEFI interfaces
- Hardware diagnostics and POST status reporting
- Custom firmware setup environment
- Boot manager for installed operating systems
- QEMU/OVMF-first development workflow

## Current Status

**Stage 1 — EDK II + QEMU Bootstrap**

The firmware builds as an EDK II DXE driver targeting QEMU x86_64. It executes a POST initialization sequence and reports results via serial/console output.

### What Works

- EDK II integration as external workspace
- Platform configuration for QEMU x86_64 (VS2022 on Windows, GCC on Linux)
- Firmware Core DXE driver with POST Manager
- 13-stage POST tracking (ENTRY → FIRMWARE → CPU → MEMORY → PLATFORM → PCI → STORAGE → DISPLAY → INPUT → USB → NETWORK → BOOT → COMPLETE)
- GOP-adaptive POST dashboard with a live POST checklist, a physical-address-scaled UEFI memory map, and protocol inventory
- Read-only NVMe composite temperature telemetry through the standard UEFI NVMe pass-through protocol; CPU/GPU sensors not exposed by standard UEFI are explicitly shown as unavailable
- Persisted setup controls for the default POST mode and POST handoff delay in
  firmware-volume/QEMU mode; filesystem-launched POST runs do not persist them
- Build/run/clean scripts for Windows and Linux
- Build and boot validation tests
- Standalone x64 UEFI automatic-start and POST application builds for removable-media and internal-ESP testing

The standalone boot application always presents the animated Initial Screen,
runs the diagnostic POST profile with live stage/progress updates, and then
attempts the existing Windows Boot Manager entry using EDK II's UEFI boot
manager library. It does not show the normal NA selection menu. If POST fails
or the Windows handoff returns, a keyboard recovery prompt allows retrying
Windows or returning to firmware. The handoff searches `BootOrder` for the
Microsoft loader path and reports an error if the option is absent or returns.
The application preserves the firmware-selected GOP resolution and adapts its
text and icons to common display sizes. Windows chainloading and physical
display behavior have not yet been validated on MSI hardware.
After POST, the summary shows system readiness and a live countdown to the
boot-manager handoff, with an animated UEFI signal sweep while it waits; the
compact page also visualizes the countdown with a progress bar.
Press Esc to continue immediately, or set the handoff delay to zero to wait
for Esc.

In extended and diagnostic POST modes, the memory stage tests 64 MiB of allocated
boot-services RAM with eight data patterns and releases the memory afterward.
This is a bounded scratch test, not certification of all installed RAM; POST
does not write storage sectors. The UI preserves the GOP resolution selected
by platform firmware and adapts its text and icons to common display sizes.

The standalone application runs only after the platform firmware has initialized
hardware and entered its boot manager. It does not replace the MSI POST splash,
memory training, or early hardware initialization. See
[Docs/MSIIntegration.md](Docs/MSIIntegration.md) for the verified scope,
limitations, USB test procedure, and recovery guidance.

An internal ESP installer/updater/uninstaller is implemented in
`Scripts/install-uefi-internal.ps1`, including verification, rollback, and
`-WhatIf` preview. The `Update` action replaces only the manifest-owned NA EFI
image after validating its hash, GPT partition identity, boot entry and
`BootOrder` membership; it does not modify NVRAM or Windows files. It is
**not currently ready for first-time physical installation**:
the EFI image is unsigned and this installer currently refuses to write the
internal ESP unless Secure Boot reports disabled. Windows handoff has not been
runtime tested on MSI hardware. The installer requires elevated PowerShell.
By default it appends the NA option after existing entries; `-MakeDefault`
requests placing NA first, and PowerShell's explicit confirmation is required
before either installation changes NVRAM. See
[Docs/MSIIntegration.md](Docs/MSIIntegration.md) for the physical-test
procedure and recovery limits.

## Project Structure

```
WS.firmware/
├── Firmware/
│   ├── WSFirmwarePkg.dec          # EDK II package declaration
│   ├── Core/                      # Firmware core DXE driver
│   └── POST/                      # POST engine and diagnostics
│       └── Stages/                # One executor module per POST stage
├── Platform/
│   └── QEMU/                      # Platform DSC and FDF
├── Conf/
├── tools/
├── Scripts/                       # Build and run scripts
├── Tests/                         # Validation tests
└── Docs/                          # Documentation
```

## POST Architecture

The POST implementation is table-driven and modular. The manager owns execution order, context, statistics, and boot-policy input; each hardware check is isolated in its own stage module.

```text
Firmware/Core/WSFirmwareCore.c
        │
        ▼
WsPostManager.c
        │
        ├── PostStageEntry.c
        ├── PostStageFirmware.c
        ├── PostStageCpu.c
        ├── PostStageMemory.c
        ├── PostStagePlatform.c
        ├── PostStagePci.c
        ├── PostStageStorage.c
        ├── PostStageDisplay.c
        ├── PostStageInput.c
        ├── PostStageUsb.c
        ├── PostStageNetwork.c
        ├── PostStageBoot.c
        └── PostStageComplete.c

Shared services:
  PostEvents.c       bounded event bus
  PostLogger.c       leveled logging + optional memory buffer
  PostHistory.c      persistent POST history
  PostBootPolicy.c   diagnostic result → boot decision
```

The stage registry in `WsPostManager.c` is the single source of truth for stage order, POST codes, required/optional status, category, and executor function. Stage implementations must report real observations; unavailable hardware is not represented as a fabricated PASS.

On displays with at least 140 text columns and 50 rows, POST uses the expanded dashboard. Its memory panel updates as each UEFI descriptor is scanned, mapping them across 48 physical-address cells and eight separate lanes: conventional, boot services, loader, runtime, ACPI, MMIO, persistent memory, and other. Maps up to 4 GiB use a linear scale; larger maps reserve 32 cells for the first 4 GiB and 16 for higher addresses, preventing large reserved/MMIO ranges from hiding lower RAM. The active scale and occupied cells are reported explicitly. F3 inspects the first 66 descriptors without truncating their UEFI memory types. The device panel includes live PCI location/vendor/device/class records and device counts from installed UEFI protocols. The main dashboard shows recent POST events; the full interactive log retains up to 512 events, displays complete event details, and reports any events dropped after the buffer fills. Timestamps are monotonic elapsed firmware time relative to the start of POST. Events, stage/result metadata, and details are also emitted to debug and serial output. After POST, F2 opens sensor-source availability, F3 opens address/page/attribute details for real memory descriptors (up/down selects a descriptor), and F4 opens the event log (up/down scrolls; F4 cycles all, warning/error, and error-only filters). F5 reports the Secure Boot and Setup Mode variables plus TCG2 protocol availability without changing them. Escape returns control to BDS. When a UEFI NVMe pass-through controller is available, POST reads the standard NVMe SMART composite temperature (read-only); CPU/GPU temperature and utilization remain `N/A` unless a platform-specific sensor protocol is provided. Generic UEFI exposes no standard CPU/GPU telemetry or storage throughput. Smaller GOP modes retain the compact POST page.
## Requirements

- Windows or Linux
- EDK II with BaseTools (cloned and prepared automatically by the setup script)
- Windows: Visual Studio 2022 (or Build Tools 2022), Python 3, Git, QEMU
- Linux: GCC, make, NASM, Python 3, QEMU, Git, and iASL (`sudo apt-get install build-essential nasm qemu-system-x86 python3 git acpica-tools`)
- ~2 GB disk for EDK II

## Quick Start

```bash
# 1. Setup environment (clones EDK II, builds BaseTools)
# Windows:
.\Scripts\setup.ps1
# Linux:
./Scripts/setup.sh

# 2. Build firmware
# Windows:
.\Scripts\build.ps1
# Linux:
./Scripts/build.sh

# 3. Run in QEMU
# Windows:
.\Scripts\run.ps1
# Linux:
./Scripts/run.sh

# Useful run options (Windows run.ps1 and Linux run.sh share the flags):
./Scripts/run.sh --headless                 # no window, returns after POST handoff
./Scripts/run.sh --disk tools/test-disk.img # attach a disk image
./Scripts/run.sh --help
```

## Development

### Build Targets

```powershell
.\Scripts\build.ps1 RELEASE    # Default
.\Scripts\build.ps1 DEBUG
.\Scripts\build.ps1 NOOPT
```

### Clean Build Artifacts

```powershell
.\Scripts\clean.ps1
```

### Run Tests

```powershell
# Windows
.\Tests\test_build.ps1
.\Tests\test_boot.ps1
```

```bash
# Linux
./Tests/test_build.sh
./Tests/test_boot.sh
```

`test_build` validates the platform sources, toolchain and firmware build
(outputs are written to `Build/test-build.log`). `test_boot` launches the
firmware headless in QEMU and asserts that POST ran all stages, reported a
summary, handled dashboard navigation through QMP, and handed off to the boot
manager. It also launches the standalone application from a virtual FAT device
and checks the Initial Screen, live POST, extended RAM test, automatic Windows
handoff, and recovery when no Windows entry exists (`Build/QemuState/*.log`).

## Continuous Integration

- `.github/workflows/validate.yml` — shell/Python syntax and repository consistency checks.
- `.github/workflows/build.yml` — Linux build (`Scripts/setup.sh`, `Tests/test_build.sh`), the build and boot tests, a separate optimized RELEASE EFI application for physical testing, and uploads the firmware images plus QEMU logs as artifacts.

## Documentation

- [Sprint 01 — EDK II + QEMU Bootstrap](Docs/Sprint01.md)
- [MSI PRO B650-S WIFI integration limits and USB test](Docs/MSIIntegration.md)

## Safety

Do not flash experimental builds to physical hardware. The initial development and validation target is QEMU/OVMF.

## License

BSD-2-Clause-Patent. See [LICENSE](LICENSE).
