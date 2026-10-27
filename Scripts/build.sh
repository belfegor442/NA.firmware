#!/bin/bash
# WS.firmware Build Script for Linux
#
# Builds the WS.firmware platform for QEMU x86_64 with EDK II.
# Mirrors Scripts/build.ps1: WORKSPACE is the repository root, not edk2.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
WS_ROOT="$(dirname "$SCRIPT_DIR")"

resolve_edk2() {
    if [ -n "${EDK2_ROOT:-}" ] && [ -f "$EDK2_ROOT/edksetup.sh" ]; then
        echo "$EDK2_ROOT"
    elif [ -f "$WS_ROOT/edk2/edksetup.sh" ]; then
        echo "$WS_ROOT/edk2"
    elif [ -f "$(dirname "$WS_ROOT")/edk2/edksetup.sh" ]; then
        echo "$(dirname "$WS_ROOT")/edk2"
    else
        echo ""
    fi
}

EDK2_ROOT="$(resolve_edk2)"
BUILD_TARGET="${1:-RELEASE}"
BUILD_ARCH="X64"
TOOLCHAIN="${WS_TOOLCHAIN:-GCC}"
JOBS="${WS_BUILD_JOBS:-$(nproc 2>/dev/null || echo 4)}"

case "$BUILD_TARGET" in
    DEBUG|RELEASE|NOOPT) ;;
    *) echo "ERROR: target must be DEBUG, RELEASE or NOOPT (got '$BUILD_TARGET')." >&2; exit 2 ;;
esac
if ! [[ "$JOBS" =~ ^[1-9][0-9]*$ ]]; then
    echo "ERROR: WS_BUILD_JOBS must be a positive integer (got '$JOBS')." >&2
    exit 2
fi
if ! [[ "$TOOLCHAIN" =~ ^[A-Za-z0-9_+-]+$ ]]; then
    echo "ERROR: invalid WS_TOOLCHAIN value." >&2
    exit 2
fi

echo "========================================"
echo "  WS.firmware Build"
echo "========================================"
echo "Target:     $BUILD_TARGET"
echo "Arch:       $BUILD_ARCH"
echo "Toolchain:  $TOOLCHAIN"
echo ""

if [ -z "$EDK2_ROOT" ]; then
    echo "ERROR: EDK II not found (looked in \$EDK2_ROOT, $WS_ROOT/edk2 and a sibling checkout)." >&2
    echo "Run ./Scripts/setup.sh first." >&2
    exit 1
fi
if [ ! -x "$EDK2_ROOT/BaseTools/BinWrappers/PosixLike/build" ] &&
   [ ! -f "$EDK2_ROOT/BaseTools/Source/Python/build/build.py" ]; then
    echo "ERROR: EDK2_ROOT does not contain the EDK II build system: $EDK2_ROOT" >&2
    exit 1
fi

DSC_PATH="$WS_ROOT/Platform/QEMU/WSFirmwareQemu.dsc"
if [ ! -f "$DSC_PATH" ]; then
    echo "ERROR: DSC file not found at $DSC_PATH"
    exit 1
fi

if [ ! -f "$WS_ROOT/Conf/target.txt" ]; then
    echo "ERROR: Conf/target.txt missing. Run ./Scripts/setup.sh first."
    exit 1
fi

# Layout contract shared with Scripts/ws-env.ps1.
export WORKSPACE="$WS_ROOT"
export PACKAGES_PATH="$WS_ROOT:$EDK2_ROOT"
export EDK_TOOLS_PATH="$EDK2_ROOT/BaseTools"
export CONF_PATH="$WS_ROOT/Conf"
export PYTHON_COMMAND="python3"
export PYTHONPATH="$EDK2_ROOT/BaseTools/Source/Python"
export PATH="$WS_ROOT/tools:$EDK2_ROOT/BaseTools/BinWrappers/PosixLike:$EDK2_ROOT/BaseTools/Source/C/bin:$PATH"

echo "Building WS.firmware ..."
echo "DSC: $DSC_PATH"
echo ""

python3 "$EDK2_ROOT/BaseTools/Source/Python/build/build.py" \
    -p "$DSC_PATH" \
    -a "$BUILD_ARCH" \
    -t "$TOOLCHAIN" \
    -b "$BUILD_TARGET" \
    -n "$JOBS"

OUTPUT_DIR="$WS_ROOT/Build/WSFirmwareQemu/${BUILD_TARGET}_${TOOLCHAIN}"
APP_FILE="$OUTPUT_DIR/X64/Firmware/Core/WSFirmwareBootMenuApp/OUTPUT/WSFirmwareBootMenuApp.efi"
FD_FILE=""
if [ -d "$OUTPUT_DIR/FV" ]; then
    if [ -f "$OUTPUT_DIR/FV/OVMF_CODE.fd" ]; then
        FD_FILE="$OUTPUT_DIR/FV/OVMF_CODE.fd"
    else
        FD_FILE="$(find "$OUTPUT_DIR/FV" -maxdepth 1 -name '*.fd' -type f 2>/dev/null | head -1 || true)"
    fi
fi

if [ -z "$FD_FILE" ]; then
    echo ""
    echo "ERROR: Build completed without producing a firmware image."
    [ -d "$OUTPUT_DIR" ] && find "$OUTPUT_DIR" -name '*.fd' -type f -print
    exit 1
fi

if [ ! -s "$APP_FILE" ]; then
    echo ""
    echo "ERROR: Build completed without the standalone UEFI boot-menu application:"
    echo "  $APP_FILE"
    exit 1
fi

APP_BYTES="$(wc -c < "$APP_FILE" | tr -d '[:space:]')"
APP_MIB="$(awk -v bytes="$APP_BYTES" 'BEGIN { printf "%.2f", bytes / 1048576 }')"

echo ""
echo "========================================"
echo "  BUILD SUCCESSFUL"
echo "========================================"
echo ""
echo "Firmware image: $FD_FILE"
echo "UEFI app:       $APP_FILE"
echo "UEFI app size:  $APP_BYTES bytes ($APP_MIB MiB)"
echo ""
echo "The UEFI app is the USB-test artifact; the .fd image is for emulation."
echo "To run the emulation tests: ./Scripts/run.sh"
