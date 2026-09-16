/** @file
 *  WSFirmware Core DXE Driver
 *
 *  Main entry point for the WS.firmware DXE phase. Executes the POST
 *  sequence and applies boot policy based on results.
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

  Executes POST, retrieves results, applies boot policy,
  and returns the appropriate EFI_STATUS.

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
  WS_POST_BOOT_POLICY      Policy;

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
  // Apply boot policy (separate from diagnostic result)
  //
  PostBootPolicyEvaluate (&PostContext, &Policy);

  Print (L"[CORE] Boot Policy: %s\n", Policy.Action);
  Print (L"[CORE] Required: %d/%d passed\n", Policy.RequiredPassed, Policy.RequiredTotal);

  if (Policy.ShouldHalt) {
    Print (L"[CORE] HALT: Critical POST error. System halted.\n");
  } else {
    Print (L"[CORE] System ready.\n");
  }

  Print (L"\n");

  return Policy.OverallStatus;
}
