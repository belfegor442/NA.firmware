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
#include "../POST/PostDiagnostic.h"
#include "../POST/PostDiagnosticEngine.h"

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
  WS_POST_MODE             PostMode;
  UINTN                    BurnInPassed;
  UINTN                    BurnInFailed;

  if (SystemTable == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  CorePrintBanner ();

  PostMode = PostModeNormal;
  Status = PostDiagnosticSelectMode (PostModeNormal, &PostMode);
  if (EFI_ERROR (Status)) {
    PostMode = PostModeNormal;
  }

  Status = WsPostManagerInitializeMode (PostMode);
  if (EFI_ERROR (Status)) {
    Print (L"[CORE] ERROR: POST initialization failed: %r\n", Status);
    return Status;
  }

  Status = WsPostManagerGetContext (&PostContext);
  if (EFI_ERROR (Status)) {
    Print (L"[CORE] ERROR: Failed to retrieve POST context: %r\n", Status);
    return Status;
  }

  if (PostMode == PostModeDiagnostic) {
    Print (L"\n[DIAG] Starting 3-pass burn-in verification...\n");
    BurnInPassed = 0;
    BurnInFailed = 0;
    Status = PostDiagnosticBurnIn (
               PostModeDiagnostic,
               3,
               &BurnInPassed,
               &BurnInFailed
               );
    Print (L"[DIAG] Burn-in result: %u passed, %u failed\n",
      BurnInPassed,
      BurnInFailed);
    if (EFI_ERROR (Status)) {
      Print (L"[DIAG] Burn-in execution returned: %r\n", Status);
    }

    Status = WsPostManagerGetContext (&PostContext);
    if (EFI_ERROR (Status)) {
      Print (L"[CORE] ERROR: Failed to retrieve burn-in context: %r\n", Status);
      return Status;
    }

    Status = PostDiagnosticConsole (&PostContext);
    if (EFI_ERROR (Status)) {
      Print (L"[CORE] Diagnostic console exited with: %r\n", Status);
    }
  }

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
