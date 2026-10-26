#!/bin/bash
# WS.firmware Build Tests
#
# Validates that WS.firmware builds successfully on Linux and that the
# expected artifacts are produced. Mirrors Tests/test_build.ps1.

set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
WS_ROOT="$(dirname "$SCRIPT_DIR")"
TOOLCHAIN="${WS_TOOLCHAIN:-GCC}"
PASSED=0
FAILED=0
BUILD_LOG="$WS_ROOT/Build/test-build.log"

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

check() {
    local name="$1"; shift
    printf "  Testing: %s ... " "$name"
    if "$@" >/dev/null 2>&1; then
        echo "[PASS]"
        PASSED=$((PASSED + 1))
    else
        echo "[FAIL]"
        FAILED=$((FAILED + 1))
    fi
}

echo "========================================"
echo "  WS.firmware Build Tests"
echo "========================================"
echo ""

check "DSC configuration exists"  test -f "$WS_ROOT/Platform/QEMU/WSFirmwareQemu.dsc"
check "FDF configuration exists"  test -f "$WS_ROOT/Platform/QEMU/WSFirmwareQemu.fdf"
check "DEC package exists"        test -f "$WS_ROOT/Firmware/WSFirmwarePkg.dec"
check "Core module INF exists"    test -f "$WS_ROOT/Firmware/Core/WSFirmwareCore.inf"
check "Core source file exists"   test -f "$WS_ROOT/Firmware/Core/WSFirmwareCore.c"
check "POST source file exists"   test -f "$WS_ROOT/Firmware/POST/WsPostManager.c"
check "EDK II is available"       test -n "$EDK2_ROOT"
check "Toolchain is available"    command -v gcc
check "QEMU is available"         command -v qemu-system-x86_64

build_firmware() {
    mkdir -p "$WS_ROOT/Build"
    if ! "$WS_ROOT/Scripts/build.sh" DEBUG > "$BUILD_LOG" 2>&1; then
        return 1
    fi
    return 0
}

printf "  Testing: Build completes successfully ... "
if build_firmware; then
    echo "[PASS]"
    PASSED=$((PASSED + 1))
else
    echo "[FAIL]"
    FAILED=$((FAILED + 1))
    echo "      Build output (tail):"
    tail -n 30 "$BUILD_LOG" 2>/dev/null | sed 's/^/      /'
fi

find_image() {
    local fv
    for fv in "$WS_ROOT"/Build/WSFirmwareQemu/*/FV; do
        [ -d "$fv" ] || continue
        # The QEMU boot tests use split pflash and require both files.
        # A lone .fd file is not a bootable artifact for this test suite.
        if [ -f "$fv/OVMF_CODE.fd" ] && [ -f "$fv/OVMF_VARS.fd" ]; then
            return 0
        fi
    done
    return 1
}

find_test_app() {
    local app
    for app in "$WS_ROOT"/Build/WSFirmwareQemu/*/X64/Firmware/Core/WsPostTestApp/OUTPUT/WsPostTestApp.efi; do
        [ -f "$app" ] && return 0
    done
    return 1
}

find_post_app() {
    local app
    for app in "$WS_ROOT"/Build/WSFirmwareQemu/*/X64/Firmware/Core/WSFirmwarePostApp/OUTPUT/WSFirmwarePostApp.efi; do
        [ -f "$app" ] && return 0
    done
    return 1
}

find_boot_menu_app() {
    local app
    for app in "$WS_ROOT"/Build/WSFirmwareQemu/*/X64/Firmware/Core/WSFirmwareBootMenuApp/OUTPUT/WSFirmwareBootMenuApp.efi; do
        [ -f "$app" ] && return 0
    done
    return 1
}

check "Firmware image (.fd) is generated" find_image
check "Unit test application is generated at its EDK II module output path" find_test_app
check "Standalone POST UEFI application is generated" find_post_app
check "Standalone UEFI boot menu application is generated" find_boot_menu_app

echo ""
echo "========================================"
echo "  Results: $PASSED PASSED, $FAILED FAILED"
echo "========================================"

if [ "$FAILED" -gt 0 ]; then
    exit 1
fi
exit 0
