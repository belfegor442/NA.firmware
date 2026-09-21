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
#include <Library/BaseMemoryLib.h>

#include "WSFirmwareCore.h"
#include "../POST/WsPostManager.h"
#include "../POST/PostDiagnostic.h"
#include "../POST/PostDisplay.h"

STATIC WS_POST_MANAGER_CONTEXT  mFinalContext;
STATIC WS_POST_BOOT_POLICY      mFinalPolicy;
STATIC BOOLEAN                  mPostComplete = FALSE;
STATIC EFI_EVENT                mRefreshTimer = NULL;

STATIC
VOID
EFIAPI
CoreRedraw (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  if (!mPostComplete || gST->ConOut == NULL) {
    return;
  }

  gST->ConOut->ClearScreen (gST->ConOut);
  PostDisplayBanner ();
  PostDisplaySummary (&mFinalContext);
  Print (L"\n");
  Print (L"  Boot Policy : %s\n", mFinalPolicy.Action);
  Print (L"  Required    : %d/%d passed\n", mFinalPolicy.RequiredPassed, mFinalPolicy.RequiredTotal);
  Print (L"\n  Press any key to continue...\n");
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

  if (SystemTable == NULL || SystemTable->ConOut == NULL) {
    return EFI_NOT_READY;
  }

  PostMode = PostModeNormal;
  Status = PostDiagnosticSelectMode (PostModeNormal, &PostMode);
  if (EFI_ERROR (Status)) {
    PostMode = PostModeNormal;
  }

  Status = WsPostManagerInitializeMode (PostMode);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = WsPostManagerGetContext (&PostContext);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if (PostMode == PostModeDiagnostic) {
    Status = PostDiagnosticConsole (&PostContext);
    Status = WsPostManagerGetContext (&PostContext);
    if (EFI_ERROR (Status)) {
      return Status;
    }
  }

  PostBootPolicyEvaluate (&PostContext, &Policy);

  CopyMem (&mFinalContext, &PostContext, sizeof (mFinalContext));
  CopyMem (&mFinalPolicy, &Policy, sizeof (mFinalPolicy));
  mPostComplete = TRUE;

  Status = gBS->CreateEvent (
    EVT_TIMER | EVT_NOTIFY_SIGNAL,
    TPL_NOTIFY,
    CoreRedraw,
    NULL,
    &mRefreshTimer
    );
  if (!EFI_ERROR (Status)) {
    gBS->SetTimer (mRefreshTimer, TimerPeriodic, 2000000);
  }

  return EFI_SUCCESS;
}
