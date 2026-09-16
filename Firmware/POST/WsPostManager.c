/** @file
 *  POST Manager Implementation for WS.firmware
 *
 *  Executes the DXE-phase POST sequence using a table-driven model.
 *  Each stage performs real detection/checks when possible.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/UefiLib.h>
#include <Library/PrintLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/TimerLib.h>

#include "WsPostManager.h"
#include "PostStages.h"
#include "PostHistory.h"

///
/// Global POST Manager context.
///
STATIC WS_POST_MANAGER_CONTEXT  mPostContext;

///
/// Stage execution table.
///
/// Each entry maps a stage to its executor function, name, and
/// whether it is required for a successful POST.
///
STATIC CONST WS_POST_STAGE_DESCRIPTOR  mPostStages[] = {
  {
    PostStageEntry,
    WS_POST_STAGE_NAME_ENTRY,
    TRUE,
    PostExecEntry
  },
  {
    PostStageFirmware,
    WS_POST_STAGE_NAME_FIRMWARE,
    TRUE,
    PostExecFirmware
  },
  {
    PostStageCpu,
    WS_POST_STAGE_NAME_CPU,
    TRUE,
    PostExecCpu
  },
  {
    PostStageMemory,
    WS_POST_STAGE_NAME_MEMORY,
    TRUE,
    PostExecMemory
  },
  {
    PostStagePlatform,
    WS_POST_STAGE_NAME_PLATFORM,
    TRUE,
    PostExecPlatform
  },
  {
    PostStagePci,
    WS_POST_STAGE_NAME_PCI,
    FALSE,
    PostExecPci
  },
  {
    PostStageStorage,
    WS_POST_STAGE_NAME_STORAGE,
    FALSE,
    PostExecStorage
  },
  {
    PostStageDisplay,
    WS_POST_STAGE_NAME_DISPLAY,
    FALSE,
    PostExecDisplay
  },
  {
    PostStageInput,
    WS_POST_STAGE_NAME_INPUT,
    FALSE,
    PostExecInput
  },
  {
    PostStageBoot,
    WS_POST_STAGE_NAME_BOOT,
    TRUE,
    PostExecBoot
  },
  {
    PostStageComplete,
    WS_POST_STAGE_NAME_COMPLETE,
    TRUE,
    PostExecComplete
  },
};

#define POST_STAGE_COUNT (sizeof (mPostStages) / sizeof (mPostStages[0]))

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
  if (Stage >= PostStageEntry && Stage < PostStageCount) {
    return TRUE;
  }

  return FALSE;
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
  return (Result < PostResultCount);
}

/**
  Record a POST stage result.

  @param[in] Record  The stage record to record.

  @retval EFI_SUCCESS            Result recorded successfully.
  @retval EFI_INVALID_PARAMETER  Stage or Result is out of valid range.
  @retval EFI_OUT_OF_RESOURCES   POST stage count exceeds WS_POST_MAX_STAGES.
**/
STATIC
EFI_STATUS
PostRecordStage (
  IN WS_POST_STAGE_RECORD *Record
  )
{
  if (!PostIsValidStage (Record->Stage) || !PostIsValidResult (Record->Result)) {
    return EFI_INVALID_PARAMETER;
  }

  if (mPostContext.StageCount >= WS_POST_MAX_STAGES) {
    return EFI_OUT_OF_RESOURCES;
  }

  CopyMem (
    &mPostContext.Stages[mPostContext.StageCount],
    Record,
    sizeof (WS_POST_STAGE_RECORD)
    );
  mPostContext.StageCount++;

  return EFI_SUCCESS;
}

/**
  Determine the overall POST result from individual stage results.

  Returns the WORST result across all stages. Priority chain
  (worst to best):

    ERROR > WARNING > UNAVAILABLE > SKIPPED > NOT_PERFORMED > PASS

  @param[in] Current  The current overall result.
  @param[in] New      The new stage result.

  @retval WS_POST_RESULT  The combined (worst) result.
**/
STATIC
WS_POST_RESULT
PostCombineResults (
  IN WS_POST_RESULT  Current,
  IN WS_POST_RESULT  New
  )
{
  //
  // Priority lookup: higher index = worse result.
  //
  STATIC CONST UINT8  mPriority[] = {
    /* PostResultPass         = 0 */ 0,
    /* PostResultWarning      = 1 */ 4,
    /* PostResultError        = 2 */ 5,
    /* PostResultSkipped      = 3 */ 2,
    /* PostResultUnavailable  = 4 */ 3,
    /* PostResultNotPerformed = 5 */ 1,
  };

  UINT8  CurrentPri;
  UINT8  NewPri;

  if (Current < PostResultCount) {
    CurrentPri = mPriority[Current];
  } else {
    CurrentPri = 0;
  }

  if (New < PostResultCount) {
    NewPri = mPriority[New];
  } else {
    NewPri = 0;
  }

  return (NewPri > CurrentPri) ? New : Current;
}

