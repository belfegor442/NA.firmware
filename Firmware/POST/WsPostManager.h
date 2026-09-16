/** @file
 *  POST Manager Header for WS.firmware
 *
 *  Provides DXE-phase POST status reporting for the firmware.
 *  Uses a table-driven stage execution model with real hardware detection.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#ifndef WS_POST_MANAGER_H_
#define WS_POST_MANAGER_H_

#include <Uefi.h>
#include "PostStage.h"
#include "PostResult.h"

#define WS_POST_MANAGER_VERSION_MAJOR  0
#define WS_POST_MANAGER_VERSION_MINOR  2

///
/// Maximum number of POST stages tracked.
///
#define WS_POST_MAX_STAGES  16

///
/// Individual POST stage record.
///
typedef struct {
  WS_POST_STAGE    Stage;
  WS_POST_RESULT   Result;
  EFI_STATUS       StatusCode;
  UINT64           DurationUs;
} WS_POST_STAGE_RECORD;

///
/// POST Manager context.
///
typedef struct {
  UINT32                    Version;
  BOOLEAN                   Initialized;
  UINT32                    StageCount;
  WS_POST_STAGE_RECORD      Stages[WS_POST_MAX_STAGES];
  WS_POST_RESULT            OverallResult;
  UINT64                    TotalDurationUs;
} WS_POST_MANAGER_CONTEXT;

///
/// Stage descriptor for table-driven execution.
///
typedef struct _WS_POST_STAGE_DESCRIPTOR {
  WS_POST_STAGE Stage;
  CONST CHAR16               *Name;
  BOOLEAN                    Required;
  EFI_STATUS (EFIAPI *Execute)(OUT WS_POST_STAGE_RECORD *Record);
} WS_POST_STAGE_DESCRIPTOR;

///
/// Boot policy result. Separates diagnostic result from boot decision.
///
typedef struct {
  WS_POST_RESULT  PostResult;
  EFI_STATUS      OverallStatus;
  BOOLEAN         ShouldHalt;
  CONST CHAR16    *Action;
} WS_POST_BOOT_POLICY;

/**
  Initialize the POST Manager and execute the POST sequence.

  @retval EFI_SUCCESS          POST initialization completed successfully.
  @retval EFI_ALREADY_STARTED  POST Manager is already initialized.
  @retval EFI_OUT_OF_RESOURCES POST stage count exceeds WS_POST_MAX_STAGES.
**/
EFI_STATUS
EFIAPI
WsPostManagerInitialize (
  VOID
  );

/**
  Reset the POST Manager, returning it to uninitialized state.

  @retval EFI_SUCCESS  POST Manager reset successfully.
**/
EFI_STATUS
EFIAPI
WsPostManagerReset (
  VOID
  );

/**
  Get the current POST Manager context (copy to caller's buffer).

  @param[out] Context  Pointer to receive the POST manager context.

  @retval EFI_SUCCESS            Context copied successfully.
  @retval EFI_INVALID_PARAMETER  Context is NULL.
  @retval EFI_NOT_READY          POST manager has not been initialized.
**/
EFI_STATUS
EFIAPI
WsPostManagerGetContext (
  OUT WS_POST_MANAGER_CONTEXT  *Context
  );

/**
  Get a human-readable name for a POST stage.

  @param[in] Stage  The POST stage.

  @retval CONST CHAR16*  Name of the stage, or L"UNKNOWN" if invalid.
**/
CONST CHAR16 *
PostGetStageName (
  IN WS_POST_STAGE  Stage
  );

/**
  Get a human-readable name for a POST result.

  @param[in] Result  The POST result.

  @retval CONST CHAR16*  Name of the result, or L"UNKNOWN" if invalid.
**/
CONST CHAR16 *
PostGetResultName (
  IN WS_POST_RESULT  Result
  );

/**
  Evaluate boot policy based on POST result.

  @param[in]  Overall  The overall POST result.
  @param[out] Policy   The boot policy decision.
**/
VOID
PostBootPolicyEvaluate (
  IN  WS_POST_RESULT      Overall,
  OUT WS_POST_BOOT_POLICY *Policy
  );

/**
  Print the POST banner.
**/
VOID
PostDisplayBanner (
  VOID
  );

/**
  Print a stage header line.

  @param[in] StageNumber  Two-digit stage number.
  @param[in] Name         Stage name.
**/
VOID
PostDisplayStageHeader (
  IN UINT8        StageNumber,
  IN CONST CHAR16 *Name
  );

/**
  Print a detail line with label and value.

  @param[in] Label  Detail label.
  @param[in] Value  Detail value.
**/
VOID
PostDisplayDetail (
  IN CONST CHAR16 *Label,
  IN CONST CHAR16 *Value
  );

/**
  Print a detail line with label and integer value.

  @param[in] Label  Detail label.
  @param[in] Value  Integer value.
**/
VOID
PostDisplayDetailInt (
  IN CONST CHAR16 *Label,
  IN UINT64        Value
  );

/**
  Print stage result and duration.

  @param[in] Result     Stage result.
  @param[in] DurationUs Duration in microseconds.
**/
VOID
PostDisplayResult (
  IN WS_POST_RESULT Result,
  IN UINT64         DurationUs
  );

/**
  Print the POST summary.

  @param[in] Context  The POST manager context.
**/
VOID
PostDisplaySummary (
  IN WS_POST_MANAGER_CONTEXT *Context
  );

/**
  Get current time in microseconds using performance counter.

  @retval UINT64  Time in microseconds.
**/
UINT64
PostGetTimeUs (
  VOID
  );

//
// POST History Log API (see PostHistory.h for full declarations).
//

/**
  Save the current POST context to the history log.

  @param[in] Context  The POST manager context to save.

  @retval EFI_SUCCESS            History saved successfully.
  @retval EFI_INVALID_PARAMETER  Context is NULL.
**/
EFI_STATUS
EFIAPI
PostHistorySave (
  IN WS_POST_MANAGER_CONTEXT *Context
  );

/**
  Load the history log from the NV variable into memory.

  @param[out] Log  Pointer to receive the history log.

  @retval EFI_SUCCESS          History loaded successfully.
  @retval EFI_NOT_FOUND        No history variable exists yet.
**/
EFI_STATUS
EFIAPI
PostHistoryLoad (
  OUT VOID *Log
  );

/**
  Get a specific history entry by index (0 = most recent).

  @param[in]  Index   Entry index.
  @param[out] Entry   Pointer to receive the entry.

  @retval EFI_SUCCESS            Entry retrieved.
  @retval EFI_NOT_FOUND          No history available.
  @retval EFI_INVALID_PARAMETER  Index out of range or Entry NULL.
**/
EFI_STATUS
EFIAPI
PostHistoryGetEntry (
  IN  UINTN  Index,
  OUT VOID   *Entry
  );

/**
  Get the number of history entries available.

  @param[out] Count  Pointer to receive the count.

  @retval EFI_SUCCESS            Count retrieved.
  @retval EFI_NOT_FOUND          No history available.
**/
EFI_STATUS
EFIAPI
PostHistoryGetCount (
  OUT UINT32 *Count
  );

/**
  Clear all history entries and delete the NV variable.

  @retval EFI_SUCCESS  History cleared.
**/
EFI_STATUS
EFIAPI
PostHistoryClear (
  VOID
  );

#endif /* WS_POST_MANAGER_H_ */
