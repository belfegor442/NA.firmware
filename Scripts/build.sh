#!/bin/bash
# WS.firmware Build Script for Linux
#
# Builds the WS.firmware platform for QEMU x86_64 using EDK II GCC5 toolchain.

set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
WS_FIRMWARE_ROOT="$(dirname "$SCRIPT_DIR")"
EDK2_ROOT="$(dirname "$WS_FIRMWARE_ROOT")/edk2"
BUILD_TARGET="${1:-DEBUG}"
BUILD_ARCH="X64"
TOOL_CHAIN="GCC5"

echo "========================================"
echo "  WS.firmware Build"
echo "========================================"
echo "Target:     $BUILD_TARGET"
echo "Arch:       $BUILD_ARCH"
echo "Toolchain:  $TOOL_CHAIN"
echo ""

# Verify EDK II
if [ ! -d "$EDK2_ROOT" ]; then
    echo "ERROR: EDK II not found at $EDK2_ROOT"
    echo "Run ./Scripts/setup.sh first."
    exit 1
fi

# Setup environment
export WORKSPACE="$EDK2_ROOT"
export EDK_TOOLS_PATH="$EDK2_ROOT/BaseTools"
export PACKAGES_PATH="$WS_FIRMWARE_ROOT/Firmware:$EDK2_ROOT"

# Source EDK II environment
source "$EDK2_ROOT/edksetup.sh"

# DSC path
DSC_PATH="$WS_FIRMWARE_ROOT/Platform/QEMU/WSFirmwareQemu.dsc"
if [ ! -f "$DSC_PATH" ]; then
    echo "ERROR: DSC file not found at $DSC_PATH"
    exit 1
fi

echo "Building WS.firmware ..."
echo "DSC: $DSC_PATH"
echo ""

# Run build
build -p "$DSC_PATH" -a $BUILD_ARCH -t $TOOL_CHAIN -b $BUILD_TARGET

# Find output firmware
OUTPUT_DIR="$EDK2_ROOT/Build/WSFirmwareQemu/${BUILD_TARGET}_${BUILD_ARCH}"
FD_FILE=$(find "$OUTPUT_DIR" -name "WSFirmwareQemu*.fd" -type f 2>/dev/null | head -1)

if [ -n "$FD_FILE" ]; then
    echo ""
    echo "========================================"
    echo "  BUILD SUCCESSFUL"
    echo "========================================"
    echo ""
    echo "Firmware image: $FD_FILE"
    echo ""
    echo "To run in QEMU:"
    echo "  ./Scripts/run.sh"
else
    echo ""
    echo "ERROR: Build completed without producing a firmware image."
    if [ -d "$OUTPUT_DIR" ]; then
        find "$OUTPUT_DIR" -name "*.fd" -type f -print
    fi
    exit 1
fi
