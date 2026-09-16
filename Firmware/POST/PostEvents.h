/** @file
 *  POST Event Definitions for WS.firmware
 *
 *  Defines the event types generated during POST execution.
 *  Events decouple stages from presentation/logging.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#ifndef WS_POST_EVENTS_H_
#define WS_POST_EVENTS_H_

#include <Uefi.h>
#include "PostStage.h"
#include "PostResult.h"

///
/// POST Event types.
///
typedef enum {
  PostEventStarted           = 0x00,  ///< POST sequence started.
  PostEventStageStarted      = 0x01,  ///< A stage has begun execution.
  PostEventStageDetail       = 0x02,  ///< Detail information within a stage.
  PostEventStageCompleted    = 0x03,  ///< A stage has completed.
  PostEventWarning           = 0x04,  ///< A warning condition was detected.
  PostEventError             = 0x05,  ///< An error condition was detected.
  PostEventCompleted         = 0x06,  ///< POST sequence completed.
  PostEventPolicyEvaluated   = 0x07,  ///< Boot policy has been evaluated.
  PostEventHistorySaved      = 0x08,  ///< History log saved.
  PostEventModeChanged       = 0x09,  ///< POST mode has changed.
  PostEventCount             = 0x0A   ///< Sentinel.
} WS_POST_EVENT_TYPE;

///
/// Maximum detail message length.
///
#define WS_POST_EVENT_DETAIL_MAX  128

///
/// POST Event structure.
///
typedef struct {
  WS_POST_EVENT_TYPE  Type;
  WS_POST_STAGE       Stage;
  WS_POST_RESULT      Result;
  UINT8               PostCode;
  UINT64              TimestampUs;
  CHAR16              Detail[WS_POST_EVENT_DETAIL_MAX];
} WS_POST_EVENT;

///
/// Event callback function type.
///
typedef
VOID
(EFIAPI *WS_POST_EVENT_HANDLER)(
  IN CONST WS_POST_EVENT *Event
  );

/**
  Convert an event type to a human-readable string.

  @param[in] Type  The event type.

  @retval CONST CHAR16*  Name of the event type.
**/
CONST CHAR16 *
PostEventTypeName (
  IN WS_POST_EVENT_TYPE Type
  );

#endif /* WS_POST_EVENTS_H_ */
