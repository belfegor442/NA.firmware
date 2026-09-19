#!/bin/bash
# WS.firmware Environment Setup for Linux
#
# Clones EDK II, initializes submodules, and builds BaseTools.

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
WS_FIRMWARE_ROOT="$(dirname "$SCRIPT_DIR")"
EDK2_ROOT="$(dirname "$WS_FIRMWARE_ROOT")/edk2"

echo "========================================"
echo "  WS.firmware Environment Setup"
echo "========================================"
echo ""
echo "WS.firmware root: $WS_FIRMWARE_ROOT"
echo "EDK II target:    $EDK2_ROOT"
echo ""

# Check tools
check_tool() {
    if command -v "$1" &>/dev/null; then
        echo "[OK] $1 found: $(command -v "$1")"
        return 0
    else
        echo "[WARN] $1 not found"
        return 1
    fi
}

for tool in gcc nasm python3 qemu-system-x86_64 git; do
    if ! check_tool "$tool"; then
        echo "ERROR: required tool missing: $tool"
        exit 1
    fi
done

# Clone EDK II
if [ ! -d "$EDK2_ROOT" ]; then
    echo ""
    echo "Cloning EDK II to $EDK2_ROOT ..."
    git clone https://github.com/tianocore/edk2.git "$EDK2_ROOT"
fi

# Initialize submodules
echo ""
echo "Initializing EDK II submodules ..."
cd "$EDK2_ROOT"
git submodule update --init --recursive 2>/dev/null || true
cd "$SCRIPT_DIR"

# Setup environment
export WORKSPACE="$EDK2_ROOT"
export EDK_TOOLS_PATH="$EDK2_ROOT/BaseTools"
export PACKAGES_PATH="$WS_FIRMWARE_ROOT/Firmware:$EDK2_ROOT"

echo ""
echo "Environment variables:"
echo "  WORKSPACE     = $WORKSPACE"
echo "  PACKAGES_PATH = $PACKAGES_PATH"
echo "  EDK_TOOLS_PATH= $EDK_TOOLS_PATH"

# Source edksetup.sh
echo ""
echo "Sourcing edksetup.sh ..."
source "$EDK2_ROOT/edksetup.sh"

# Build BaseTools
echo ""
echo "Building BaseTools ..."
if [ -x "$EDK2_ROOT/BaseTools/BinWrappers/PosixLike/build" ] || [ -f "$EDK2_ROOT/BaseTools/BinWrappers/PosixLike/build" ]; then
    echo "[OK] BaseTools already available"
else
    make -C "$EDK2_ROOT/BaseTools/Source/C" -j"$(nproc)"
fi

echo ""
echo "========================================"
echo "  Setup complete!"
echo "========================================"
echo ""
echo "To build WS.firmware, run:"
echo "  ./Scripts/build.sh"