/**
  Get a human-readable name for a POST stage.

  @param[in] Stage  The POST stage.

  @retval CONST CHAR16*  Name of the stage, or L"UNKNOWN" if invalid.
**/
CONST CHAR16 *
PostGetStageName (
  IN WS_POST_STAGE  Stage
  )
{
  switch (Stage) {
    case PostStageEntry:      return WS_POST_STAGE_NAME_ENTRY;
    case PostStageFirmware:   return WS_POST_STAGE_NAME_FIRMWARE;
    case PostStageCpu:        return WS_POST_STAGE_NAME_CPU;
    case PostStageMemory:     return WS_POST_STAGE_NAME_MEMORY;
    case PostStagePlatform:   return WS_POST_STAGE_NAME_PLATFORM;
    case PostStagePci:        return WS_POST_STAGE_NAME_PCI;
    case PostStageStorage:    return WS_POST_STAGE_NAME_STORAGE;
    case PostStageDisplay:    return WS_POST_STAGE_NAME_DISPLAY;
    case PostStageInput:      return WS_POST_STAGE_NAME_INPUT;
    case PostStageBoot:       return WS_POST_STAGE_NAME_BOOT;
    case PostStageComplete:   return WS_POST_STAGE_NAME_COMPLETE;
    default:                  return L"UNKNOWN";
  }
}

/**
  Get a human-readable name for a POST result.

  @param[in] Result  The POST result.

  @retval CONST CHAR16*  Name of the result, or L"UNKNOWN" if invalid.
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

  @retval EFI_SUCCESS          POST initialization completed successfully.
  @retval EFI_ALREADY_STARTED  POST Manager is already initialized.
  @retval EFI_OUT_OF_RESOURCES POST stage count exceeds WS_POST_MAX_STAGES.
**/
EFI_STATUS
EFIAPI
WsPostManagerInitialize (
  VOID
  )
{
  EFI_STATUS              Status;
  UINTN                   Index;
  CONST WS_POST_STAGE_DESCRIPTOR *Desc;
  WS_POST_STAGE_RECORD    Record;
  UINT64                  PostStartUs;

  if (mPostContext.Initialized) {
    return EFI_ALREADY_STARTED;
  }

  ZeroMem (&mPostContext, sizeof (mPostContext));
  mPostContext.Version       = (WS_POST_MANAGER_VERSION_MAJOR << 16) |
                                WS_POST_MANAGER_VERSION_MINOR;
  mPostContext.OverallResult = PostResultPass;

  //
  // Load previous POST history from NV variable (best-effort).
  //
  {
    WS_POST_HISTORY_LOG PrevLog;
    PostHistoryLoad (&PrevLog);
  }

  PostDisplayBanner ();
  PostDisplayStageHeader (0, WS_POST_STAGE_NAME_ENTRY);

  PostStartUs = PostGetTimeUs ();

  //
  // Execute all stages from table
  //
  for (Index = 0; Index < POST_STAGE_COUNT; Index++) {
    Desc = &mPostStages[Index];

    //
    // Don't print header for Entry/Complete (they are bookends)
    //
    if (Desc->Stage != PostStageEntry && Desc->Stage != PostStageComplete) {
      PostDisplayStageHeader ((UINT8)Desc->Stage, Desc->Name);
    }

    ZeroMem (&Record, sizeof (Record));
    Status = Desc->Execute (&Record);
    if (EFI_ERROR (Status)) {
      Record.Stage      = Desc->Stage;
      Record.Result     = PostResultError;
      Record.StatusCode = Status;
    }

    PostDisplayResult (Record.Result, Record.DurationUs);

    Status = PostRecordStage (&Record);
    if (EFI_ERROR (Status)) {
      return Status;
    }

    //
    // Track diagnostic flags.
    //
    if (Desc->Required && Record.Result == PostResultError) {
      mPostContext.RequiredStageFailed = TRUE;
    }

    if (Record.Result == PostResultWarning) {
      mPostContext.HasWarnings = TRUE;
    }

    if (Record.Result == PostResultUnavailable) {
      mPostContext.HasUnavailable = TRUE;
    }

    mPostContext.OverallResult = PostCombineResults (
                                  mPostContext.OverallResult,
                                  Record.Result
                                  );
  }

  mPostContext.TotalDurationUs = PostGetTimeUs () - PostStartUs;
  mPostContext.Initialized     = TRUE;

  //
  // Print summary
  //
  PostDisplaySummary (&mPostContext);

  //
  // Save POST results to history log (persistent across reboots).
  //
  PostHistorySave (&mPostContext);

  return EFI_SUCCESS;
}

/**
  Reset the POST Manager, returning it to uninitialized state.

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
