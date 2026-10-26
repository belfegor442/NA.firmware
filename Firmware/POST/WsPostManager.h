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

///
/// Maximum number of POST stages tracked.
///
#define WS_POST_MAX_STAGES  16

///
/// Maximum diagnostic text length in a stage record, including the
/// terminating NUL character.
///
#define WS_POST_DETAIL_MAX  128

///
/// POST execution modes.
///
typedef enum {
  PostModeQuick      = 0,  ///< Essential checks only.
  PostModeNormal     = 1,  ///< Standard POST.
  PostModeExtended   = 2,  ///< Extended information.
  PostModeDiagnostic = 3,  ///< Maximum detail.
  PostModeCount      = 4   ///< Sentinel.
} WS_POST_MODE;

///
/// Individual POST stage record.
///
typedef struct {
  WS_POST_STAGE          Stage;
  WS_POST_RESULT         Result;
  EFI_STATUS             StatusCode;
  UINT8                  PostCode;
  UINT64                 DurationUs;
  BOOLEAN                Required;
  WS_POST_STAGE_CATEGORY Category;
  CHAR16                 Detail[WS_POST_DETAIL_MAX];
} WS_POST_STAGE_RECORD;

///
/// POST statistics.
///
typedef struct {
  UINT32          StagesExecuted;
  UINT32          PassCount;
  UINT32          WarningCount;
  UINT32          ErrorCount;
  UINT32          SkippedCount;
  UINT32          UnavailableCount;
  UINT32          NotPerformedCount;
  UINT32          RequiredFailures;
  UINT32          OptionalFailures;
  UINT64          TotalDurationUs;
  UINT64          SlowestStageUs;
  UINT64          FastestStageUs;
  WS_POST_STAGE   SlowestStage;
  WS_POST_STAGE   FastestStage;
} WS_POST_STATISTICS;

///
/// POST Manager context.
///
typedef struct {
  UINT32                Version;
  BOOLEAN               Initialized;
  WS_POST_MODE          Mode;
  UINT32                StageCount;
  WS_POST_STAGE_RECORD  Stages[WS_POST_MAX_STAGES];
  WS_POST_RESULT        OverallResult;
  UINT64                TotalDurationUs;
  BOOLEAN               RequiredStageFailed;
  BOOLEAN               HasWarnings;
  BOOLEAN               HasUnavailable;
  WS_POST_STATISTICS    Stats;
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

  @retval EFI_SUCCESS          POST sequence completed.
  @retval EFI_ALREADY_STARTED  POST Manager is already initialized.
  @retval EFI_COMPROMISED_DATA Stage registry is inconsistent.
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

  @retval EFI_SUCCESS           POST sequence completed.
  @retval EFI_ALREADY_STARTED   POST Manager is already initialized.
  @retval EFI_INVALID_PARAMETER Mode is invalid.
  @retval EFI_COMPROMISED_DATA  Stage registry is inconsistent.
  @retval EFI_OUT_OF_RESOURCES  Stage count exceeds WS_POST_MAX_STAGES.
**/
EFI_STATUS
EFIAPI
WsPostManagerInitializeMode (
  IN WS_POST_MODE  Mode
  );

/**
  Reset the POST Manager, returning it to an uninitialized state.

  @retval EFI_SUCCESS  POST Manager reset successfully.
**/
EFI_STATUS
EFIAPI
WsPostManagerReset (
  VOID
  );

/**
  Get the current POST Manager context (copy to caller's buffer).

  @param[out] Context  Pointer to receive the POST Manager context.

  @retval EFI_SUCCESS            Context copied successfully.
  @retval EFI_INVALID_PARAMETER  Context is NULL.
  @retval EFI_NOT_READY          POST Manager has not been initialized.
**/
EFI_STATUS
EFIAPI
WsPostManagerGetContext (
  OUT WS_POST_MANAGER_CONTEXT  *Context
  );

/**
  Get the selected mode while the POST stage registry is executing.

  @param[out] Mode  Receives the active POST mode.

  @retval EFI_SUCCESS    Mode returned.
  @retval EFI_NOT_READY  POST stages are not currently executing.
**/
EFI_STATUS
EFIAPI
WsPostManagerGetMode (
  OUT WS_POST_MODE  *Mode
  );

/**
  Get the stage descriptor for a given stage.

  @param[in]  Stage       The stage to look up.
  @param[out] Descriptor  Pointer to receive the descriptor.

  @retval EFI_SUCCESS            Descriptor found.
  @retval EFI_INVALID_PARAMETER  Descriptor is NULL.
  @retval EFI_NOT_FOUND          Stage not found in registry.
**/
EFI_STATUS
EFIAPI
PostGetStageDescriptor (
  IN  WS_POST_STAGE                   Stage,
  OUT CONST WS_POST_STAGE_DESCRIPTOR  **Descriptor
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
  IN WS_POST_MODE  Mode
  );

/**
  Get a human-readable name for a stage category.

  @param[in] Category  The stage category.

  @retval CONST CHAR16*  Name of the category, or L"UNKNOWN" if invalid.
**/
CONST CHAR16 *
PostGetCategoryName (
  IN WS_POST_STAGE_CATEGORY  Category
  );

/**
  Evaluate boot policy based on POST context.

  @param[in]  Context  The POST Manager context with stage results.
  @param[out] Policy   The boot policy decision.

  The implementation must define how invalid or incomplete contexts are
  handled. Callers should provide non-NULL pointers.
**/
VOID
EFIAPI
PostBootPolicyEvaluate (
  IN  CONST WS_POST_MANAGER_CONTEXT  *Context,
  OUT WS_POST_BOOT_POLICY            *Policy
  );

#endif /* WS_POST_MANAGER_H_ */