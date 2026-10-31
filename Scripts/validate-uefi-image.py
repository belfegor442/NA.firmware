#!/usr/bin/env python3
"""Validate that a file is a loadable x86-64 UEFI PE32+ application."""

from __future__ import annotations

import argparse
import struct
import sys
from pathlib import Path


def validate_image(data: bytes) -> str | None:
    """Return an error message when data is not an x86-64 EFI application."""
    if len(data) < 0x40 or data[:2] != b"MZ":
        return "missing DOS MZ header"

    pe_offset = struct.unpack_from("<I", data, 0x3C)[0]
    if pe_offset > len(data) - 24:
        return "PE header offset is out of range"
    if data[pe_offset : pe_offset + 4] != b"PE\0\0":
        return "missing PE signature"

    machine = struct.unpack_from("<H", data, pe_offset + 4)[0]
    optional_size = struct.unpack_from("<H", data, pe_offset + 20)[0]
    optional_offset = pe_offset + 24

    if machine != 0x8664:
        return f"expected x86-64 machine 0x8664, got 0x{machine:04x}"
    if optional_size < 70 or optional_offset + optional_size > len(data):
        return "truncated PE32+ optional header"

    magic = struct.unpack_from("<H", data, optional_offset)[0]
    subsystem = struct.unpack_from("<H", data, optional_offset + 68)[0]
    if magic != 0x20B:
        return f"expected PE32+ optional header 0x20b, got 0x{magic:04x}"
    if subsystem != 10:
        return f"expected EFI_APPLICATION subsystem 10, got {subsystem}"

    return None


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("image", type=Path, help="UEFI application image to validate")
    args = parser.parse_args()

    try:
        data = args.image.read_bytes()
    except OSError as exc:
        print(f"ERROR: cannot read UEFI application: {exc}", file=sys.stderr)
        return 1

    error = validate_image(data)
    if error is not None:
        print(f"ERROR: invalid UEFI application: {error}", file=sys.stderr)
        return 1

    print("PE/COFF validation: x86-64, PE32+, EFI_APPLICATION")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
