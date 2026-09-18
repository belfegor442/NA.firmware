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
#include "PostEvents.h"

#define WS_POST_MANAGER_VERSION_MAJOR  1
#define WS_POST_MANAGER_VERSION_MINOR  0

#ifndef WS_FIRMWARE_PLATFORM
#define WS_FIRMWARE_PLATFORM           "Unknown Platform"
#endif

///
/// Maximum number of POST stages tracked.
///
#define WS_POST_MAX_STAGES  16

///
/// Maximum diagnostic text length in a stage record.
///
#define WS_POST_DETAIL_MAX  128

///
/// POST execution modes.
///
typedef enum {
  PostModeQuick     = 0,  ///< Essential checks only.
  PostModeNormal    = 1,  ///< Standard POST.
  PostModeExtended  = 2,  ///< Extended information.
  PostModeDiagnostic= 3,  ///< Maximum detail.
  PostModeCount     = 4   ///< Sentinel.
} WS_POST_MODE;

///
/// Individual POST stage record.
///
typedef struct {
  WS_POST_STAGE    Stage;
  WS_POST_RESULT   Result;
  EFI_STATUS       StatusCode;
  UINT8            PostCode;
  UINT64           DurationUs;
  BOOLEAN          Required;
  WS_POST_STAGE_CATEGORY Category;
  CHAR16           Detail[WS_POST_DETAIL_MAX];
} WS_POST_STAGE_RECORD;

///
/// POST Statistics.
///
typedef struct {
  UINT32  StagesExecuted;
  UINT32  PassCount;
  UINT32  WarningCount;
  UINT32  ErrorCount;
  UINT32  SkippedCount;
  UINT32  UnavailableCount;
  UINT32  NotPerformedCount;
  UINT32  RequiredFailures;
  UINT32  OptionalFailures;
  UINT64  TotalDurationUs;
  UINT64  SlowestStageUs;
  UINT64  FastestStageUs;
  WS_POST_STAGE SlowestStage;
  WS_POST_STAGE FastestStage;
} WS_POST_STATISTICS;

///
/// POST Manager context.
///
typedef struct {
  UINT32                    Version;
  BOOLEAN                   Initialized;
  WS_POST_MODE              Mode;
  UINT32                    StageCount;
  WS_POST_STAGE_RECORD      Stages[WS_POST_MAX_STAGES];
  WS_POST_RESULT            OverallResult;
  UINT64                    TotalDurationUs;
  BOOLEAN                   RequiredStageFailed;
  BOOLEAN                   HasWarnings;
  BOOLEAN                   HasUnavailable;
  WS_POST_STATISTICS        Stats;
} WS_POST_MANAGER_CONTEXT;

///
/// Stage descriptor for table-driven execution.
///
typedef struct _WS_POST_STAGE_DESCRIPTOR {
  WS_POST_STAGE          Stage;
  CONST CHAR16           *Name;
  CONST CHAR16           *Description;
  UINT8                  PostCode;
  UINT8                  Order;
  BOOLEAN                Required;
  WS_POST_STAGE_CATEGORY Category;
  EFI_STATUS (EFIAPI *Execute)(OUT WS_POST_STAGE_RECORD *Record);
} WS_POST_STAGE_DESCRIPTOR;

