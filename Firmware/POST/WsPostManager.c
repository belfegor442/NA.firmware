/** @file
 *  POST Manager Implementation for WS.firmware
 *
 *  Executes the POST initialization sequence and reports results.
 *  Uses a table-driven stage execution model for maintainability.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/UefiLib.h>
#include <Library/PrintLib.h>
#include <Library/BaseMemoryLib.h>

#include "WsPostManager.h"

///
/// Global POST Manager context.
///
STATIC WS_POST_MANAGER_CONTEXT  mPostContext;

/**
  POST stage execution function pointer type.

  @retval WS_POST_RESULT  Result of the stage execution.
**/
typedef
WS_POST_RESULT
(EFIAPI *POST_STAGE_EXEC)(VOID);

/**
  POST stage definition for table-driven execution.
**/
typedef struct {
  WS_POST_STAGE      Stage;
  CONST CHAR16       *Name;
  POST_STAGE_EXEC    Execute;
  EFI_STATUS         StatusCode;
} POST_STAGE_ENTRY;

STATIC WS_POST_RESULT PostExecFirmwareCore (VOID);
STATIC WS_POST_RESULT PostExecPlatform     (VOID);
STATIC WS_POST_RESULT PostExecPostInit     (VOID);
STATIC WS_POST_RESULT PostExecPostComplete (VOID);

///
/// Stage execution table — add new stages here.
///
STATIC POST_STAGE_ENTRY  mStageTable[] = {
  { PostStageFirmwareCore, WS_POST_STAGE_NAME_FIRMWARE_CORE,
    PostExecFirmwareCore,  EFI_SUCCESS      },
  { PostStagePlatform,     WS_POST_STAGE_NAME_PLATFORM,
    PostExecPlatform,      EFI_UNSUPPORTED  },
  { PostStagePostInit,     WS_POST_STAGE_NAME_POST_INIT,
    PostExecPostInit,      EFI_SUCCESS      },
  { PostStagePostComplete, WS_POST_STAGE_NAME_POST_COMPLETE,
    PostExecPostComplete,  EFI_SUCCESS      },
};

#define STAGE_TABLE_COUNT (sizeof (mStageTable) / sizeof (mStageTable[0]))

/**
  Validate a POST stage enum value.

  @param[in] Stage  The POST stage to validate.

  @retval TRUE   Stage is valid.
  @retval FALSE  Stage is out of range.
**/
STATIC
BOOLEAN
PostIsValidStage (
  IN WS_POST_STAGE  Stage
  )
{
  return (Stage >= PostStageReset && Stage < PostStageMax);
}

/**
  Validate a POST result enum value.

  @param[in] Result  The POST result to validate.

  @retval TRUE   Result is valid.
  @retval FALSE  Result is out of range.
**/
STATIC
BOOLEAN
PostIsValidResult (
  IN WS_POST_RESULT  Result
  )
{
  return (Result <= PostResultNotPerformed);
}

/**
  Record a POST stage result.

  @param[in] Stage      The POST stage identifier.
  @param[in] Result     The result of the stage.
  @param[in] StatusCode Additional status code (optional, 0 if not applicable).

  @retval EFI_SUCCESS            Result recorded successfully.
  @retval EFI_INVALID_PARAMETER  Stage or Result is out of valid range.
  @retval EFI_OUT_OF_RESOURCES   POST stage count exceeds maximum.
**/
STATIC
EFI_STATUS
PostRecordStage (
  IN WS_POST_STAGE   Stage,
  IN WS_POST_RESULT  Result,
  IN EFI_STATUS      StatusCode
  )
{
  if (!PostIsValidStage (Stage) || !PostIsValidResult (Result)) {
    return EFI_INVALID_PARAMETER;
  }

  if (mPostContext.StageCount >= WS_POST_MAX_STAGES) {
    return EFI_OUT_OF_RESOURCES;
  }

  mPostContext.Stages[mPostContext.StageCount].Stage      = Stage;
  mPostContext.Stages[mPostContext.StageCount].Result     = Result;
  mPostContext.Stages[mPostContext.StageCount].StatusCode = StatusCode;
  mPostContext.StageCount++;

  return EFI_SUCCESS;
}

