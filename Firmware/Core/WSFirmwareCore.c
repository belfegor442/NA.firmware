/** @file
 *  WSFirmware Core DXE Driver
 *
 *  Main entry point for the WS.firmware DXE phase. Initializes the firmware
 *  core, executes the POST sequence via the Post Manager, and reports status.
 *
 *  This is a DXE-phase driver. It does NOT perform SEC/PEI hardware
 *  initialization (memory training, CPU init, etc.).
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/PrintLib.h>

#include "WSFirmwareCore.h"
#include "../POST/WsPostManager.h"

/**
  Print the WS.firmware startup banner.
**/
STATIC
VOID
CorePrintBanner (
  VOID
  )
{
  Print (L"\n");
  Print (L"  ========================================\n");
  Print (L"  WS.firmware  v%d.%d.%d\n",
    WS_FIRMWARE_VERSION_MAJOR,
    WS_FIRMWARE_VERSION_MINOR,
    WS_FIRMWARE_VERSION_PATCH);
  Print (L"  Platform: %a\n", WS_FIRMWARE_PLATFORM);
  Print (L"  DXE Phase\n");
  Print (L"  ========================================\n\n");
}

/**
  Map a POST overall result to an EFI_STATUS.

  Policy:
    PostResultPass         -> EFI_SUCCESS
    PostResultNotPerformed -> EFI_SUCCESS (no checks to fail)
    PostResultSkipped      -> EFI_SUCCESS (intentionally not run)
    PostResultWarning      -> EFI_SUCCESS (degraded but functional)
    PostResultUnavailable  -> EFI_SUCCESS (expected in QEMU environment)
    PostResultError        -> EFI_DEVICE_ERROR

  @param[in] OverallResult  The POST overall result.

  @retval EFI_STATUS  Mapped status.
**/
STATIC
EFI_STATUS
CoreMapPostResultToStatus (
  IN WS_POST_RESULT  OverallResult
  )
{
  switch (OverallResult) {
    case PostResultPass:
    case PostResultNotPerformed:
    case PostResultSkipped:
    case PostResultWarning:
    case PostResultUnavailable:
      return EFI_SUCCESS;

    case PostResultError:
      return EFI_DEVICE_ERROR;

    default:
      return EFI_DEVICE_ERROR;
  }
}

/**
  The entry point for the WSFirmware Core DXE driver.

  @param[in] ImageHandle  The firmware allocated handle for the UEFI image.
  @param[in] SystemTable  A pointer to the EFI System Table.

  @retval EFI_SUCCESS     The entry point was executed successfully.
  @retval other           Some error occurred when executing this entry point.
**/
EFI_STATUS
EFIAPI
WSFirmwareCoreEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS               Status;
  WS_POST_MANAGER_CONTEXT  PostContext;

  //
  // Validate SystemTable pointer before using any services
  //
  if (SystemTable == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  //
  // Print banner
  //
  CorePrintBanner ();

  //
  // Initialize POST Manager
  //
  Print (L"[CORE] Initializing POST Manager...\n");
  Status = WsPostManagerInitialize ();
  if (EFI_ERROR (Status)) {
    Print (L"[CORE] ERROR: POST initialization failed: %r\n", Status);
    return Status;
  }

  //
  // Retrieve POST results
  //
  Status = WsPostManagerGetContext (&PostContext);
  if (EFI_ERROR (Status)) {
    Print (L"[CORE] ERROR: Failed to retrieve POST context: %r\n", Status);
    return Status;
  }

  //
  // Report status -- POST result influences the final EFI_STATUS
  //
  Print (L"[CORE] POST Overall Result: %s\n", PostGetResultName (PostContext.OverallResult));
  Print (L"[CORE] POST Stages Executed: %d\n", PostContext.StageCount);

  Status = CoreMapPostResultToStatus (PostContext.OverallResult);

  if (EFI_ERROR (Status)) {
    Print (L"[CORE] Firmware Core: FAIL (%r)\n", Status);
  } else {
    Print (L"[CORE] Firmware Core: %s\n", PostGetResultName (PostContext.OverallResult));
  }

  Print (L"[CORE] System ready.\n\n");

  return Status;
}
