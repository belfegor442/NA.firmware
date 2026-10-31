#!/bin/bash
# WS.firmware Environment Setup for Linux
#
# Clones EDK II (if needed), initializes submodules, materializes Conf files
# and builds the BaseTools C utilities.
#
# Layout contract (same as Scripts/ws-env.ps1):
#   WORKSPACE      = <repo>            (the WS.firmware repository root)
#   PACKAGES_PATH  = <repo>:<repo>/edk2
#   EDK2           = <repo>/edk2       (or $EDK2_ROOT, or a sibling checkout)
#   CONF_PATH      = <repo>/Conf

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
        echo "$WS_ROOT/edk2"
    fi
}

EDK2_ROOT="$(resolve_edk2)"
TOOLCHAIN="${WS_TOOLCHAIN:-GCC}"
EDK2_TAG="${WS_EDK2_TAG:-edk2-stable202608}"

echo "========================================"
echo "  WS.firmware Environment Setup"
echo "========================================"
echo ""
echo "WS.firmware root: $WS_ROOT"
echo "EDK II target:    $EDK2_ROOT"
echo "Toolchain tag:    $TOOLCHAIN"
echo ""

check_tool() {
    if command -v "$1" >/dev/null 2>&1; then
        echo "[OK] $1 found: $(command -v "$1")"
        return 0
    fi
    echo "[WARN] $1 not found"
    return 1
}

for tool in gcc make nasm python3 git; do
    if ! check_tool "$tool"; then
        echo "ERROR: required tool missing: $tool"
        exit 1
    fi
done

check_tool iasl   || echo "  (iasl is only needed if the platform compiles ASL)"
check_tool qemu-system-x86_64 || echo "  (qemu-system-x86_64 is only needed to run the firmware)"

# --- EDK II ------------------------------------------------------------------

if [ ! -f "$EDK2_ROOT/edksetup.sh" ]; then
    echo ""
    echo "Cloning EDK II ($EDK2_TAG) to $EDK2_ROOT ..."
    mkdir -p "$(dirname "$EDK2_ROOT")"
    git clone --depth 1 --branch "$EDK2_TAG" https://github.com/tianocore/edk2.git "$EDK2_ROOT"
else
    if ! git -C "$EDK2_ROOT" rev-parse --is-inside-work-tree >/dev/null 2>&1; then
        echo "ERROR: EDK2_ROOT exists but is not a Git checkout: $EDK2_ROOT" >&2
        exit 1
    fi
    echo ""
    echo "Selecting pinned EDK II revision: $EDK2_TAG"
    git -C "$EDK2_ROOT" fetch --depth 1 origin "refs/tags/$EDK2_TAG"
    git -C "$EDK2_ROOT" checkout --detach FETCH_HEAD
fi

echo ""
echo "Initializing EDK II submodules ..."
(
    cd "$EDK2_ROOT"
    git submodule update --init --recursive --depth 1
)

# --- Conf --------------------------------------------------------------------

CONF_DIR="$WS_ROOT/Conf"
TEMPLATE_DIR="$EDK2_ROOT/BaseTools/Conf"
mkdir -p "$CONF_DIR"

for name in target tools_def build_rule; do
    if [ ! -f "$CONF_DIR/$name.txt" ] && [ -f "$TEMPLATE_DIR/$name.template" ]; then
        cp "$TEMPLATE_DIR/$name.template" "$CONF_DIR/$name.txt"
        echo "[OK] Conf/$name.txt created from template"
    fi
done

if [ ! -f "$CONF_DIR/target.txt" ]; then
    echo "ERROR: Conf/target.txt missing and no template in $TEMPLATE_DIR"
    exit 1
fi

set_conf() {
    local key="$1" value="$2"
    if grep -qE "^$key[[:space:]]*=" "$CONF_DIR/target.txt"; then
        sed -i -E "s|^$key[[:space:]]*=.*|$key = $value|" "$CONF_DIR/target.txt"
    else
        echo "$key = $value" >> "$CONF_DIR/target.txt"
    fi
}

set_conf "ACTIVE_PLATFORM" "Platform/QEMU/WSFirmwareQemu.dsc"
set_conf "TARGET"          "DEBUG"
set_conf "TARGET_ARCH"     "X64"
set_conf "TOOL_CHAIN_TAG"  "$TOOLCHAIN"

# --- BaseTools ---------------------------------------------------------------

echo ""
echo "Building BaseTools C utilities ..."
make -C "$EDK2_ROOT/BaseTools/Source/C" -j"$(nproc)"

echo ""
echo "Environment:"
echo "  WORKSPACE      = $WS_ROOT"
echo "  PACKAGES_PATH  = $WS_ROOT:$EDK2_ROOT"
echo "  EDK_TOOLS_PATH = $EDK2_ROOT/BaseTools"
echo "  CONF_PATH      = $CONF_DIR"
echo ""
echo "========================================"
echo "  Setup complete!"
echo "========================================"
echo ""
echo "To build WS.firmware, run:"
echo "  ./Scripts/build.sh"
