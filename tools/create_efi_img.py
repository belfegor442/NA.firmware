import struct, os
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
shell_path = Path(os.environ.get('WS_SHELL_EFI', ROOT / 'tools' / 'shell.efi'))
img_path = ROOT / 'tools' / 'efiboot.img'
if not shell_path.is_file():
    raise SystemExit(f'Shell image not found: {shell_path}. Set WS_SHELL_EFI to a valid shell.efi.')
shell_data = shell_path.read_bytes()

sector_size = 512
total_sectors = 2880
sectors_per_cluster = 1
reserved_sectors = 1
num_fats = 1
root_entries = 16
sectors_per_fat = 14

data_area_start = reserved_sectors + num_fats * sectors_per_fat + (root_entries * 32 + sector_size - 1) // sector_size

img = bytearray(total_sectors * sector_size)

img[0:3] = b'\xEB\x58\x90'
img[3:11] = b'MSWIN4.1'
struct.pack_into('<H', img, 11, sector_size)
img[13] = sectors_per_cluster
struct.pack_into('<H', img, 14, reserved_sectors)
img[16] = num_fats
struct.pack_into('<H', img, 17, root_entries)
struct.pack_into('<H', img, 19, total_sectors)
img[21] = 0xF8
struct.pack_into('<H', img, 22, sectors_per_fat)
struct.pack_into('<H', img, 24, 32)
struct.pack_into('<H', img, 26, 2)
img[38] = 0x29
img[62:70] = b'NO NAME    '
img[70:78] = b'FAT12   '
img[510:512] = b'\x55\xAA'

fat = bytearray(sectors_per_fat * sector_size)
fat[0] = 0xF8
fat[1] = 0xFF
fat[2] = 0xFF

clusters_for_file = (len(shell_data) + sector_size - 1) // sector_size

def set_fat12_entry(fat, cluster, value):
    byte_offset = cluster + (cluster // 2)
    if cluster % 2 == 0:
        fat[byte_offset] = value & 0xFF
        fat[byte_offset + 1] = (fat[byte_offset + 1] & 0xF0) | ((value >> 8) & 0x0F)
    else:
        fat[byte_offset] = (fat[byte_offset] & 0x0F) | ((value & 0x0F) << 4)
        fat[byte_offset + 1] = (value >> 4) & 0xFF

set_fat12_entry(fat, 2, 3)
set_fat12_entry(fat, 3, 4)
for i in range(clusters_for_file):
    c = 4 + i
    if i < clusters_for_file - 1:
        set_fat12_entry(fat, c, c + 1)
    else:
        set_fat12_entry(fat, c, 0xFF8)

fat_start = reserved_sectors * sector_size
img[fat_start:fat_start + len(fat)] = fat

root_start = (reserved_sectors + num_fats * sectors_per_fat) * sector_size

e = bytearray(32)
e[0:11] = b'EFI       '
e[11] = 0x10
struct.pack_into('<H', e, 26, 2)
img[root_start:root_start + 32] = bytes(e)

def cluster_off(c):
    return (data_area_start + (c - 2)) * sector_size

e2 = bytearray(32)
e2[0:11] = b'BOOT      '
e2[11] = 0x10
struct.pack_into('<H', e2, 26, 3)
off = cluster_off(2)
img[off:off+32] = bytes(e2)

e3 = bytearray(32)
e3[0:11] = b'BOOTX64 EFI'
e3[11] = 0x20
struct.pack_into('<H', e3, 26, 4)
struct.pack_into('<I', e3, 28, len(shell_data))
off = cluster_off(3)
img[off:off+32] = bytes(e3)

off = cluster_off(4)
img[off:off+len(shell_data)] = shell_data

with open(img_path, 'wb') as f:
    f.write(img)
print(f'Created {img_path} ({os.path.getsize(img_path)} bytes)')
print(f'Shell: {len(shell_data)} bytes, clusters: {clusters_for_file}')
