/** @file
 *  POST Event System Implementation
 *
 *  Generates events during POST execution. Events decouple stages
 *  from presentation and logging systems.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/PrintLib.h>

#include "PostEvents.h"

/**
  Convert an event type to a human-readable string.

  @param[in] Type  The event type.

  @retval CONST CHAR16*  Name of the event type.
**/
CONST CHAR16 *
PostEventTypeName (
  IN WS_POST_EVENT_TYPE Type
  )
{
  switch (Type) {
    case PostEventStarted:         return L"POST_STARTED";
    case PostEventStageStarted:    return L"STAGE_STARTED";
    case PostEventStageDetail:     return L"STAGE_DETAIL";
    case PostEventStageCompleted:  return L"STAGE_COMPLETED";
    case PostEventWarning:         return L"WARNING";
    case PostEventError:           return L"ERROR";
    case PostEventCompleted:       return L"POST_COMPLETED";
    case PostEventPolicyEvaluated: return L"POLICY_EVALUATED";
    case PostEventHistorySaved:    return L"HISTORY_SAVED";
    case PostEventModeChanged:     return L"MODE_CHANGED";
    default:                       return L"UNKNOWN";
  }
}