/**
  Print a POST stage result line.

  @param[in] StageName   Name of the POST stage.
  @param[in] ResultName  Name of the result.
**/
STATIC
VOID
PostPrintResult (
  IN CONST CHAR16  *StageName,
  IN CONST CHAR16  *ResultName
  )
{
  Print (L"  %-24s [%s]\n", StageName, ResultName);
}

/**
  Determine the overall POST result from individual stage results.

  The overall result is the worst result across all stages.
  Priority (highest to lowest):
    ERROR > WARNING > PASS > SKIPPED > UNAVAILABLE > NOT PERFORMED

  @param[in] Current  The current overall result.
  @param[in] New      The new stage result.

  @retval WS_POST_RESULT  The updated overall result.
**/
STATIC
WS_POST_RESULT
PostUpdateOverall (
  IN WS_POST_RESULT  Current,
  IN WS_POST_RESULT  New
  )
{
  if (New == PostResultError) {
    return PostResultError;
  }

  if (New == PostResultWarning && Current != PostResultError) {
    return PostResultWarning;
  }

  if (New == PostResultPass &&
      Current != PostResultError &&
      Current != PostResultWarning) {
    return PostResultPass;
  }

  if (New == PostResultSkipped &&
      Current != PostResultError &&
      Current != PostResultWarning &&
      Current != PostResultPass) {
    return PostResultSkipped;
  }

  return Current;
}

/**
  Execute the FIRMWARE CORE POST stage.

  No real hardware validation is performed at this stage in Sprint 01.
  The stage is marked as NOT PERFORMED.

  @retval POST result code.
**/
STATIC
WS_POST_RESULT
PostExecFirmwareCore (
  VOID
  )
{
  return PostResultNotPerformed;
}

/**
  Execute the PLATFORM POST stage.

  In Sprint 01, no real hardware detection is performed.
  This stage is marked as UNAVAILABLE.

  @retval POST result code.
**/
STATIC
WS_POST_RESULT
PostExecPlatform (
  VOID
  )
{
  return PostResultUnavailable;
}

/**
  Execute the POST INITIALIZATION stage.

  No real initialization is performed at this stage in Sprint 01.
  The stage is marked as NOT PERFORMED.

  @retval POST result code.
**/
STATIC
WS_POST_RESULT
PostExecPostInit (
  VOID
  )
{
  return PostResultNotPerformed;
}

/**
  Execute the POST COMPLETE stage.

  No real finalization is performed at this stage in Sprint 01.
  The stage is marked as NOT PERFORMED.

  @retval POST result code.
**/
STATIC
WS_POST_RESULT
PostExecPostComplete (
  VOID
  )
{
  return PostResultNotPerformed;
}

/**
  Get a human-readable name for a POST stage.

  @param[in] Stage  The POST stage.

  @retval CONST CHAR16*  Name of the stage.
**/
CONST CHAR16 *
PostGetStageName (
  IN WS_POST_STAGE  Stage
  )
{
  switch (Stage) {
    case PostStageReset:        return WS_POST_STAGE_NAME_RESET;
    case PostStageFirmwareCore: return WS_POST_STAGE_NAME_FIRMWARE_CORE;
    case PostStagePlatform:     return WS_POST_STAGE_NAME_PLATFORM;
    case PostStagePostInit:     return WS_POST_STAGE_NAME_POST_INIT;
    case PostStagePostComplete: return WS_POST_STAGE_NAME_POST_COMPLETE;
    default:                    return L"UNKNOWN";
  }
}

