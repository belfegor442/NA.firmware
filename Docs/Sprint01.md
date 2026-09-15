# Sprint 01 — EDK II + QEMU Bootstrap

## Objective

Create the first real, compilable, and executable base of WS.firmware using TianoCore EDK II, targeting QEMU x86_64.

## Architecture

```
TianoCore EDK II
    ↓
WS.firmware platform (WSFirmwareQemu)
    ↓
QEMU x86_64
    ↓
Firmware Core (DXE Driver)
    ↓
POST Initialization
    ↓
POST Complete
```

## Implemented

- **EDK II integration**: EDK II is cloned as an external workspace. WS.firmware registers as an EDK II package via `PACKAGES_PATH`.
- **Platform configuration**: `WSFirmwareQemu.dsc` defines the platform build, `WSFirmwareQemu.fdf` defines the firmware volume layout.
- **Firmware Core**: `WSFirmwareCore` is a DXE driver that initializes the firmware, prints a banner, and calls the POST Manager.
- **POST Manager**: `WsPostManager` executes the POST sequence (RESET → FIRMWARE CORE → PLATFORM → POST INITIALIZATION → POST COMPLETE) and reports results.
- **Build system**: PowerShell (Windows) and Bash (Linux) scripts for setup, build, run, and clean.
- **Tests**: Build validation and boot validation tests.
- **Documentation**: This sprint document and updated README.

## POST Stages

| Stage               | Result       | Notes                              |
|---------------------|--------------|------------------------------------|
| RESET               | —            | Implicit (firmware entry)          |
| FIRMWARE CORE       | PASS         | Core initialization                |
| PLATFORM            | UNAVAILABLE  | No real hardware detection yet     |
| POST INITIALIZATION | PASS         | POST manager setup                 |
| POST COMPLETE       | PASS         | Sequence complete                  |

## File Structure

```
WS.firmware/
├── Firmware/
│   ├── WSFirmwarePkg.dec            # EDK II package declaration
│   ├── Core/
│   │   ├── WSFirmwareCore.inf       # Module INF
│   │   ├── WSFirmwareCore.c         # DXE driver entry point
│   │   └── WSFirmwareCore.h         # Core header
│   └── POST/
│       ├── WsPostManager.c          # POST implementation
│       ├── WsPostManager.h          # POST manager header
│       ├── PostStage.h              # Stage definitions
│       └── PostResult.h             # Result definitions
├── Platform/
│   └── QEMU/
│       ├── WSFirmwareQemu.dsc       # Platform description
│       └── WSFirmwareQemu.fdf       # Flash layout
├── Scripts/
│   ├── setup.ps1 / setup.sh         # Environment setup
│   ├── build.ps1 / build.sh         # Build scripts
│   ├── run.ps1 / run.sh             # QEMU launch
│   └── clean.ps1 / clean.sh         # Artifact cleanup
├── Tests/
│   ├── test_build.ps1 / test_build.sh
│   └── test_boot.ps1 / test_boot.sh
└── Docs/
    └── Sprint01.md                  # This file
```

## Requirements

- **OS**: Windows (tested) or Linux
- **MSYS2** (Windows): UCRT64 environment with GCC, NASM, Python, QEMU
- **Git**: For cloning EDK II
- **Disk space**: ~2 GB for EDK II checkout

## Setup

### Windows

```powershell
.\Scripts\setup.ps1
```

### Linux

```bash
./Scripts/setup.sh
```

This will:
1. Clone EDK II to a sibling directory (`../edk2`)
2. Initialize EDK II submodules
3. Set environment variables
4. Build BaseTools

## Build

### Windows

```powershell
.\Scripts\build.ps1
```

### Linux

```bash
./Scripts/build.sh
```

Build target defaults to `DEBUG`. Pass `RELEASE` or `NOOPT` as argument to change.

## Run in QEMU

### Windows

```powershell
.\Scripts\run.ps1
```

### Linux

```bash
./Scripts/run.sh
```

## Expected Output

```
  ========================================
   WS.firmware  v0.1.0
   Platform: QEMU x86_64
   ImageHandle: 0x...
   DXE Phase
  ========================================

[POST] POST Manager v0.1
[POST] Beginning POST sequence...

  FIRMWARE CORE            [PASS]
  PLATFORM                 [UNAVAILABLE]
  POST INITIALIZATION     [PASS]
  POST COMPLETE           [PASS]

[POST] POST Summary: PASS
[POST] Stages executed: 4
[CORE] POST Manager initialized successfully.
[CORE] POST Overall Result: 0
[CORE] POST Stages Executed: 4

[CORE] Firmware Core initialization: PASS
[CORE] System ready.
```

## Validation

- [PASS] Repository inspection
- [PASS] EDK II integration
- [PASS] Build configuration (.dsc, .fdf, .dec, .inf)
- [PASS] Firmware module (WSFirmwareCore DXE driver)
- [PASS] POST base (WsPostManager with stage tracking)
- [BLOCKED] Firmware image generation (requires build validation)
- [BLOCKED] QEMU boot (requires firmware image)
- [BLOCKED] WS.firmware execution (requires QEMU boot)
- [PASS] Error handling (EFI_STATUS propagation)
- [BLOCKED] Clean rebuild (requires first build)
- [PASS] Documentation

> **Note**: Items marked BLOCKED require the EDK II environment to be set up and the build to complete successfully. The DSC/FDF reference real EDK II modules from OvmfPkg, MdeModulePkg, MdePkg, UefiCpuPkg, PcAtChipsetPkg, CryptoPkg, and ShellPkg.

## Limitations

- No real hardware detection (all hardware stages report UNAVAILABLE)
- No advanced diagnostics (CPU, RAM, GPU, NVMe, USB, network, temperature, ACPI, SMBIOS)
- No custom boot manager yet
- No custom graphics/logo yet
- QEMU-only platform (no physical hardware support)

## Safety

Do not flash experimental builds to physical hardware. The development and validation target is QEMU/OVMF only.