///
/// Boot policy result. Separates diagnostic result from boot decision.
///
typedef struct {
  WS_POST_RESULT  PostResult;
  EFI_STATUS      OverallStatus;
  BOOLEAN         ShouldHalt;
  BOOLEAN         RequiredStageFailed;
  BOOLEAN         HasWarnings;
  BOOLEAN         HasUnavailable;
  UINT32          RequiredPassed;
  UINT32          RequiredTotal;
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
  Initialize the POST Manager with a specific mode.

  @param[in] Mode  The POST execution mode.

  @retval EFI_SUCCESS          POST initialization completed successfully.
  @retval EFI_ALREADY_STARTED  POST Manager is already initialized.
**/
EFI_STATUS
EFIAPI
WsPostManagerInitializeMode (
  IN WS_POST_MODE Mode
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
  Get the stage descriptor for a given stage.

  @param[in]  Stage      The stage to look up.
  @param[out] Descriptor Pointer to receive the descriptor.

  @retval EFI_SUCCESS            Descriptor found.
  @retval EFI_INVALID_PARAMETER  Descriptor is NULL.
  @retval EFI_NOT_FOUND          Stage not found in registry.
**/
EFI_STATUS
EFIAPI
PostGetStageDescriptor (
  IN  WS_POST_STAGE                Stage,
  OUT CONST WS_POST_STAGE_DESCRIPTOR **Descriptor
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
  Get a human-readable name for a POST mode.

  @param[in] Mode  The POST mode.

  @retval CONST CHAR16*  Name of the mode, or L"UNKNOWN" if invalid.
**/
CONST CHAR16 *
PostGetModeName (
  IN WS_POST_MODE Mode
  );

/**
  Get a human-readable name for a stage category.

  @param[in] Category  The stage category.

  @retval CONST CHAR16*  Name of the category, or L"UNKNOWN" if invalid.
**/
CONST CHAR16 *
PostGetCategoryName (
  IN WS_POST_STAGE_CATEGORY Category
  );

/**
  Evaluate boot policy based on POST context.

  @param[in]  Context  The POST manager context with all stage results.
  @param[out] Policy   The boot policy decision.
**/
VOID
PostBootPolicyEvaluate (
  IN  CONST WS_POST_MANAGER_CONTEXT *Context,
  OUT WS_POST_BOOT_POLICY           *Policy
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
  @param[in] PostCode     POST code for the stage.
**/
VOID
PostDisplayStageHeader (
  IN UINT8        StageNumber,
  IN CONST CHAR16 *Name,
  IN UINT8        PostCode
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
  Print stage result line with POST code, result, and duration.

  @param[in] PostCode  POST code for the stage.
  @param[in] Name      Stage name.
  @param[in] Result    Stage result.
  @param[in] DurationUs Duration in microseconds.
**/
VOID
PostDisplayStageResult (
  IN UINT8         PostCode,
  IN CONST CHAR16  *Name,
  IN WS_POST_RESULT Result,
  IN UINT64        DurationUs
  );

/**
  Print stage result and duration (legacy format).

  @param[in] Result     Stage result.
  @param[in] DurationUs Duration in microseconds.
**/
VOID
PostDisplayResult (
  IN WS_POST_RESULT Result,
  IN UINT64         DurationUs
  );

/**
  Print the POST summary with statistics.

  @param[in] Context  The POST manager context.
**/
VOID
PostDisplaySummary (
  IN WS_POST_MANAGER_CONTEXT *Context
  );

/**
  Print the compact POST summary (single-line per stage).

  @param[in] Context  The POST manager context.
**/
VOID
PostDisplayCompactSummary (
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

/**
  Set the current POST display mode for visual styling.

  @param[in] Mode  The POST mode to display.
**/
VOID
PostDisplaySetMode (
  IN WS_POST_MODE Mode
  );

/**
  Print the mode selection prompt with styled formatting.

  @param[in] CurrentMode  The current mode (for default display).
**/
VOID
PostDisplayModeSelection (
  IN WS_POST_MODE CurrentMode
  );

/**
  Print the diagnostic console header with styled frame.

  @param[in] Context  The POST manager context.
**/
VOID
PostDisplayDiagnosticHeader (
  IN CONST WS_POST_MANAGER_CONTEXT *Context
  );

/**
  Print the burn-in engine header with styled frame.

  @param[in] CurrentRun  Current run number.
  @param[in] TotalRuns   Total number of runs.
  @param[in] StageName   Name of current stage being tested.
**/
VOID
PostDisplayBurnInHeader (
  IN UINT8        CurrentRun,
  IN UINT8        TotalRuns,
  IN CONST CHAR16 *StageName
  );

/**
  Print a single burn-in run result with styled formatting.

  @param[in] Run        Current run number.
  @param[in] Total      Total number of runs.
  @param[in] Result     Result of this run.
  @param[in] DurationUs Duration in microseconds.
**/
VOID
PostDisplayBurnInRunResult (
  IN UINT8          Run,
  IN UINT8          Total,
  IN WS_POST_RESULT Result,
  IN UINT64         DurationUs
  );

/**
  Display a styled error screen with alarm borders and failure details.

  @param[in] PostCode    The failing POST code.
  @param[in] DeviceName  Name of the failing device/stage.
  @param[in] Result      The error result.
  @param[in] Message     Additional error message (may be NULL).
**/
VOID
PostDisplayErrorScreen (
  IN UINT8          PostCode,
  IN CONST CHAR16   *DeviceName,
  IN WS_POST_RESULT Result,
  IN CONST CHAR16   *Message
  );

//
// POST History Log API declarations are in PostHistory.h.
// Burn-in display API declarations are in PostDiagnosticEngine.h.
//

/**
  Add a line to the technical noise display buffer.

  Called by stage executors to emit raw hardware telemetry data
  (CPUID registers, memory addresses, etc.) for the rotating
  noise display on row 5 of the live POST screen.

  @param[in] Line  Null-terminated wide string (max 77 chars).
**/
VOID
PostDisplayNoiseUpdate (
  IN CONST CHAR16 *Line
  );

#endif /* WS_POST_MANAGER_H_ */