/**
  Get a human-readable name for a POST result.

  @param[in] Result  The POST result.

  @retval CONST CHAR16*  Name of the result.
**/
CONST CHAR16 *
PostGetResultName (
  IN WS_POST_RESULT  Result
  )
{
  switch (Result) {
    case PostResultPass:         return WS_POST_RESULT_NAME_PASS;
    case PostResultWarning:      return WS_POST_RESULT_NAME_WARNING;
    case PostResultError:        return WS_POST_RESULT_NAME_ERROR;
    case PostResultSkipped:      return WS_POST_RESULT_NAME_SKIPPED;
    case PostResultUnavailable:  return WS_POST_RESULT_NAME_UNAVAILABLE;
    case PostResultNotPerformed: return WS_POST_RESULT_NAME_NOT_PERFORMED;
    default:                     return L"UNKNOWN";
  }
}

/**
  Initialize the POST Manager and execute the POST sequence.

  If already initialized, returns EFI_SUCCESS without re-executing
  the POST sequence (prevents double initialization).

  @retval EFI_SUCCESS            POST initialization completed successfully.
  @retval EFI_OUT_OF_RESOURCES   POST stage count exceeds maximum.
**/
EFI_STATUS
EFIAPI
WsPostManagerInitialize (
  VOID
  )
{
  EFI_STATUS       Status;
  WS_POST_RESULT   Result;
  UINTN            Index;
  POST_STAGE_ENTRY *Entry;

  if (mPostContext.Initialized) {
    return EFI_SUCCESS;
  }

  ZeroMem (&mPostContext, sizeof (mPostContext));
  mPostContext.Version = (WS_POST_MANAGER_VERSION_MAJOR << 16) |
                          WS_POST_MANAGER_VERSION_MINOR;
  mPostContext.OverallResult = PostResultPass;

  Print (L"[POST] POST Manager v%d.%d\n",
    WS_POST_MANAGER_VERSION_MAJOR,
    WS_POST_MANAGER_VERSION_MINOR);
  Print (L"[POST] Beginning POST sequence...\n\n");

  //
  // Execute all stages from table
  //
  for (Index = 0; Index < STAGE_TABLE_COUNT; Index++) {
    Entry = &mStageTable[Index];

    Result = Entry->Execute ();
    PostPrintResult (Entry->Name, PostGetResultName (Result));

    Status = PostRecordStage (Entry->Stage, Result, Entry->StatusCode);
    if (EFI_ERROR (Status)) {
      return Status;
    }

    mPostContext.OverallResult = PostUpdateOverall (
      mPostContext.OverallResult,
      Result
      );
  }

  //
  // Mark as initialized
  //
  mPostContext.Initialized = TRUE;

  //
  // Print summary
  //
  Print (L"\n[POST] POST Summary: %s\n", PostGetResultName (mPostContext.OverallResult));
  Print (L"[POST] Stages executed: %d\n", mPostContext.StageCount);

  return EFI_SUCCESS;
}

/**
  Reset the POST Manager, allowing re-execution of the POST sequence.

  @retval EFI_SUCCESS  POST Manager reset successfully.
**/
EFI_STATUS
EFIAPI
WsPostManagerReset (
  VOID
  )
{
  ZeroMem (&mPostContext, sizeof (mPostContext));
  return EFI_SUCCESS;
}

/**
  Get the current POST Manager context (copy to caller's buffer).

  @param[out] Context  Pointer to receive the POST manager context.
                       The caller must provide a valid buffer of at least
                       sizeof(WS_POST_MANAGER_CONTEXT) bytes.

  @retval EFI_SUCCESS            Context copied successfully.
  @retval EFI_INVALID_PARAMETER  Context is NULL.
  @retval EFI_NOT_READY          POST manager has not been initialized.
**/
EFI_STATUS
EFIAPI
WsPostManagerGetContext (
  OUT WS_POST_MANAGER_CONTEXT  *Context
  )
{
  if (Context == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (!mPostContext.Initialized) {
    return EFI_NOT_READY;
  }

  CopyMem (Context, &mPostContext, sizeof (WS_POST_MANAGER_CONTEXT));
  return EFI_SUCCESS;
}
