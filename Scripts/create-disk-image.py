#!/usr/bin/env python3
"""Create a FAT16 EFI System Partition disk image for QEMU testing."""

import argparse
import os
import struct
import subprocess
import sys
import tempfile


def create_fat16_image(efi_dir, output_path, size_mb=4):
    """Create a FAT16 disk image with EFI boot files."""
    # Create a blank disk image
    size_bytes = size_mb * 1024 * 1024
    with open(output_path, 'wb') as f:
        f.write(b'\x00' * size_bytes)

    # Use diskpart on Windows to partition and format
    diskpart_script = f"""select vdisk file="{output_path}"
attach vdisk
create partition primary
assign letter=V
format fs=fat32 quick label="EFI"
exit"""

    script_path = output_path + '.diskpart'
    with open(script_path, 'w') as f:
        f.write(diskpart_script)

    try:
        result = subprocess.run(
            ['diskpart', '/s', script_path],
            capture_output=True, text=True, timeout=60
        )
        if result.returncode != 0:
            print(f"diskpart error: {result.stderr}", file=sys.stderr)
            return False

        # Copy EFI files
        efi_boot_dir = 'V:\\EFI\\BOOT'
        os.makedirs(efi_boot_dir, exist_ok=True)

        for fname in os.listdir(efi_dir):
            if fname.endswith('.efi'):
                src = os.path.join(efi_dir, fname)
                if 'WsPostTestApp' in fname:
                    dst = os.path.join(efi_boot_dir, 'BOOTX64.EFI')
                else:
                    dst = os.path.join(efi_boot_dir, fname)
                print(f"  Copying {fname} -> {os.path.relpath(dst, 'V:\\')}")
                import shutil
                shutil.copy2(src, dst)

        # Detach
        detach_script = f"""select vdisk file="{output_path}"
detach vdisk
exit"""
        with open(script_path, 'w') as f:
            f.write(detach_script)
        subprocess.run(['diskpart', '/s', script_path], capture_output=True, timeout=30)

        print(f"Disk image created: {output_path}")
        return True

    except Exception as e:
        print(f"Error: {e}", file=sys.stderr)
        return False
    finally:
        try:
            os.remove(script_path)
        except OSError:
            pass


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description='Create FAT16 EFI disk image')
    parser.add_argument('--efi-dir', required=True, help='Directory containing .efi files')
    parser.add_argument('--output', required=True, help='Output image path')
    parser.add_argument('--size-mb', type=int, default=4, help='Image size in MB')
    args = parser.parse_args()

    sys.exit(0 if create_fat16_image(args.efi_dir, args.output, args.size_mb) else 1)
