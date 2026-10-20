#!/bin/bash
# WS.firmware QEMU Launch Script for Linux
#
# Finds the built firmware image and launches QEMU x86_64 with the split
# pflash layout (OVMF_CODE.fd + OVMF_VARS.fd) so NVRAM writes never dirty the
# build tree. Mirrors Scripts/run.ps1.
#
# Usage:
#   ./Scripts/run.sh [options] [firmware-image]
#
# Options:
#   --headless       Run without a window; serial/debug output go to log files.
#                    Returns once POST hands off to the boot manager (WS_BOOT_HANDOFF).
#   --timeout N      Seconds to wait in headless mode before killing QEMU.
#                    0 keeps it running. Default: 60.
#   --disk IMAGE     Attach a disk image as the first hard disk.
#   --memory MB      Guest memory in megabytes. Default: 512.
#   --serial-log F   Serial log path (default Build/QemuState/serial.log).
#   --debug-log F    Debug log path (default Build/QemuState/debugcon.log).
#   -h, --help       Show this help.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
WS_ROOT="$(dirname "$SCRIPT_DIR")"
STATE_DIR="$WS_ROOT/Build/QemuState"

HEADLESS=0
TIMEOUT=60
DISK=""
MEMORY=512
SERIAL_LOG=""
DEBUG_LOG=""
FIRMWARE=""

while [ "$#" -gt 0 ]; do
    case "$1" in
        --headless)   HEADLESS=1 ;;
        --timeout)    TIMEOUT="${2:?--timeout requires a value}"; shift ;;
        --disk)       DISK="${2:?--disk requires a value}"; shift ;;
        --memory)     MEMORY="${2:?--memory requires a value}"; shift ;;
        --serial-log) SERIAL_LOG="${2:?--serial-log requires a value}"; shift ;;
        --debug-log)  DEBUG_LOG="${2:?--debug-log requires a value}"; shift ;;
        -h|--help)    sed -n '2,25p' "$0"; exit 0 ;;
        --)           shift; break ;;
        -*)           echo "ERROR: unknown option: $1"; exit 1 ;;
        *)            FIRMWARE="$1" ;;
    esac
    shift
done

QEMU="${WS_QEMU:-qemu-system-x86_64}"
if ! command -v "$QEMU" >/dev/null 2>&1; then
    echo "ERROR: $QEMU not found. Install qemu-system-x86."
    exit 1
fi

# --- Locate the firmware image ------------------------------------------------
CODE_FD=""
VARS_FD=""
COMBINED_FD=""

if [ -n "$FIRMWARE" ]; then
    if [ ! -f "$FIRMWARE" ]; then
        echo "ERROR: Firmware image not found at $FIRMWARE"
        exit 1
    fi
    COMBINED_FD="$FIRMWARE"
elif [ -d "$WS_ROOT/Build/WSFirmwareQemu" ]; then
    SEARCH_ROOT="$WS_ROOT/Build/WSFirmwareQemu"
    for fv in "$SEARCH_ROOT"/*/FV; do
        [ -d "$fv" ] || continue
        if [ -f "$fv/OVMF_CODE.fd" ] && [ -f "$fv/OVMF_VARS.fd" ]; then
            CODE_FD="$fv/OVMF_CODE.fd"
            VARS_FD="$fv/OVMF_VARS.fd"
            break
        fi
        if [ -z "$COMBINED_FD" ]; then
            COMBINED_FD="$(find "$fv" -maxdepth 1 -name '*.fd' -type f 2>/dev/null | head -1 || true)"
        fi
    done
fi

if [ -z "$CODE_FD" ] && [ -z "$COMBINED_FD" ]; then
    echo "ERROR: Firmware image not found."
    echo "Build WS.firmware first with: ./Scripts/build.sh"
    exit 1
fi

mkdir -p "$STATE_DIR"
[ -n "$SERIAL_LOG" ] || SERIAL_LOG="$STATE_DIR/serial.log"
[ -n "$DEBUG_LOG" ]  || DEBUG_LOG="$STATE_DIR/debugcon.log"
: > "$SERIAL_LOG"
: > "$DEBUG_LOG"

# --- QEMU arguments -----------------------------------------------------------

QEMU_ARGS=(
    -machine q35
    -m "$MEMORY"
    -cpu qemu64
    -vga std
    -no-reboot
)

if [ -n "$CODE_FD" ]; then
    VARS_COPY="$STATE_DIR/OVMF_VARS.fd"
    cp -f "$VARS_FD" "$VARS_COPY"
    QEMU_ARGS+=(
        -drive "if=pflash,format=raw,readonly=on,file=$CODE_FD"
        -drive "if=pflash,format=raw,file=$VARS_COPY"
    )
else
    QEMU_ARGS+=(-bios "$COMBINED_FD")
fi

if [ -n "$DISK" ]; then
    if [ ! -f "$DISK" ]; then
        echo "ERROR: Disk image not found: $DISK"
        exit 1
    fi
    QEMU_ARGS+=(-drive "if=virtio,format=raw,file=$DISK")
fi

if [ "$HEADLESS" -eq 1 ]; then
    QEMU_ARGS+=(
        -display none
        -serial "file:$SERIAL_LOG"
        -debugcon "file:$DEBUG_LOG"
        -global isa-debugcon.iobase=0x402
    )
else
    QEMU_ARGS+=(
        -serial "file:$SERIAL_LOG"
        -debugcon "file:$DEBUG_LOG"
        -global isa-debugcon.iobase=0x402
        -monitor stdio
    )
fi

echo "========================================"
echo "  WS.firmware QEMU Launch"
echo "========================================"
echo ""
echo "Firmware: ${CODE_FD:-$COMBINED_FD}"
echo "QEMU:     $QEMU"
echo "Serial:   $SERIAL_LOG"
echo "Debug:    $DEBUG_LOG"
if [ -n "$DISK" ]; then
    echo "Disk:     $DISK"
fi
echo ""

if [ "$HEADLESS" -eq 0 ]; then
    # Interactive session: hand the terminal to QEMU.
    "$QEMU" "${QEMU_ARGS[@]}" || exit $?
    echo ""
    echo "QEMU exited."
    exit 0
fi

# --- Headless: wait for the POST handoff marker ------------------------------

"$QEMU" "${QEMU_ARGS[@]}" &
QEMU_PID=$!

cleanup() {
    if kill -0 "$QEMU_PID" 2>/dev/null; then
        kill -9 "$QEMU_PID" 2>/dev/null || true
        wait "$QEMU_PID" 2>/dev/null || true
    fi
}
trap cleanup EXIT

STATUS=1
DEADLINE=$(( $(date +%s) + TIMEOUT ))
while [ "$TIMEOUT" -eq 0 ] || [ "$(date +%s)" -lt "$DEADLINE" ]; do
    if grep -q "WS_BOOT_HANDOFF" "$SERIAL_LOG" 2>/dev/null; then
        STATUS=0
        break
    fi
    if ! kill -0 "$QEMU_PID" 2>/dev/null; then
        STATUS=1
        break
    fi
    sleep 0.5
done

cleanup
trap - EXIT

if [ "$STATUS" -eq 0 ]; then
    echo "POST completed: WS_BOOT_HANDOFF observed in $SERIAL_LOG"
else
    echo "ERROR: WS_BOOT_HANDOFF not observed within ${TIMEOUT}s (see $SERIAL_LOG)."
fi
exit "$STATUS"
