#!/bin/bash
# WS.firmware QEMU Launch Script for Linux
#
# Finds the built firmware image and launches QEMU x86_64.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
WS_FIRMWARE_ROOT="$(dirname "$SCRIPT_DIR")"
EDK2_ROOT="$(dirname "$WS_FIRMWARE_ROOT")/edk2"

# Find QEMU
QEMU="qemu-system-x86_64"
if ! command -v "$QEMU" &>/dev/null; then
    echo "ERROR: QEMU not found. Install qemu-system-x86."
    exit 1
fi

# Find firmware image
FIRMWARE_PATH=""
if [ -n "${1:-}" ]; then
    FIRMWARE_PATH="$1"
else
    SEARCH_DIR="$EDK2_ROOT/Build/WSFirmwareQemu"
    if [ -d "$SEARCH_DIR" ]; then
        FIRMWARE_PATH=$(find "$SEARCH_DIR" -name "WSFirmwareQemu*.fd" -type f 2>/dev/null | head -1)
    fi
fi

if [ -z "$FIRMWARE_PATH" ] || [ ! -f "$FIRMWARE_PATH" ]; then
    echo "ERROR: Firmware image not found."
    echo "Build WS.firmware first with: ./Scripts/build.sh"
    exit 1
fi

echo "========================================"
echo "  WS.firmware QEMU Launch"
echo "========================================"
echo ""
echo "Firmware: $FIRMWARE_PATH"
echo "QEMU:     $QEMU"
echo ""

# Launch QEMU
QEMU_ARGS=(
    -bios "$FIRMWARE_PATH"
    -machine q35
    -m 256M
    -cpu qemu64
    -vga std
    -monitor stdio
    -no-reboot
)

# Pass only additional QEMU arguments; do not pass the firmware-path positional argument again.
if [ "$#" -gt 0 ]; then
    if [ -n "${1:-}" ] && [ "${1:-}" = "$FIRMWARE_PATH" ]; then
        shift
    fi
    QEMU_ARGS+=("$@")
fi

if "$QEMU" "${QEMU_ARGS[@]}"; then
    QEMU_STATUS=0
else
    QEMU_STATUS=$?
fi

echo ""
echo "QEMU exited with code: $QEMU_STATUS"
exit "$QEMU_STATUS"
