#!/usr/bin/env python3
"""Regression tests for the standalone UEFI PE/COFF image validator."""

import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
VALIDATOR = ROOT / "Scripts" / "validate-uefi-image.py"


def make_image(*, signature=b"PE\0\0", machine=0x8664, magic=0x20B, subsystem=10):
    pe_offset = 0x40
    optional_size = 0xF0
    image = bytearray(pe_offset + 24 + optional_size)
    image[:2] = b"MZ"
    struct.pack_into("<I", image, 0x3C, pe_offset)
    image[pe_offset : pe_offset + 4] = signature
    struct.pack_into("<H", image, pe_offset + 4, machine)
    struct.pack_into("<H", image, pe_offset + 20, optional_size)
    optional_offset = pe_offset + 24
    struct.pack_into("<H", image, optional_offset, magic)
    struct.pack_into("<H", image, optional_offset + 68, subsystem)
    return bytes(image)


class UefiImageValidationTests(unittest.TestCase):
    def run_validator(self, image):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "test.efi"
            path.write_bytes(image)
            return subprocess.run(
                [sys.executable, str(VALIDATOR), str(path)],
                capture_output=True,
                text=True,
                check=False,
            )

    def test_accepts_valid_x64_efi_application(self):
        result = self.run_validator(make_image())
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn("PE32+", result.stdout)

    def test_rejects_literal_backslash_signature(self):
        result = self.run_validator(make_image(signature=b"PE\\0\\0"))
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("PE signature", result.stderr)

    def test_rejects_wrong_machine(self):
        result = self.run_validator(make_image(machine=0x14C))
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("x86-64", result.stderr)

    def test_rejects_pe32_not_pe32_plus(self):
        result = self.run_validator(make_image(magic=0x10B))
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("PE32+", result.stderr)

    def test_rejects_non_efi_subsystem(self):
        result = self.run_validator(make_image(subsystem=3))
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("EFI_APPLICATION", result.stderr)

    def test_rejects_truncated_dos_header(self):
        result = self.run_validator(b"MZ")
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("DOS MZ", result.stderr)


if __name__ == "__main__":
    unittest.main(verbosity=2)
