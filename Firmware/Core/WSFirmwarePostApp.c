/** @file
 *  North Assembly POST application.
 *
 *  This runs from BDS at TPL_APPLICATION, after console setup. It owns the
 *  interactive POST flow and returns control to the normal boot order.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>

#include "../POST/PostDiagnostic.h"
#include "../POST/PostDisplay.h"
#include "../POST/WsPostManager.h"
#include "../UI/UiInput.h"
#include "../UI/UiRenderer.h"
#include "../UI/UiSettings.h"

EFI_STATUS
EFIAPI
WSFirmwarePostAppEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS               Status;
  WS_POST_MANAGER_CONTEXT  PostContext;
  WS_POST_BOOT_POLICY      Policy;
  WS_POST_MODE             PostMode;
  WS_UI_SETTINGS           Settings;
  EFI_STATUS               SettingsLoadStatus;
  EFI_INPUT_KEY            Key;
  BOOLEAN                  ExitRequested;
  UINT64                   WaitStartUs;
  UINT64                   ElapsedUs;
  UINT64                   Remaining100Ns;
  UINT64                   Timeout100Ns;

  (VOID)ImageHandle;
  if (SystemTable == NULL ||
      SystemTable->BootServices == NULL ||
      SystemTable->ConIn == NULL) {
    DEBUG ((DEBUG_ERROR, "[NA] POST application has no active keyboard input\n"));
    return EFI_ABORTED;
  }

  Status = UiRendererInitialize ();
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "[NA] POST application has no active GOP framebuffer\n"));
    return EFI_ABORTED;
  }
  SettingsLoadStatus = UiSettingsLoad (&Settings);
  if (EFI_ERROR (SettingsLoadStatus) && SettingsLoadStatus != EFI_NOT_FOUND) {
    DEBUG ((DEBUG_WARN, "[NA] Firmware settings unavailable: %r\n", SettingsLoadStatus));
  }

  PostMode = (WS_POST_MODE)Settings.DefaultPostMode;
  Status = PostDiagnosticSelectMode (PostMode, &PostMode);
  if (EFI_ERROR (Status)) {
    PostMode = PostModeNormal;
  }

  Status = WsPostManagerInitializeMode (PostMode);
  if (EFI_ERROR (Status)) {
    UiRenderPrintf (L"\n  POST initialization failed: %r\n", Status);
    DEBUG ((DEBUG_ERROR, "[NA] POST initialization failed: %r\n", Status));
    return EFI_ABORTED;
  }

  Status = WsPostManagerGetContext (&PostContext);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "[NA] POST context unavailable: %r\n", Status));
    return EFI_ABORTED;
  }

  PostBootPolicyEvaluate (&PostContext, &Policy);
  PostDisplaySummary (&PostContext);

  Timeout100Ns = Policy.ShouldHalt
                   ? 0
                   : (UINT64)Settings.ContinueSeconds * 10000000ULL;
  WaitStartUs = PostGetTimeUs ();
  for (;;) {
    Remaining100Ns = Timeout100Ns;
    if (Timeout100Ns != 0) {
      ElapsedUs = PostGetTimeUs () - WaitStartUs;
      if (ElapsedUs >= Timeout100Ns / 10) {
        break;
      }
      Remaining100Ns = Timeout100Ns - (ElapsedUs * 10);
    }

    Status = UiInputWaitKeyTimeout (&Key, Remaining100Ns);
    if (Status == EFI_TIMEOUT) {
      break;
    }
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_WARN, "[NA] POST dashboard input failed: %r\n", Status));
      break;
    }
    if (Policy.ShouldHalt) {
      DEBUG ((DEBUG_WARN, "[NA] Operator continued after a required stage failure\n"));
    }

    Status = PostDisplayDashboardHandleKey (&Key, &ExitRequested);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_WARN, "[NA] POST dashboard key handler failed: %r\n", Status));
      return Status;
    }
    if (ExitRequested) {
      break;
    }
  }

  // Returning normally lets BDS continue with the configured boot order.
  UiRenderPrintf (L"\n[WS] WS_BOOT_HANDOFF\n");
  DEBUG ((DEBUG_INFO, "[NA] POST handoff to BDS\n"));
  return EFI_SUCCESS;
}
