/** @file
 *  WSFirmware Core DXE Driver
 *
 *  Main entry point for the WS.firmware DXE phase. Initializes the firmware
 *  core, executes the POST sequence via the Post Manager, and reports status.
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
  // Print banner
  //
  CorePrintBanner ();

  //
  // Verify SystemTable pointer
  //
  if (SystemTable == NULL) {
    Print (L"[CORE] ERROR: SystemTable is NULL.\n");
    return EFI_INVALID_PARAMETER;
  }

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
  // Report status
  //
  Print (L"[CORE] POST Overall Result: %s\n", PostGetResultName (PostContext.OverallResult));
  Print (L"[CORE] POST Stages Executed: %d\n\n", PostContext.StageCount);
  Print (L"[CORE] Firmware Core: %s\n", PostGetResultName (PostContext.OverallResult));
  Print (L"[CORE] System ready.\n\n");

  return EFI_SUCCESS;
}
