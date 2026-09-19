/** @file
 *  POST Display Event Bridge
 *
 *  Connects the bounded POST event bus to the live firmware-style display.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/UefiLib.h>

#include "WsPostManager.h"
#include "PostEvents.h"
#include "PostDisplay.h"
#include "PostDisplayEvents.h"

/**
  Consume diagnostic events without changing the hardware execution path.

  Stage lifecycle events are already rendered by the manager. Detail,
  warning, and error events are routed into the live diagnostic area so
  event-producing stages do not need to know anything about the console.
**/
VOID
EFIAPI
PostDisplayEventHandler (
  IN CONST WS_POST_EVENT *Event
  )
{
  CONST CHAR16 *Label;

  if (Event == NULL) {
    return;
  }

  switch (Event->Type) {
    case PostEventStageDetail:
      PostDisplayDetail (L"EVENT", Event->Detail);
      break;

    case PostEventWarning:
      Label = L"WARNING";
      PostDisplayDetail (Label, Event->Detail);
      break;

    case PostEventError:
      Label = L"ERROR";
      PostDisplayDetail (Label, Event->Detail);
      break;

    default:
      break;
  }
}

/**
  Register the display event bridge.

  Registration is idempotent from the caller's perspective; an already
  registered handler is treated as success.
**/
EFI_STATUS
EFIAPI
PostDisplayRegisterEventHandler (
  VOID
  )
{
  EFI_STATUS Status;

  Status = PostEventRegisterHandler (PostDisplayEventHandler);
  if (Status == EFI_ALREADY_STARTED) {
    return EFI_SUCCESS;
  }

  return Status;
}

/**
  Unregister the display event bridge.
**/
EFI_STATUS
EFIAPI
PostDisplayUnregisterEventHandler (
  VOID
  )
{
  return PostEventUnregisterHandler (PostDisplayEventHandler);
}
