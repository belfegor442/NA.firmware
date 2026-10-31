#!/usr/bin/env bash
# Build only the standalone NA UEFI boot-menu application.
# This avoids rebuilding/packaging the full OVMF image for a USB test artifact.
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
case "$BUILD_TARGET" in
    DEBUG|RELEASE|NOOPT) ;;
    *) echo "ERROR: target must be DEBUG, RELEASE or NOOPT (got '$BUILD_TARGET')." >&2; exit 2 ;;
esac

TOOLCHAIN="${WS_TOOLCHAIN:-GCC}"
JOBS="${WS_BUILD_JOBS:-$(nproc 2>/dev/null || echo 4)}"
DSC_PATH="$WS_ROOT/Platform/QEMU/WSFirmwareQemu.dsc"
MODULE_PATH="Firmware/Core/WSFirmwareBootMenuApp.inf"
APP_PATH="$WS_ROOT/Build/WSFirmwareQemu/${BUILD_TARGET}_${TOOLCHAIN}/X64/Firmware/Core/WSFirmwareBootMenuApp/OUTPUT/WSFirmwareBootMenuApp.efi"

if [ -z "$EDK2_ROOT" ]; then
    echo "ERROR: EDK II not found. Run ./Scripts/setup.sh first or set EDK2_ROOT." >&2
    exit 1
fi
if [ ! -f "$DSC_PATH" ] || [ ! -f "$WS_ROOT/$MODULE_PATH" ] || [ ! -f "$WS_ROOT/Conf/target.txt" ]; then
    echo "ERROR: platform, application INF or Conf/target.txt missing. Run ./Scripts/setup.sh and check the repository." >&2
    exit 1
fi

export WORKSPACE="$WS_ROOT"
export PACKAGES_PATH="$WS_ROOT:$EDK2_ROOT"
export EDK_TOOLS_PATH="$EDK2_ROOT/BaseTools"
export CONF_PATH="$WS_ROOT/Conf"
export PYTHON_COMMAND="python3"
export PYTHONPATH="$EDK2_ROOT/BaseTools/Source/Python"
export PATH="$WS_ROOT/tools:$EDK2_ROOT/BaseTools/BinWrappers/PosixLike:$EDK2_ROOT/BaseTools/Source/C/bin:$PATH"

echo "Building standalone UEFI application only"
echo "Target: $BUILD_TARGET"
echo "Module: $MODULE_PATH"
python3 "$EDK2_ROOT/BaseTools/Source/Python/build/build.py" \
    -p "$DSC_PATH" \
    -m "$MODULE_PATH" \
    -a X64 \
    -t "$TOOLCHAIN" \
    -b "$BUILD_TARGET" \
    -n "$JOBS"

if [ ! -s "$APP_PATH" ]; then
    echo "ERROR: standalone UEFI application missing or empty: $APP_PATH" >&2
    exit 1
fi

# Validate the actual PE/COFF header before advertising the artifact as bootable.
python3 "$SCRIPT_DIR/validate-uefi-image.py" "$APP_PATH"
APP_BYTES="$(wc -c < "$APP_PATH" | tr -d '[:space:]')"
APP_MIB="$(awk -v bytes="$APP_BYTES" 'BEGIN { printf "%.2f", bytes / 1048576 }')"
echo "UEFI application: $APP_PATH"
echo "UEFI application size: $APP_BYTES bytes ($APP_MIB MiB)"
if command -v sha256sum >/dev/null 2>&1; then
    printf "SHA-256: "
    sha256sum "$APP_PATH" | awk '{ print $1 }'
fi
echo "Build mode: $BUILD_TARGET; no full OVMF image was required."
