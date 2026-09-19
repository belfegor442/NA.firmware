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
[ -f "$WS_FIRMWARE_ROOT/Platform/QEMU/WSFirmwareQemu.dsc" ]
test_check "DSC configuration exists" $?

[ -f "$WS_FIRMWARE_ROOT/Platform/QEMU/WSFirmwareQemu.fdf" ]
test_check "FDF configuration exists" $?

[ -f "$WS_FIRMWARE_ROOT/Firmware/WSFirmwarePkg.dec" ]
test_check "DEC package exists" $?

[ -f "$WS_FIRMWARE_ROOT/Firmware/Core/WSFirmwareCore.inf" ]
test_check "Core module INF exists" $?

[ -f "$WS_FIRMWARE_ROOT/Firmware/Core/WSFirmwareCore.c" ]
test_check "Core source file exists" $?

[ -f "$WS_FIRMWARE_ROOT/Firmware/POST/WsPostManager.c" ]
test_check "POST source file exists" $?

[ -d "$EDK2_ROOT" ]
test_check "EDK II is cloned" $?

command -v qemu-system-x86_64 >/dev/null 2>&1
test_check "QEMU is available" $?

echo ""
echo "========================================"
echo "  Results: $PASSED PASSED, $FAILED FAILED, $BLOCKED BLOCKED"
echo "========================================"

[ "$FAILED" -eq 0 ]
