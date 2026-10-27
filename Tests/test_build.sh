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

# Source-level regression checks run even before EDK II is installed. These
# checks are intentionally read-only and make safety contracts explicit.
check "Build target is validated" grep -Fq 'DEBUG|RELEASE|NOOPT' "$WS_ROOT/Scripts/build.sh"
check "Build worker count is validated" grep -Fq 'WS_BUILD_JOBS must be a positive integer' "$WS_ROOT/Scripts/build.sh"
check "Standalone build worker count is validated" grep -Fq 'WS_BUILD_JOBS must be a positive integer' "$WS_ROOT/Scripts/build-app.sh"
check "Build script uses strict error handling" grep -Fq 'set -euo pipefail' "$WS_ROOT/Scripts/build.sh"
check "Standalone build uses strict error handling" grep -Fq 'set -euo pipefail' "$WS_ROOT/Scripts/build-app.sh"
check "Standalone build validates DOS header" grep -Fq 'b"MZ"' "$WS_ROOT/Scripts/build-app.sh"
check "Standalone build validates PE signature" grep -Fq 'b"PE\0\0"' "$WS_ROOT/Scripts/build-app.sh"
check "Standalone build validates x64 machine" grep -Fq 'machine != 0x8664' "$WS_ROOT/Scripts/build-app.sh"
check "Standalone build validates PE32+" grep -Fq 'magic != 0x20B' "$WS_ROOT/Scripts/build-app.sh"
check "Standalone build validates EFI application subsystem" grep -Fq 'subsystem != 10' "$WS_ROOT/Scripts/build-app.sh"
check "Standalone build rejects empty artifacts" grep -Fq '[ ! -s "$APP_PATH" ]' "$WS_ROOT/Scripts/build-app.sh"
check "Build script checks firmware output" grep -Fq 'Build completed without producing a firmware image' "$WS_ROOT/Scripts/build.sh"
check "Full build requires nonempty OVMF_CODE" grep -Fq '[ ! -s "$CODE_FD" ]' "$WS_ROOT/Scripts/build.sh"
check "Full build requires nonempty OVMF_VARS" grep -Fq '[ ! -s "$VARS_FD" ]' "$WS_ROOT/Scripts/build.sh"
check "Full build validates UEFI application architecture" grep -Fq 'machine != 0x8664' "$WS_ROOT/Scripts/build.sh"
check "Full build validates PE32+ application format" grep -Fq 'magic != 0x20B' "$WS_ROOT/Scripts/build.sh"
check "Full build validates EFI application subsystem" grep -Fq 'subsystem != 10' "$WS_ROOT/Scripts/build.sh"
check "Build summary reports the actual CODE firmware path" grep -Fq 'echo "Firmware code image: $CODE_FD"' "$WS_ROOT/Scripts/build.sh"
check "Build summary reports the actual VARS firmware path" grep -Fq 'echo "Firmware variable image: $VARS_FD"' "$WS_ROOT/Scripts/build.sh"
check "Build tests select exact DEBUG firmware output" grep -Fq 'Build/WSFirmwareQemu/DEBUG_${TOOLCHAIN}/FV' "$WS_ROOT/Tests/test_build.sh"
check "Boot tests select exact DEBUG firmware output" grep -Fq 'Build/WSFirmwareQemu/DEBUG_${WS_TOOLCHAIN:-GCC}/FV' "$WS_ROOT/Tests/test_boot.sh"
check "Boot tests require a nonempty serial log" grep -Fq '[ -s "$SERIAL_LOG" ]' "$WS_ROOT/Tests/test_boot.sh"
check "Boot tests require a POST summary before passing no-fail check" grep -Fq 'grep -qE "POST SEQUENCE( SUMMARY)?" "$SERIAL_LOG"' "$WS_ROOT/Tests/test_boot.sh"
check "Boot tests fail when the boot menu artifact is missing" grep -Fq 'Standalone boot menu artifact exists for QEMU diagnostics' "$WS_ROOT/Tests/test_boot.sh"
check "NVMe telemetry validates output pointers" grep -Fq 'MinimumTemperatureC == NULL' "$WS_ROOT/Firmware/POST/PostNvmeTelemetry.c"
check "NVMe telemetry checks Boot Services" grep -Fq 'gBS == NULL' "$WS_ROOT/Firmware/POST/PostNvmeTelemetry.c"
check "NVMe telemetry checks handle enumeration" grep -Fq 'LocateHandleBuffer' "$WS_ROOT/Firmware/POST/PostNvmeTelemetry.c"
check "NVMe telemetry checks protocol methods" grep -Fq 'PassThru->PassThru == NULL' "$WS_ROOT/Firmware/POST/PostNvmeTelemetry.c"
check "NVMe telemetry validates DMA alignment" grep -Fq '(Alignment & (Alignment - 1)) != 0' "$WS_ROOT/Firmware/POST/PostNvmeTelemetry.c"
check "NVMe telemetry guards alignment overflow" grep -Fq 'MAX_UINTN - sizeof (*SmartLog)' "$WS_ROOT/Firmware/POST/PostNvmeTelemetry.c"
check "NVMe telemetry frees allocated log buffer" grep -Fq 'gBS->FreePool (Allocation)' "$WS_ROOT/Firmware/POST/PostNvmeTelemetry.c"
check "NVMe telemetry uses SMART health log page" grep -Fq 'GetLogPage.Lid = LID_SMART_INFO' "$WS_ROOT/Firmware/POST/PostNvmeTelemetry.c"
check "NVMe telemetry reads composite temperature" grep -Fq 'SmartLog->CompositeTemp' "$WS_ROOT/Firmware/POST/PostNvmeTelemetry.c"
check "NVMe telemetry rejects unavailable temperature values" grep -Fq 'TemperatureKelvin == MAX_UINT16' "$WS_ROOT/Firmware/POST/PostNvmeTelemetry.c"
check "NVMe telemetry exposes cached result" grep -Fq 'PostNvmeTelemetryGetLastResult' "$WS_ROOT/Firmware/POST/PostNvmeTelemetry.c"
check "NVMe telemetry exposes explicit reset" grep -Fq 'PostNvmeTelemetryReset' "$WS_ROOT/Firmware/POST/PostNvmeTelemetry.c"
check "POST logger has a bounded entry count" grep -Fq 'WS_POST_LOG_MAX_ENTRIES  64' "$WS_ROOT/Firmware/POST/PostLogger.h"
check "POST logger has a bounded message length" grep -Fq 'WS_POST_LOG_MESSAGE_MAX  128' "$WS_ROOT/Firmware/POST/PostLogger.h"
check "POST logger does not advertise unimplemented serial as ALL" grep -Fq 'WS_LOG_DEST_DEBUG   |' "$WS_ROOT/Firmware/POST/PostLogger.h"
check "POST display uses compact mode on narrow consoles" grep -Fq 'mScreenCols < 100 || mScreenRows < 30' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "POST display includes platform telemetry in compact mode" grep -Fq 'PLATFORM  %s' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "POST display includes CPU telemetry in compact mode" grep -Fq 'CPU       %s' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "POST display includes GPU PCI identity in compact mode" grep -Fq 'GPU PCI   %s' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "POST display includes firmware identity in compact mode" grep -Fq 'FIRMWARE  %s %s' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "POST display includes memory map status" grep -Fq 'MEMORY MAP  %r' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "POST display includes boot order telemetry" grep -Fq 'BOOT ORDER  %s' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "POST display reserves a footer" grep -Fq 'F2 DIAGNOSTICS   F3 DETAILS   ESC EXIT' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "POST startup has multiple named animation phases" grep -Fq 'L"READY TO START POST"' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "POST startup animation has bounded frame count" grep -Fq 'Frame < 20' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "POST startup sweep uses bounded-width character rendering" grep -Fq "UiRenderRepeatChar (L'#', SweepWidth)" "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "POST startup labels animation as interface-only progress" grep -Fq 'not a measurement of hardware' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "Dashboard animates the active POST stage" grep -Fq 'L"%c %-12s CHECKING"' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "Dashboard active-stage animation uses live state" grep -Fq 'mPostLive && mCurrentStage == (INT32)StageIndex' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "Compact dashboard renders a progress bar" grep -Fq 'UiRenderDrawProgressBar (' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "Compact dashboard progress is based on completed stages" grep -Fq 'CompletedStages = Context->Stats.StagesExecuted' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "Compact dashboard progress percentage is bounded" grep -Fq '(CompletedStages >= TotalStages)' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "Compact dashboard progress animation uses activity frame" grep -Fq 'L"%c  POST PROGRESS  %u%%"' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "Compact dashboard animates the active stage" grep -Fq 'L"  %02u  %c %-18s  CHECKING"' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "Compact stage animation checks the live stage identity" grep -Fq 'mCurrentStage == (INT32)Context->Stages[Index].Stage' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "Compact live refresh avoids wide-layout redraw" grep -Fq 'Compact mode uses a different row map' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "Compact live refresh redraws progress in place" grep -Fq 'PostDisplayFillRow (3, ProgressColumn' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "Compact active-check row is reserved from stage list" grep -Fq 'mScreenRows - 16' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "POST progress label includes completed-stage counts" grep -Fq 'L"%c  POST PROGRESS  %u%%  |  %u/%u STAGES"' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "POST progress label uses a separate row from the bar" grep -Fq 'PostDisplayFillRow (4, 0, mScreenCols - 1, WS_COLOR_NORMAL)' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "POST activity sweep is bounded by available width" grep -Fq 'ProgressWidth - SweepWidth + 1' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "POST activity sweep uses renderer cursor bounds" grep -Fq 'UiRenderSetCursor (ProgressColumn + SweepOffset, 5)' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "POST progress sweep uses existing renderer API" grep -Fq "UiRenderRepeatChar (L'=', SweepWidth)" "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "POST display reports visible stage count in debug output" grep -Fq 'visible-stages=%u' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "Boot menu INF declares UEFI application module type" grep -Fq 'MODULE_TYPE                    = UEFI_APPLICATION' "$WS_ROOT/Firmware/Core/WSFirmwareBootMenuApp.inf"
check "Boot menu INF includes NVMe telemetry source" grep -Fq '../POST/PostNvmeTelemetry.c' "$WS_ROOT/Firmware/Core/WSFirmwareBootMenuApp.inf"
check "Boot menu INF includes POST display source" grep -Fq '../POST/PostDisplay.c' "$WS_ROOT/Firmware/Core/WSFirmwareBootMenuApp.inf"
check "Boot menu INF declares NVMe passthrough protocol" grep -Fq 'gEfiNvmExpressPassThruProtocolGuid' "$WS_ROOT/Firmware/Core/WSFirmwareBootMenuApp.inf"
check "POST stages compatibility header has include guard" grep -Fq 'WS_POST_STAGES_H_' "$WS_ROOT/Firmware/POST/PostStages.h"
check "POST event log clamps corrupted ring-buffer count" grep -Fq 'if (Count > WS_UI_EVENT_CAPACITY)' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "POST event log prevents dropped-counter underflow" grep -Fq '(mDashboardEventTotal >= Count)' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "POST event log bounds count before ring-buffer indexing" grep -Fq 'Count = WS_UI_EVENT_CAPACITY;' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "Interactive POST log clamps count before filtering" grep -Fq 'if (Count > WS_UI_EVENT_CAPACITY)' "$WS_ROOT/Firmware/POST/PostDisplay.c"
check "Interactive POST log keeps ring iteration bounded" grep -Fq 'Count = WS_UI_EVENT_CAPACITY;' "$WS_ROOT/Firmware/POST/PostDisplay.c"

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
    local fv="$WS_ROOT/Build/WSFirmwareQemu/DEBUG_${TOOLCHAIN}/FV"
    # Only accept artifacts from the exact DEBUG build this test just ran;
    # stale RELEASE/NOOPT output must never make a failed build look healthy.
    [ -s "$fv/OVMF_CODE.fd" ] && [ -s "$fv/OVMF_VARS.fd" ]
}

find_test_app() {
    local app="$WS_ROOT/Build/WSFirmwareQemu/DEBUG_${TOOLCHAIN}/X64/Firmware/Core/WsPostTestApp/OUTPUT/WsPostTestApp.efi"
    [ -s "$app" ]
}

find_post_app() {
    local app="$WS_ROOT/Build/WSFirmwareQemu/DEBUG_${TOOLCHAIN}/X64/Firmware/Core/WSFirmwarePostApp/OUTPUT/WSFirmwarePostApp.efi"
    [ -s "$app" ]
}

find_boot_menu_app() {
    local app="$WS_ROOT/Build/WSFirmwareQemu/DEBUG_${TOOLCHAIN}/X64/Firmware/Core/WSFirmwareBootMenuApp/OUTPUT/WSFirmwareBootMenuApp.efi"
    [ -s "$app" ]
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
