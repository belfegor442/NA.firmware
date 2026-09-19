#!/bin/bash
# WS.firmware Clean Script for Linux
#
# Removes build artifacts. Does NOT delete source code.

set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
WS_FIRMWARE_ROOT="$(dirname "$SCRIPT_DIR")"
EDK2_ROOT="$(dirname "$WS_FIRMWARE_ROOT")/edk2"

echo "========================================"
echo "  WS.firmware Clean"
echo "========================================"
echo ""

# Clean build output
BUILD_DIR="$EDK2_ROOT/Build/WSFirmwareQemu"
if [ -d "$BUILD_DIR" ]; then
    echo "Removing: $BUILD_DIR"
    rm -rf "$BUILD_DIR"
    echo "[OK] Build directory removed"
else
    echo "[OK] No build artifacts to clean"
fi

# Clean generated Conf files
CONF_DIR="$EDK2_ROOT/Conf"
if [ -d "$CONF_DIR" ]; then
    for f in target.txt tools_def.txt build_rule.txt; do
        if [ -f "$CONF_DIR/$f" ]; then
            echo "Removing: $f"
            rm -f "$CONF_DIR/$f"
        fi
    done
fi

echo ""
echo "========================================"
echo "  Clean complete!"
echo "========================================"
echo ""
echo "To rebuild: ./Scripts/build.sh"
