#!/bin/bash
# WS.firmware Boot Validation Tests for Linux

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
echo "  WS.firmware Boot Tests"
echo "========================================"
echo ""

# Test 1: Firmware image exists
FD_FILE=$(find "$EDK2_ROOT/Build/WSFirmwareQemu" -name "WSFirmwareQemu*.fd" -type f 2>/dev/null | head -1)
if [ -n "$FD_FILE" ]; then
    test_check "Firmware image exists" 0
else
    test_check "Firmware image exists" 1
fi

# Test 2: QEMU is available
if command -v qemu-system-x86_64 >/dev/null 2>&1; then
    test_check "QEMU is available" 0
else
    test_check "QEMU is available" 1
fi

# Test 3: QEMU boots
if [ -n "$FD_FILE" ]; then
    LOG_FILE=$(mktemp)
    timeout 10 qemu-system-x86_64 \
        -bios "$FD_FILE" \
        -machine q35 \
        -m 256M \
        -cpu qemu64 \
        -nographic \
        -serial "file:$LOG_FILE" \
        -no-reboot 2>/dev/null || true

    [ -s "$LOG_FILE" ]
    test_check "QEMU boots firmware" $?

    if [ -s "$LOG_FILE" ]; then
        echo "  Serial output:"
        head -20 "$LOG_FILE" | sed 's/^/    /'
    fi
    rm -f "$LOG_FILE"
else
    echo "  [BLOCKED] No firmware image to test"
    BLOCKED=$((BLOCKED + 1))
fi

echo ""
echo "========================================"
echo "  Results: $PASSED PASSED, $FAILED FAILED, $BLOCKED BLOCKED"
echo "========================================"

[ "$FAILED" -eq 0 ]
