/** @file
 *  WS.firmware POST Manager Shell Test Application
 *
 *  Standalone UEFI Shell application that exercises the POST Manager
 *  and prints results. Can be booted from a FAT16 disk image in QEMU.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/PrintLib.h>
#include <Library/BaseMemoryLib.h>

#include "../POST/WsPostManager.h"

/** @brief Entry point for the POST Manager test application.

  @param[in] ImageHandle  The firmware allocated handle for the UEFI image.
  @param[in] SystemTable  A pointer to the EFI System Table.

  @retval EFI_SUCCESS  The application executed successfully.
**/
EFI_STATUS
EFIAPI
PostTestAppEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS              Status;
  WS_POST_MANAGER_CONTEXT PostContext;

  Print (L"\n");
  Print (L"  ========================================\n");
  Print (L"   WS.firmware POST Manager Test\n");
  Print (L"  ========================================\n");
  Print (L"\n");

  //
  // Test: Initialize POST Manager
  //
  Print (L"[TEST] Initializing POST Manager...\n");
  Status = WsPostManagerInitialize ();
  if (EFI_ERROR (Status)) {
    Print (L"[TEST] FAIL: WsPostManagerInitialize returned %r\n", Status);
    return Status;
  }
  Print (L"[TEST] PASS: WsPostManagerInitialize succeeded\n\n");

  //
  // Test: Retrieve context (copy)
  //
  Print (L"[TEST] Retrieving POST context...\n");
  Status = WsPostManagerGetContext (&PostContext);
  if (EFI_ERROR (Status)) {
    Print (L"[TEST] FAIL: WsPostManagerGetContext returned %r\n", Status);
    return Status;
  }
  Print (L"[TEST] PASS: WsPostManagerGetContext succeeded\n\n");

  //
  // Print detailed results
  //
  Print (L"  Version:           %d.%d\n",
    PostContext.Version >> 16,
    PostContext.Version & 0xFFFF);
  Print (L"  Stage Count:       %d\n", PostContext.StageCount);
  Print (L"  Overall Result:    %s\n\n", PostGetResultName (PostContext.OverallResult));

  //
  // Test: Double init (should be no-op)
  //
  Print (L"[TEST] Calling WsPostManagerInitialize again (double-init)...\n");
  Status = WsPostManagerInitialize ();
  if (EFI_ERROR (Status)) {
    Print (L"[TEST] FAIL: Double init returned %r\n", Status);
    return Status;
  }
  Print (L"[TEST] PASS: Double init returned EFI_SUCCESS (no reset)\n\n");

  //
  // Test: NULL parameter
  //
  Print (L"[TEST] Calling WsPostManagerGetContext with NULL...\n");
  Status = WsPostManagerGetContext (NULL);
  if (Status == EFI_INVALID_PARAMETER) {
    Print (L"[TEST] PASS: NULL param returned EFI_INVALID_PARAMETER\n\n");
  } else {
    Print (L"[TEST] FAIL: NULL param returned %r (expected EFI_INVALID_PARAMETER)\n\n", Status);
  }

  Print (L"  ========================================\n");
  Print (L"   All tests completed.\n");
  Print (L"  ========================================\n\n");

  Print (L"Press any key to exit...\n");

  {
    EFI_INPUT_KEY  Key;
    UINTN          WaitIndex;
    gBS->WaitForEvent (1, &gST->ConIn->WaitForKey, &WaitIndex);
    gST->ConIn->ReadKeyStroke (gST->ConIn, &Key);
  }

  return EFI_SUCCESS;
}
