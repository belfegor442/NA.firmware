/** @file
 *  POST Event Definitions for WS.firmware
 *
 *  Defines the event types and dispatch interface used during POST execution.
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
  PostEventStarted         = 0x00,
  PostEventStageStarted    = 0x01,
  PostEventStageDetail     = 0x02,
  PostEventStageCompleted  = 0x03,
  PostEventWarning         = 0x04,
  PostEventError           = 0x05,
  PostEventCompleted       = 0x06,
  PostEventPolicyEvaluated = 0x07,
  PostEventHistorySaved    = 0x08,
  PostEventModeChanged     = 0x09,
  PostEventCount           = 0x0A
} WS_POST_EVENT_TYPE;

#define WS_POST_EVENT_DETAIL_MAX    128
#define WS_POST_EVENT_MAX_HANDLERS  16

typedef struct {
  WS_POST_EVENT_TYPE  Type;
  WS_POST_STAGE       Stage;
  WS_POST_RESULT      Result;
  UINT8               PostCode;
  UINT64              TimestampUs;
  CHAR16              Detail[WS_POST_EVENT_DETAIL_MAX];
} WS_POST_EVENT;

typedef
VOID
(EFIAPI *WS_POST_EVENT_HANDLER)(
  IN CONST WS_POST_EVENT *Event
  );

CONST CHAR16 *
PostEventTypeName (
  IN WS_POST_EVENT_TYPE Type
  );

///
/// Register an event handler.
///
/// Returns EFI_ALREADY_STARTED if the handler is already registered.
///
EFI_STATUS
EFIAPI
PostEventRegisterHandler (
  IN WS_POST_EVENT_HANDLER Handler
  );

///
/// Remove a previously registered handler.
///
EFI_STATUS
EFIAPI
PostEventUnregisterHandler (
  IN WS_POST_EVENT_HANDLER Handler
  );

///
/// Dispatch an event to all currently registered handlers.
///
EFI_STATUS
EFIAPI
PostEventEmit (
  IN CONST WS_POST_EVENT *Event
  );

///
/// Remove all registered handlers.
///
VOID
EFIAPI
PostEventResetHandlers (
  VOID
  );

#endif /* WS_POST_EVENTS_H_ */