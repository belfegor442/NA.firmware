#!/bin/bash
# WS.firmware Build Validation Tests for Linux

set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
WS_FIRMWARE_ROOT="$(dirname "$SCRIPT_DIR")"
EDK2_ROOT="$(dirname "$WS_FIRMWARE_ROOT")/edk2"
PASSED=0
FAILED=0
BLOCKED=0

test_check() {
    local name="$1"
    local result="$2"
    printf "  Testing: %s ... " "$name"
    if [ "$result" = "0" ]; then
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

# Test configurations exist
if [ -f "$WS_FIRMWARE_ROOT/Platform/QEMU/WSFirmwareQemu.dsc" ]; then
    test_check "DSC configuration exists" 0
else
    test_check "DSC configuration exists" 1
fi

if [ -f "$WS_FIRMWARE_ROOT/Platform/QEMU/WSFirmwareQemu.fdf" ]; then
    test_check "FDF configuration exists" 0
else
    test_check "FDF configuration exists" 1
fi

if [ -f "$WS_FIRMWARE_ROOT/Firmware/WSFirmwarePkg.dec" ]; then
    test_check "DEC package exists" 0
else
    test_check "DEC package exists" 1
fi

if [ -f "$WS_FIRMWARE_ROOT/Firmware/Core/WSFirmwareCore.inf" ]; then
    test_check "Core module INF exists" 0
else
    test_check "Core module INF exists" 1
fi

if [ -f "$WS_FIRMWARE_ROOT/Firmware/Core/WSFirmwareCore.c" ]; then
    test_check "Core source file exists" 0
else
    test_check "Core source file exists" 1
fi

if [ -f "$WS_FIRMWARE_ROOT/Firmware/POST/WsPostManager.c" ]; then
    test_check "POST source file exists" 0
else
    test_check "POST source file exists" 1
fi

if [ -d "$EDK2_ROOT" ]; then
    test_check "EDK II is cloned" 0
else
    test_check "EDK II is cloned" 1
fi

if command -v qemu-system-x86_64 >/dev/null 2>&1; then
    test_check "QEMU is available" 0
else
    test_check "QEMU is available" 1
fi

echo ""
echo "========================================"
echo "  Results: $PASSED PASSED, $FAILED FAILED, $BLOCKED BLOCKED"
echo "========================================"

[ "$FAILED" -eq 0 ]
