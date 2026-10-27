#!/bin/bash
# WS.firmware Boot Tests
#
# Validates that WS.firmware boots in QEMU and completes POST.
# Launches the firmware headless, captures serial/debug output, then checks
# that POST executed, produced real stage results and handed control to the
# boot manager. Mirrors Tests/test_boot.ps1.

set -uo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
WS_ROOT="$(dirname "$SCRIPT_DIR")"
BOOT_TIMEOUT="${WS_BOOT_TIMEOUT:-25}"
PASSED=0
FAILED=0
STATE_DIR="$WS_ROOT/Build/QemuState"
SERIAL_LOG="$STATE_DIR/test-serial.log"
DEBUG_LOG="$STATE_DIR/test-debugcon.log"

check() {
    local name="$1"; shift
    printf "  Testing: %s ... " "$name"
    if "$@" >/dev/null 2>&1; then
        echo "[PASS]"
        PASSED=$((PASSED + 1))
    else
        echo "[FAIL]"
        FAILED=$((FAILED + 1))
        return 1
    fi
}

find_image() {
    local fv="$WS_ROOT/Build/WSFirmwareQemu/DEBUG_${WS_TOOLCHAIN:-GCC}/FV"
    # Boot only the DEBUG image produced for this toolchain, never stale output.
    [ -s "$fv/OVMF_CODE.fd" ] || return 1
    [ -s "$fv/OVMF_VARS.fd" ] || return 1
    CODE_FD="$fv/OVMF_CODE.fd"
    VARS_FD="$fv/OVMF_VARS.fd"
    return 0
}

echo "========================================"
echo "  WS.firmware Boot Tests"
echo "========================================"
echo ""

CODE_FD=""
VARS_FD=""
have_image=1
have_qemu=1
check "Firmware image exists" find_image || have_image=0
check "QEMU is available" command -v qemu-system-x86_64 || have_qemu=0

if [ "$have_image" -eq 0 ] || [ "$have_qemu" -eq 0 ]; then
    echo ""
    echo "Cannot boot: firmware image or QEMU missing."
    echo "Run ./Scripts/build.sh first."
    exit 1
fi

mkdir -p "$STATE_DIR"
rm -f "$SERIAL_LOG" "$DEBUG_LOG"

boot_test() {
    "$WS_ROOT/Scripts/run.sh" \
        --headless \
        --timeout "$BOOT_TIMEOUT" \
        --serial-log "$SERIAL_LOG" \
        --debug-log "$DEBUG_LOG" >/dev/null 2>&1
}

check "QEMU boots firmware and POST completes" boot_test

summary_ok() {
    grep -qE "POST SEQUENCE( SUMMARY)?" "$SERIAL_LOG" 2>/dev/null
}
check "POST summary reported on console" summary_ok

stages_ok() {
    local stage
    for stage in "POST ENTRY" FIRMWARE CPU MEMORY PLATFORM PCI STORAGE DISPLAY INPUT USB NETWORK BOOT "POST COMPLETE"; do
        if ! grep -q "$stage" "$SERIAL_LOG" 2>/dev/null; then
            echo "      Missing stage: $stage" >&2
            return 1
        fi
    done
    return 0
}
check "POST ran all 13 stages" stages_ok

no_fail() {
    # Missing or empty output is not evidence of a successful POST.
    [ -s "$SERIAL_LOG" ] || return 1
    grep -qE "POST SEQUENCE( SUMMARY)?" "$SERIAL_LOG" || return 1
    ! grep -qE "OVERALL[[:space:]]+\[FAIL\]" "$SERIAL_LOG"
}
check "No POST stage reported an unexpected failure" no_fail

find_boot_menu_app() {
    local app="$WS_ROOT/Build/WSFirmwareQemu/DEBUG_${WS_TOOLCHAIN:-GCC}/X64/Firmware/Core/WSFirmwareBootMenuApp/OUTPUT/WSFirmwareBootMenuApp.efi"
    [ -s "$app" ] || return 1
    printf '%s\n' "$app"
}

BOOT_MENU_APP="$(find_boot_menu_app)" || BOOT_MENU_APP=""
if [ -n "$BOOT_MENU_APP" ]; then
    check "Standalone boot menu survives missing Windows option and runs diagnostics in QEMU" \
        python3 "$SCRIPT_DIR/test_boot_menu.py" \
        --qemu "$(command -v qemu-system-x86_64)" \
        --code "$CODE_FD" --vars "$VARS_FD" --app "$BOOT_MENU_APP"
else
    check "Standalone boot menu artifact exists for QEMU diagnostics" false
fi

echo ""
if [ -f "$SERIAL_LOG" ]; then
    echo "  Serial output tail:"
    tail -n 15 "$SERIAL_LOG" 2>/dev/null \
        | sed 's/\x1b\[[0-9;]*[A-Za-z]//g' \
        | sed 's/^/    /'
fi

echo ""
echo "========================================"
echo "  Results: $PASSED PASSED, $FAILED FAILED"
echo "========================================"

if [ "$FAILED" -gt 0 ]; then
    exit 1
fi
exit 0
