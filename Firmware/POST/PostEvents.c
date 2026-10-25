/** @file
 *  POST Event System Implementation
 *
 *  Provides a small bounded event bus for POST consumers.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>

#include "PostEvents.h"

STATIC WS_POST_EVENT_HANDLER mHandlers[WS_POST_EVENT_MAX_HANDLERS];
STATIC UINTN mHandlerCount = 0;

CONST CHAR16 *
PostEventTypeName (
  IN WS_POST_EVENT_TYPE Type
  )
{
  switch (Type) {
    case PostEventStarted:
      return L"POST_STARTED";

    case PostEventStageStarted:
      return L"STAGE_STARTED";

    case PostEventStageDetail:
      return L"STAGE_DETAIL";

    case PostEventStageCompleted:
      return L"STAGE_COMPLETED";

    case PostEventWarning:
      return L"WARNING";

    case PostEventError:
      return L"ERROR";

    case PostEventCompleted:
      return L"POST_COMPLETED";

    case PostEventPolicyEvaluated:
      return L"POLICY_EVALUATED";

    case PostEventHistorySaved:
      return L"HISTORY_SAVED";

    case PostEventModeChanged:
      return L"MODE_CHANGED";

    default:
      return L"UNKNOWN";
  }
}

EFI_STATUS
EFIAPI
PostEventRegisterHandler (
  IN WS_POST_EVENT_HANDLER Handler
  )
{
  UINTN Index;

  if (Handler == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (WS_POST_EVENT_MAX_HANDLERS == 0) {
    return EFI_OUT_OF_RESOURCES;
  }

  for (Index = 0; Index < mHandlerCount; Index++) {
    if (mHandlers[Index] == Handler) {
      return EFI_ALREADY_STARTED;
    }
  }

  if (mHandlerCount >= WS_POST_EVENT_MAX_HANDLERS) {
    return EFI_OUT_OF_RESOURCES;
  }

  mHandlers[mHandlerCount] = Handler;
  mHandlerCount++;

  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
PostEventUnregisterHandler (
  IN WS_POST_EVENT_HANDLER Handler
  )
{
  UINTN Index;

  if (Handler == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  for (Index = 0; Index < mHandlerCount; Index++) {
    if (mHandlers[Index] == Handler) {
      if (Index + 1 < mHandlerCount) {
        CopyMem (
          &mHandlers[Index],
          &mHandlers[Index + 1],
          (mHandlerCount - Index - 1) * sizeof (mHandlers[0])
          );
      }

      mHandlerCount--;
      mHandlers[mHandlerCount] = NULL;

      return EFI_SUCCESS;
    }
  }

  return EFI_NOT_FOUND;
}

EFI_STATUS
EFIAPI
PostEventEmit (
  IN CONST WS_POST_EVENT *Event
  )
{
  WS_POST_EVENT_HANDLER Snapshot[WS_POST_EVENT_MAX_HANDLERS];
  UINTN Index;
  UINTN Count;

  if ((Event == NULL) ||
      ((INT32)Event->Type < 0) ||
      (Event->Type >= PostEventCount))
  {
    return EFI_INVALID_PARAMETER;
  }

  /*
   * Snapshot the handler list so callbacks can register or unregister
   * handlers without changing the current dispatch iteration.
   */
  Count = mHandlerCount;
  if (Count > WS_POST_EVENT_MAX_HANDLERS) {
    Count = WS_POST_EVENT_MAX_HANDLERS;
  }

  if (Count > 0) {
    CopyMem (
      Snapshot,
      mHandlers,
      Count * sizeof (Snapshot[0])
      );
  }

  for (Index = 0; Index < Count; Index++) {
    if (Snapshot[Index] != NULL) {
      Snapshot[Index] (Event);
    }
  }

  return EFI_SUCCESS;
}

VOID
EFIAPI
PostEventResetHandlers (
  VOID
  )
{
  ZeroMem (mHandlers, sizeof (mHandlers));
  mHandlerCount = 0;
}