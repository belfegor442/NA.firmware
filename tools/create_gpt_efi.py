import struct, os
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
shell_path = Path(os.environ.get('WS_SHELL_EFI', ROOT / 'tools' / 'shell.efi'))
img_path = Path(os.environ.get('WS_GPT_IMG', ROOT / 'tools' / 'efiboot.img'))
if not shell_path.is_file():
    raise SystemExit(f'Shell image not found: {shell_path}. Set WS_SHELL_EFI to a valid shell.efi.')
shell_data = shell_path.read_bytes()

sector_size = 512
disk_sectors = 204800  # 100MB
esp_start = 2048  # 1MB alignment
esp_sectors = disk_sectors - esp_start

img = bytearray(disk_sectors * sector_size)

# === Protective MBR at LBA 0 ===
mbr = bytearray(512)
mbr[446] = 0x00  # status
mbr[447] = 0x00  # CHS first
mbr[448] = 0x01  # CHS
mbr[449] = 0x00  # CHS
mbr[450] = 0xEE  # type: GPT protective
mbr[451] = 0xFF  # CHS last
mbr[452] = 0xFF  # CHS
mbr[453] = 0xFF  # CHS
struct.pack_into('<I', mbr, 454, 1)  # start LBA
struct.pack_into('<I', mbr, 458, disk_sectors - 1)  # total sectors
mbr[510] = 0x55
mbr[511] = 0xAA
img[0:512] = bytes(mbr)

# === GPT Header at LBA 1 ===
gpt = bytearray(512)
gpt[0:8] = b'EFI PART'
struct.pack_into('<I', gpt, 8, 0x00010000)  # revision 1.0
struct.pack_into('<I', gpt, 12, 92)  # header size
struct.pack_into('<I', gpt, 16, 0)  # header checksum (skip)
struct.pack_into('<I', gpt, 24, 1)  # my LBA
struct.pack_into('<I', gpt, 32, disk_sectors - 1)  # alternate LBA
struct.pack_into('<I', gpt, 40, 2)  # first usable LBA
struct.pack_into('<I', gpt, 48, disk_sectors - 33)  # last usable LBA

# Disk GUID (random-ish)
disk_guid = bytes([0x12,0x34,0x56,0x78,0x9A,0xBC,0xDE,0xF0,0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x88])
gpt[56:72] = disk_guid

struct.pack_into('<I', gpt, 72, 2)  # partition entries start LBA
struct.pack_into('<I', gpt, 80, 128)  # number of partition entries
struct.pack_into('<I', gpt, 84, 128)  # partition entry size

# Write GPT header
img[512:1024] = bytes(gpt)

# === Partition Entry at LBA 2 ===
# ESP partition
esp_guid = bytes([0xC1,0x2A,0x73,0x28,0xF8,0x1F,0x11,0xD2,0xBA,0x4B,0x00,0xA0,0xC9,0x3E,0xC9,0x3B])  # EFI System
pe = bytearray(128)
pe[0:16] = esp_guid  # type GUID
pe[16:32] = bytes([0xAB,0xCD,0xEF,0x01,0x23,0x45,0x67,0x89,0xAA,0xBB,0xCC,0xDD,0xEE,0xFF,0x00,0x11])  # unique GUID
struct.pack_into('<Q', pe, 32, esp_start)  # first LBA
struct.pack_into('<Q', pe, 40, esp_start + esp_sectors - 1)  # last LBA
struct.pack_into('<Q', pe, 48, 0x0000000000000000)  # attributes
pe[56:128] = b'EFI System Partition\x00'  # name

img[1024:1152] = bytes(pe)

# === GPT Backup Header at last LBA ===
backup_lba = disk_sectors - 1
backup_gpt = bytearray(512)
backup_gpt[0:8] = b'EFI PART'
struct.pack_into('<I', backup_gpt, 8, 0x00010000)
struct.pack_into('<I', backup_gpt, 12, 92)
struct.pack_into('<I', backup_gpt, 16, 0)
struct.pack_into('<I', backup_gpt, 24, backup_lba)  # my LBA
struct.pack_into('<I', backup_gpt, 32, 1)  # alternate LBA (primary)
struct.pack_into('<I', backup_gpt, 40, 2)
struct.pack_into('<I', backup_gpt, 48, disk_sectors - 33)
backup_gpt[56:72] = disk_guid
struct.pack_into('<I', backup_gpt, 72, backup_lba - 32)  # partition entries at backup - 32
struct.pack_into('<I', backup_gpt, 80, 128)
struct.pack_into('<I', backup_gpt, 84, 128)
img[backup_lba * 512:(backup_lba + 1) * 512] = bytes(backup_gpt)

