/** @file
 *  POST Display Event Bridge
 *
 *  Connects the bounded POST event bus to the live firmware-style display.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>

#include "WsPostManager.h"
#include "PostEvents.h"
#include "PostDisplay.h"
#include "PostDisplayEvents.h"
#include "PostLogger.h"

/**
  Return a display-safe detail string for an event.

  Event details may be absent. Keep the event bridge defensive so malformed
  or incomplete diagnostic events do not pass a NULL value to the display.

  @param[in] Event  Event whose detail string should be retrieved.

  @return A non-NULL string suitable for display.
**/
STATIC
CONST CHAR16 *
PostDisplayEventGetDetail (
  IN CONST WS_POST_EVENT *Event
  )
{
  if ((Event == NULL) || (Event->Detail == NULL) || (Event->Detail[0] == L'\0')) {
    return L"No detail provided";
  }

  return Event->Detail;
}

/**
  Consume diagnostic events without changing the hardware execution path.

  Stage lifecycle events are already rendered by the manager. Detail,
  warning, and error events are routed into the live diagnostic area so
  event-producing stages do not need to know anything about the console.

  @param[in] Event  Event delivered by the POST event bus.
**/
VOID
EFIAPI
PostDisplayEventHandler (
  IN CONST WS_POST_EVENT *Event
  )
{
  CONST CHAR16 *Detail;
  CONST CHAR16 *StageName;
  CONST CHAR16 *ResultName;
  WS_POST_LOG_LEVEL Level;

  if (Event == NULL) {
    return;
  }

  PostDisplayRecordEvent (Event);

  Detail = PostDisplayEventGetDetail (Event);
  StageName = PostGetStageName (Event->Stage);
  ResultName = PostGetResultName (Event->Result);
  Level = PostLogLevelVerbose;
  if ((Event->Type == PostEventWarning) ||
      (Event->Type == PostEventError) ||
      (Event->Type == PostEventCompleted)) {
    Level = PostLogLevelNormal;
  } else if ((Event->Type == PostEventStarted) ||
             (Event->Type == PostEventStageStarted) ||
             (Event->Type == PostEventStageCompleted)) {
    Level = PostLogLevelDebug;
  }

  PostLoggerLog (
    Level,
    Event->PostCode,
    L"t=%Lu us event=%s stage=%s result=%s detail=%s",
    PostDisplayGetElapsedTimeUs (Event->TimestampUs),
    PostEventTypeName (Event->Type),
    StageName,
    ResultName,
    Detail
    );

  switch (Event->Type) {
    case PostEventStageDetail:
      PostDisplayDetail (L"EVENT", Detail);
      break;

    case PostEventWarning:
      PostDisplayDetail (L"WARNING", Detail);
      break;

    case PostEventError:
      PostDisplayDetail (L"ERROR", Detail);
      break;

    default:
      break;
  }
}

/**
  Register the display event bridge.

  Repeated registration is treated as success when the event bus reports
  that this handler is already registered.

  @retval EFI_SUCCESS         The handler is registered or was already registered.
  @retval EFI_INVALID_PARAMETER The event bus rejected the handler argument.
  @retval Other               The status returned by PostEventRegisterHandler().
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

  @retval EFI_SUCCESS The handler was unregistered.
  @retval Other       The status returned by PostEventUnregisterHandler().
**/
EFI_STATUS
EFIAPI
PostDisplayUnregisterEventHandler (
  VOID
  )
{
  return PostEventUnregisterHandler (PostDisplayEventHandler);
}
