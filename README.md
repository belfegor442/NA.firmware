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
- Platform configuration for QEMU x86_64 (GCC5 toolchain)
- Firmware Core DXE driver with POST Manager
- 13-stage POST tracking (ENTRY → FIRMWARE → CPU → MEMORY → PLATFORM → PCI → STORAGE → DISPLAY → INPUT → USB → NETWORK → BOOT → COMPLETE)
- Build/run/clean scripts for Windows and Linux
- Build and boot validation tests

## Project Structure

```
WS.firmware/
├── Firmware/
│   ├── WSFirmwarePkg.dec          # EDK II package declaration
│   ├── Core/                      # Firmware core DXE driver
│   └── POST/                      # POST initialization
├── Platform/
│   └── QEMU/                      # Platform DSC and FDF
├── Conf/
├── tools/
├── Scripts/                       # Build and run scripts
├── Tests/                         # Validation tests
└── Docs/                          # Documentation
```

## Requirements

- Windows or Linux
- EDK II with BaseTools
- Windows: MSYS2/UCRT64 with GCC, NASM, Python, and QEMU
- Linux: GCC, NASM, Python 3, QEMU, and Git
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
```

## Development

### Build Targets

```powershell
.\Scripts\build.ps1 DEBUG     # Default
.\Scripts\build.ps1 RELEASE
.\Scripts\build.ps1 NOOPT
```

### Clean Build Artifacts

```powershell
.\Scripts\clean.ps1
```

### Run Tests

```powershell
.\Tests\test_build.ps1
.\Tests\test_boot.ps1
```

## Documentation

- [Sprint 01 — EDK II + QEMU Bootstrap](Docs/Sprint01.md)

## Safety

Do not flash experimental builds to physical hardware. The initial development and validation target is QEMU/OVMF.

## License

TBD.