# Backup partition entries at backup_lba - 32
backup_pe_lba = backup_lba - 32
img[backup_pe_lba * 512:backup_pe_lba * 512 + 128] = bytes(pe)

# === FAT32 in ESP ===
# ESP starts at esp_start, use FAT32
fat32_start = esp_start
fat32_sectors = esp_sectors

# FAT32 BPB
bpb = bytearray(512)
bpb[0:3] = b'\xEB\x58\x90'
bpb[3:11] = b'MSWIN4.1'
struct.pack_into('<H', bpb, 11, 512)  # bytes per sector
bpb[13] = 1  # sectors per cluster (keep small for FAT32 compatibility? use 8)
# Actually for FAT32, let's use clusters of 8 sectors
bpb[13] = 8
struct.pack_into('<H', bpb, 14, 32)  # reserved sectors (FAT32 needs more)
bpb[16] = 2  # number of FATs
# For FAT32, root entries is 0
struct.pack_into('<H', bpb, 17, 0)
struct.pack_into('<H', bpb, 19, 0)  # total sectors 16 (use 32)
bpb[21] = 0xF8  # media type
struct.pack_into('<H', bpb, 22, 0)  # sectors per FAT 16
struct.pack_into('<H', bpb, 24, 32)  # sectors per track
struct.pack_into('<H', bpb, 26, 2)  # heads
struct.pack_into('<I', bpb, 28, 0)  # hidden sectors
struct.pack_into('<I', bpb, 32, fat32_sectors)  # total sectors 32

# FAT32 specific
fat32_spc = bpb[13]
fat32_reserved = 32
fat32_root_cluster = 2

# Calculate FAT size
clusters = (fat32_sectors - fat32_reserved) // fat32_spc
# Each FAT entry is 4 bytes
fat_entries_bytes = clusters * 4
fat_size_sectors = (fat_entries_bytes + 511) // 512

struct.pack_into('<I', bpb, 36, fat_size_sectors)  # sectors per FAT 32
struct.pack_into('<H', bpb, 40, 0)  # drive description
struct.pack_into('<H', bpb, 42, 0)  # version
struct.pack_into('<I', bpb, 44, fat32_root_cluster)  # root cluster
struct.pack_into('<H', bpb, 48, 1)  # FSInfo sector
struct.pack_into('<H', bpb, 50, 6)  # backup boot sector
bpb[64] = 0x80  # drive number
bpb[65] = 0     # reserved
bpb[66] = 0x29  # extended boot sig
# Volume serial
bpb[67:71] = b'\x01\x02\x03\x04'
bpb[71:82] = b'NO NAME    '
bpb[82:90] = b'FAT32   '
bpb[510] = 0x55
bpb[511] = 0xAA

img[fat32_start * 512:(fat32_start + 1) * 512] = bytes(bpb)

# FSInfo sector at fat32_start + 1
fsinfo = bytearray(512)
struct.pack_into('<I', fsinfo, 0, 0x52526152)  # signature
struct.pack_into('<I', fsinfo, 484, 0x41615252)  # signature
struct.pack_into('<I', fsinfo, 488, 0x61417272)  # signature
struct.pack_into('<I', fsinfo, 492, clusters - 1)  # free clusters
struct.pack_into('<I', fsinfo, 496, fat32_root_cluster)  # next free cluster
img[(fat32_start + 1) * 512:(fat32_start + 2) * 512] = bytes(fsinfo)

# FAT32 table
fat32 = bytearray(fat_size_sectors * 512)
fat32[0:4] = b'\xF8\xFF\xFF\x0F'  # media type
fat32[4:8] = b'\xFF\xFF\xFF\x0F'  # end of chain for root cluster chain marker
fat32[8:12] = b'\xFF\xFF\xFF\x0F'  # cluster 2 end of chain marker (root)

# We'll store EFI/BOOT/BOOTX64.EFI in root directory (cluster 2)
# Cluster 2 is the root dir. We need to allocate data clusters for files.
# Root dir cluster 2 -> data starts at cluster 3

# Directory entries for root (cluster 2):
# Entry 1: "EFI" directory -> cluster 3
# Entry 2: "." and ".."

data_cluster_start = 3

efi_dir_cluster = data_cluster_start
boot_dir_cluster = data_cluster_start + 1
file_cluster_start = data_cluster_start + 2

clusters_for_file = (len(shell_data) + (fat32_spc * 512 - 1)) // (fat32_spc * 512)

# FAT chain for root (cluster 2) - single cluster
# Already set above: cluster 2 -> end

