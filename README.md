# WS.firmware

Custom UEFI firmware and POST environment by Weird Stuff.

> Experimental firmware project. Development starts in QEMU/OVMF; real hardware flashing is intentionally out of scope until the firmware is validated in a virtual platform.

## Project goals

- Custom pre-OS POST experience
- Real hardware enumeration through UEFI interfaces
- Hardware diagnostics and POST status reporting
- Custom firmware setup environment
- Boot manager for installed operating systems
- QEMU/OVMF-first development workflow

## Planned architecture

```text
WS.firmware/
├── Firmware/
│   ├── Core/
│   ├── POST/
│   ├── Hardware/
│   ├── Graphics/
│   ├── Setup/
│   └── Boot/
├── Platform/
│   └── QEMU/
├── Tools/
├── Scripts/
├── Tests/
└── Docs/
```

## Development status

**Stage 0 — Repository bootstrap**

The first implementation target is a minimal EDK II/OVMF firmware that boots in QEMU and displays a functional custom POST screen.

## Safety

Do not flash experimental builds to physical hardware. The initial development and validation target is QEMU/OVMF.

## License

TBD.
