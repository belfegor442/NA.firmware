#!/bin/bash
# WS.firmware Clean Script for Linux
#
# Removes build artifacts. Does NOT delete source code.

set -e

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
WS_ROOT="$(dirname "$SCRIPT_DIR")"

echo "========================================"
echo "  WS.firmware Clean"
echo "========================================"
echo ""

# Clean build output (WORKSPACE is the repository root)
BUILD_DIR="$WS_ROOT/Build/WSFirmwareQemu"
if [ -d "$BUILD_DIR" ]; then
    echo "Removing: $BUILD_DIR"
    rm -rf "$BUILD_DIR"
    echo "[OK] Build directory removed"
else
    echo "[OK] No build artifacts to clean"
fi

# Clean QEMU state (variable copies and serial/debug logs)
STATE_DIR="$WS_ROOT/Build/QemuState"
if [ -d "$STATE_DIR" ]; then
    echo "Removing: $STATE_DIR"
    rm -rf "$STATE_DIR"
fi

# Clean generated Conf files
CONF_DIR="$WS_ROOT/Conf"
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