# FAT chain for EFI dir (cluster 3) -> BOOT dir
fat32_off = efi_dir_cluster * 4
struct.pack_into('<I', fat32, fat32_off, boot_dir_cluster)

# FAT chain for BOOT dir (cluster 4) -> file data
fat32_off = boot_dir_cluster * 4
struct.pack_into('<I', fat32, fat32_off, file_cluster_start)

# FAT chain for file data
for i in range(clusters_for_file):
    c = file_cluster_start + i
    off = c * 4
    if i < clusters_for_file - 1:
        struct.pack_into('<I', fat32, off, c + 1)
    else:
        struct.pack_into('<I', fat32, off, 0x0FFFFFF8)  # end of chain

# Write FAT
fat_offset = fat32_start + fat32_reserved
img[fat_offset * 512:(fat_offset + fat_size_sectors) * 512] = bytes(fat32)
# Second copy of FAT
fat2_offset = fat_offset + fat_size_sectors
img[fat2_offset * 512:(fat2_offset + fat_size_sectors) * 512] = bytes(fat32)

# Helper to write cluster data
def write_cluster(cluster_num, data):
    offset = (fat32_start + fat32_reserved + fat32_spc * fat_size_sectors * 2 + (cluster_num - 2) * fat32_spc) * 512
    img[offset:offset + len(data)] = data

# Root directory (cluster 2):
# Entry 0: "." 
# Entry 1: ".."
# Entry 2: "EFI" directory
root_entries = bytearray(fat32_spc * 512)

# "." entry
e = bytearray(32)
e[0:11] = b'.          '
e[11] = 0x10
struct.pack_into('<H', e, 26, 2)  # cluster
root_entries[0:32] = bytes(e)

# ".." entry
e = bytearray(32)
e[0:11] = b'..         '
e[11] = 0x10
struct.pack_into('<H', e, 26, 2)  # cluster
root_entries[32:64] = bytes(e)

# "EFI" directory entry
e = bytearray(32)
e[0:11] = b'EFI       '
e[11] = 0x10  # directory
struct.pack_into('<H', e, 26, efi_dir_cluster)
root_entries[64:96] = bytes(e)

write_cluster(2, bytes(root_entries))

# EFI directory (cluster 3):
# Entry 0: "." -> cluster 3
# Entry 1: ".." -> cluster 2
# Entry 2: "BOOT" directory -> cluster 4
efi_dir = bytearray(fat32_spc * 512)
e = bytearray(32)
e[0:11] = b'.          '
e[11] = 0x10
struct.pack_into('<H', e, 26, efi_dir_cluster)
efi_dir[0:32] = bytes(e)

e = bytearray(32)
e[0:11] = b'..         '
e[11] = 0x10
struct.pack_into('<H', e, 26, 2)
efi_dir[32:64] = bytes(e)

e = bytearray(32)
e[0:11] = b'BOOT      '
e[11] = 0x10
struct.pack_into('<H', e, 26, boot_dir_cluster)
efi_dir[64:96] = bytes(e)

write_cluster(efi_dir_cluster, bytes(efi_dir))

# BOOT directory (cluster 4):
# Entry 0: "." -> cluster 4
# Entry 1: ".." -> cluster 3
# Entry 2: "BOOTX64.EFI" -> file_cluster_start
boot_dir = bytearray(fat32_spc * 512)
e = bytearray(32)
e[0:11] = b'.          '
e[11] = 0x10
struct.pack_into('<H', e, 26, boot_dir_cluster)
boot_dir[0:32] = bytes(e)

e = bytearray(32)
e[0:11] = b'..         '
e[11] = 0x10
struct.pack_into('<H', e, 26, efi_dir_cluster)
boot_dir[32:64] = bytes(e)

# BOOTX64.EFI
e = bytearray(32)
e[0:8] = b'BOOTX64 '
e[8:11] = b'EFI'
e[11] = 0x20  # archive
struct.pack_into('<I', e, 28, len(shell_data))
struct.pack_into('<H', e, 26, file_cluster_start)
boot_dir[64:96] = bytes(e)

write_cluster(boot_dir_cluster, bytes(boot_dir))

# Write shell.efi data
file_data = bytearray(clusters_for_file * fat32_spc * 512)
file_data[:len(shell_data)] = shell_data
write_cluster(file_cluster_start, bytes(file_data))

with open(img_path, 'wb') as f:
    f.write(img)
print(f'Created {img_path} ({os.path.getsize(img_path)} bytes)')
print(f'Clusters for file: {clusters_for_file}, data cluster start: {file_cluster_start}')
print(f'FAT32 sectors per cluster: {fat32_spc}, reserved: {fat32_reserved}')
