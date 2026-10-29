/** @file
 *  POST Manager Implementation for WS.firmware
 *
 *  Orchestrates the POST sequence using a table-driven model.
 *  Generates events, tracks statistics, and coordinates subsystems.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/DebugLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/PrintLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/TimerLib.h>

#include "WsPostManager.h"
#include "PostStages.h"
#include "PostHistory.h"
#include "PostEvents.h"
#include "PostLogger.h"
#include "PostDisplayEvents.h"
#include "PostDisplay.h"

///
/// Global POST Manager context.
///
STATIC WS_POST_MANAGER_CONTEXT  mPostContext;
STATIC BOOLEAN                  mPostManagerExecuting;

///
/// Defined in Stages/PostStagePlatform.c. Resolves the platform identity from
/// SMBIOS so the banner can show the real machine instead of a constant.
///
VOID
PostPlatformDetectName (
  VOID
  );

STATIC
VOID
PostManagerEmitEvent (
  IN WS_POST_EVENT_TYPE  Type,
  IN WS_POST_STAGE       Stage,
  IN WS_POST_RESULT      Result,
  IN UINT8               PostCode,
  IN CONST CHAR16        *Detail
  )
{
  WS_POST_EVENT  Event;

  ZeroMem (&Event, sizeof (Event));

  Event.Type        = Type;
  Event.Stage       = Stage;
  Event.Result      = Result;
  Event.PostCode    = PostCode;
  Event.TimestampUs = PostGetTimeUs ();

  if (Detail != NULL) {
    UnicodeSPrint (
      Event.Detail,
      sizeof (Event.Detail),
      L"%s",
      Detail
      );
  }

  PostEventEmit (&Event);
}

EFI_STATUS
EFIAPI
PostExecEntry (
  OUT WS_POST_STAGE_RECORD *Record
  );
EFI_STATUS
EFIAPI
PostExecFirmware (
  OUT WS_POST_STAGE_RECORD *Record
  );
EFI_STATUS
EFIAPI
PostExecCpu (
  OUT WS_POST_STAGE_RECORD *Record
  );
EFI_STATUS
EFIAPI
PostExecMemory (
  OUT WS_POST_STAGE_RECORD *Record
  );
EFI_STATUS
EFIAPI
PostExecPlatform (
  OUT WS_POST_STAGE_RECORD *Record
  );
EFI_STATUS
EFIAPI
PostExecPci (
  OUT WS_POST_STAGE_RECORD *Record
  );
EFI_STATUS
EFIAPI
PostExecStorage (
  OUT WS_POST_STAGE_RECORD *Record
  );
EFI_STATUS
EFIAPI
PostExecDisplay (
  OUT WS_POST_STAGE_RECORD *Record
  );
EFI_STATUS
EFIAPI
PostExecInput (
  OUT WS_POST_STAGE_RECORD *Record
  );
EFI_STATUS
EFIAPI
PostExecUsb (
  OUT WS_POST_STAGE_RECORD *Record
  );
EFI_STATUS
EFIAPI
PostExecNetwork (
  OUT WS_POST_STAGE_RECORD *Record
  );
EFI_STATUS
EFIAPI
PostExecBoot (
  OUT WS_POST_STAGE_RECORD *Record
  );
EFI_STATUS
EFIAPI
PostExecComplete (
  OUT WS_POST_STAGE_RECORD *Record
  );

///
/// Stage execution table (the single source of truth).
///
STATIC CONST WS_POST_STAGE_DESCRIPTOR  mPostStages[] = {
  {
    PostStageEntry,
    WS_POST_STAGE_NAME_ENTRY,
    WS_POST_STAGE_DESC_ENTRY,
    WS_POST_CODE_ENTRY,
    0x00,
    TRUE,
    PostCategorySystem,
    PostExecEntry
  },
  {
    PostStageFirmware,
    WS_POST_STAGE_NAME_FIRMWARE,
    WS_POST_STAGE_DESC_FIRMWARE,
    WS_POST_CODE_FIRMWARE,
    0x01,
    TRUE,
    PostCategorySystem,
    PostExecFirmware
  },
  {
    PostStageCpu,
    WS_POST_STAGE_NAME_CPU,
    WS_POST_STAGE_DESC_CPU,
    WS_POST_CODE_CPU,
    0x02,
    TRUE,
    PostCategoryProcessor,
    PostExecCpu
  },
  {
    PostStageMemory,
    WS_POST_STAGE_NAME_MEMORY,
    WS_POST_STAGE_DESC_MEMORY,
    WS_POST_CODE_MEMORY,
    0x03,
    TRUE,
    PostCategoryMemory,
    PostExecMemory
  },
  {
    PostStagePlatform,
    WS_POST_STAGE_NAME_PLATFORM,
    WS_POST_STAGE_DESC_PLATFORM,
    WS_POST_CODE_PLATFORM,
    0x04,
    TRUE,
    PostCategoryPlatform,
    PostExecPlatform
  },
  {
    PostStagePci,
    WS_POST_STAGE_NAME_PCI,
    WS_POST_STAGE_DESC_PCI,
    WS_POST_CODE_PCI,
    0x05,
    FALSE,
    PostCategoryBus,
    PostExecPci
  },
  {
    PostStageStorage,
    WS_POST_STAGE_NAME_STORAGE,
    WS_POST_STAGE_DESC_STORAGE,
    WS_POST_CODE_STORAGE,
    0x06,
    FALSE,
    PostCategoryStorage,
    PostExecStorage
  },
  {
    PostStageDisplay,
    WS_POST_STAGE_NAME_DISPLAY,
    WS_POST_STAGE_DESC_DISPLAY,
    WS_POST_CODE_DISPLAY,
    0x07,
    FALSE,
    PostCategoryDisplay,
    PostExecDisplay
  },
  {
    PostStageInput,
    WS_POST_STAGE_NAME_INPUT,
    WS_POST_STAGE_DESC_INPUT,
    WS_POST_CODE_INPUT,
    0x08,
    FALSE,
    PostCategoryInput,
    PostExecInput
  },
  {
    PostStageUsb,
    WS_POST_STAGE_NAME_USB,
    WS_POST_STAGE_DESC_USB,
    WS_POST_CODE_USB,
    0x09,
    FALSE,
    PostCategoryUsb,
    PostExecUsb
  },
  {
    PostStageNetwork,
    WS_POST_STAGE_NAME_NETWORK,
    WS_POST_STAGE_DESC_NETWORK,
    WS_POST_CODE_NETWORK,
    0x0A,
    FALSE,
    PostCategoryNetwork,
    PostExecNetwork
  },
  {
    PostStageBoot,
    WS_POST_STAGE_NAME_BOOT,
    WS_POST_STAGE_DESC_BOOT,
    WS_POST_CODE_BOOT,
    0x0B,
    TRUE,
    PostCategoryBoot,
    PostExecBoot
  },
  {
    PostStageComplete,
    WS_POST_STAGE_NAME_COMPLETE,
    WS_POST_STAGE_DESC_COMPLETE,
    WS_POST_CODE_COMPLETE,
    0x0C,
    TRUE,
    PostCategorySystem,
    PostExecComplete
  }
};

#define POST_STAGE_COUNT  (sizeof (mPostStages) / sizeof (mPostStages[0]))

STATIC
BOOLEAN
PostValidateRegistry (
  VOID
  )
{
  UINTN  Index;

  if ((POST_STAGE_COUNT != PostStageCount) ||
      (POST_STAGE_COUNT == 0) ||
      (POST_STAGE_COUNT > WS_POST_MAX_STAGES)) {
    return FALSE;
  }

  for (Index = 0; Index < POST_STAGE_COUNT; Index++) {
    if ((mPostStages[Index].Stage != (WS_POST_STAGE)Index) ||
        (mPostStages[Index].Order != (UINT8)Index) ||
        (mPostStages[Index].Name == NULL) ||
        (mPostStages[Index].Description == NULL) ||
        (mPostStages[Index].Execute == NULL) ||
        (mPostStages[Index].Category >= PostCategoryCount)) {
      return FALSE;
    }
  }

  return TRUE;
}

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
  return (BOOLEAN)(Stage < PostStageCount);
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
  return (BOOLEAN)(Result < PostResultCount);
}

/**
  Record a POST stage result.

  @param[in] Record  The stage record to record.

  @retval EFI_SUCCESS            Result recorded successfully.
  @retval EFI_INVALID_PARAMETER  Stage or Result is invalid.
  @retval EFI_OUT_OF_RESOURCES   POST stage count exceeds WS_POST_MAX_STAGES.
**/
STATIC
EFI_STATUS
PostRecordStage (
  IN CONST WS_POST_STAGE_RECORD  *Record
  )
{
  if ((Record == NULL) ||
      !PostIsValidStage (Record->Stage) ||
      !PostIsValidResult (Record->Result)) {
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

  Returns the worst result across all stages. Priority chain
  (worst to best):

    ERROR > WARNING > UNAVAILABLE > SKIPPED > NOT_PERFORMED > PASS

  @param[in] Current  The current overall result.
  @param[in] New      The new stage result.

  @retval WS_POST_RESULT  The combined result.
**/
STATIC
WS_POST_RESULT
PostCombineResults (
  IN WS_POST_RESULT  Current,
  IN WS_POST_RESULT  New
  )
{
  STATIC CONST UINT8  mPriority[PostResultCount] = {
    0,  // PostResultPass
    4,  // PostResultWarning
    5,  // PostResultError
    2,  // PostResultSkipped
    3,  // PostResultUnavailable
    1   // PostResultNotPerformed
  };

  UINT8  CurrentPri;
  UINT8  NewPri;

  if (!PostIsValidResult (Current) || !PostIsValidResult (New)) {
    return PostResultError;
  }

  CurrentPri = mPriority[Current];
  NewPri     = mPriority[New];

  return (NewPri > CurrentPri) ? New : Current;
}

/**
  Update statistics after a stage completes.

  @param[in] Record  The completed stage record.
  @param[in] Desc    The stage descriptor.
**/
STATIC
VOID
PostUpdateStatistics (
  IN CONST WS_POST_STAGE_RECORD      *Record,
  IN CONST WS_POST_STAGE_DESCRIPTOR  *Desc
  )
{
  if ((Record == NULL) || (Desc == NULL)) {
    return;
  }

  mPostContext.Stats.StagesExecuted++;

  switch (Record->Result) {
    case PostResultPass:
      mPostContext.Stats.PassCount++;
      break;

    case PostResultWarning:
      mPostContext.Stats.WarningCount++;
      break;

    case PostResultError:
      mPostContext.Stats.ErrorCount++;
      break;

    case PostResultSkipped:
      mPostContext.Stats.SkippedCount++;
      break;

    case PostResultUnavailable:
      mPostContext.Stats.UnavailableCount++;
      break;

    case PostResultNotPerformed:
      mPostContext.Stats.NotPerformedCount++;
      break;

    default:
      break;
  }

  if (Desc->Required && (Record->Result == PostResultError)) {
    mPostContext.Stats.RequiredFailures++;
  }

  if (!Desc->Required && (Record->Result == PostResultError)) {
    mPostContext.Stats.OptionalFailures++;
  }

  if (Record->DurationUs > mPostContext.Stats.SlowestStageUs) {
    mPostContext.Stats.SlowestStageUs = Record->DurationUs;
    mPostContext.Stats.SlowestStage   = Record->Stage;
  }

  if ((Record->DurationUs > 0) &&
      ((mPostContext.Stats.FastestStageUs == 0) ||
       (Record->DurationUs < mPostContext.Stats.FastestStageUs))) {
    mPostContext.Stats.FastestStageUs = Record->DurationUs;
    mPostContext.Stats.FastestStage   = Record->Stage;
  }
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
  UINTN  Index;

  for (Index = 0; Index < POST_STAGE_COUNT; Index++) {
    if (mPostStages[Index].Stage == Stage) {
      return mPostStages[Index].Name;
    }
  }

  return L"UNKNOWN";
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
    case PostResultPass:
      return WS_POST_RESULT_NAME_PASS;

    case PostResultWarning:
      return WS_POST_RESULT_NAME_WARNING;

    case PostResultError:
      return WS_POST_RESULT_NAME_ERROR;

    case PostResultSkipped:
      return WS_POST_RESULT_NAME_SKIPPED;

    case PostResultUnavailable:
      return WS_POST_RESULT_NAME_UNAVAILABLE;

    case PostResultNotPerformed:
      return WS_POST_RESULT_NAME_NOT_PERFORMED;

    default:
      return L"UNKNOWN";
  }
}

/**
  Get a human-readable name for a POST mode.

  @param[in] Mode  The POST mode.

  @retval CONST CHAR16*  Name of the mode, or L"UNKNOWN" if invalid.
**/
CONST CHAR16 *
PostGetModeName (
  IN WS_POST_MODE  Mode
  )
{
  switch (Mode) {
    case PostModeQuick:
      return L"QUICK";

    case PostModeNormal:
      return L"NORMAL";

    case PostModeExtended:
      return L"EXTENDED";

    case PostModeDiagnostic:
      return L"DIAGNOSTIC";

    default:
      return L"UNKNOWN";
  }
}

/**
  Get a human-readable name for a stage category.

  @param[in] Category  The stage category.

  @retval CONST CHAR16*  Name of the category, or L"UNKNOWN" if invalid.
**/
CONST CHAR16 *
PostGetCategoryName (
  IN WS_POST_STAGE_CATEGORY  Category
  )
{
  switch (Category) {
    case PostCategorySystem:
      return WS_POST_CATEGORY_NAME_SYSTEM;

    case PostCategoryProcessor:
      return WS_POST_CATEGORY_NAME_PROCESSOR;

    case PostCategoryMemory:
      return WS_POST_CATEGORY_NAME_MEMORY;

    case PostCategoryPlatform:
      return WS_POST_CATEGORY_NAME_PLATFORM;

    case PostCategoryBus:
      return WS_POST_CATEGORY_NAME_BUS;

    case PostCategoryStorage:
      return WS_POST_CATEGORY_NAME_STORAGE;

    case PostCategoryDisplay:
      return WS_POST_CATEGORY_NAME_DISPLAY;

    case PostCategoryInput:
      return WS_POST_CATEGORY_NAME_INPUT;

    case PostCategoryUsb:
      return WS_POST_CATEGORY_NAME_USB;

    case PostCategoryNetwork:
      return WS_POST_CATEGORY_NAME_NETWORK;

    case PostCategoryBoot:
      return WS_POST_CATEGORY_NAME_BOOT;

    default:
      return L"UNKNOWN";
  }
}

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
  )
{
  UINTN  Index;

  if (Descriptor == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *Descriptor = NULL;

  for (Index = 0; Index < POST_STAGE_COUNT; Index++) {
    if (mPostStages[Index].Stage == Stage) {
      *Descriptor = &mPostStages[Index];
      return EFI_SUCCESS;
    }
  }

  return EFI_NOT_FOUND;
}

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
  )
{
  return WsPostManagerInitializeMode (PostModeNormal);
}

/**
  Initialize the POST Manager with a specific mode.

  @param[in] Mode  The POST execution mode.

  @retval EFI_SUCCESS          POST sequence completed.
  @retval EFI_ALREADY_STARTED  POST Manager is already initialized.
  @retval EFI_INVALID_PARAMETER Mode is invalid.
  @retval EFI_COMPROMISED_DATA Stage registry is inconsistent.
  @retval EFI_OUT_OF_RESOURCES Stage count exceeds WS_POST_MAX_STAGES.
**/
EFI_STATUS
EFIAPI
WsPostManagerInitializeMode (
  IN WS_POST_MODE  Mode
  )
{
  EFI_STATUS                   Status;
  UINTN                        Index;
  CONST WS_POST_STAGE_DESCRIPTOR  *Desc;
  WS_POST_STAGE_RECORD         Record;
  WS_POST_HISTORY_LOG          PreviousLog;
  WS_POST_HISTORY_ENTRY        PreviousEntry;
  UINT64                       PostStartUs;
  UINT64                       PostEndUs;
  UINT64                       AnimationStartUs;
  UINT64                       AnimationEndUs;
  UINT64                       AnimationDelayUs;

  if (mPostContext.Initialized) {
    return EFI_ALREADY_STARTED;
  }

  if (Mode >= PostModeCount) {
    return EFI_INVALID_PARAMETER;
  }

  if (!PostValidateRegistry ()) {
    return EFI_COMPROMISED_DATA;
  }

  ZeroMem (&mPostContext, sizeof (mPostContext));
  mPostManagerExecuting = FALSE;

  mPostContext.Version       = (WS_POST_MANAGER_VERSION_MAJOR << 16) |
                               WS_POST_MANAGER_VERSION_MINOR;
  mPostContext.OverallResult = PostResultPass;
  mPostContext.Mode          = Mode;

  PostDisplaySetMode (Mode);

  //
  // Resolve the platform identity before drawing the banner.
  //
  PostPlatformDetectName ();

  //
  // Initialize logger and register the display event handler.
  //
  PostLoggerInit (
    PostLogLevelTrace,
    WS_LOG_DEST_DEBUG | WS_LOG_DEST_MEMORY | WS_LOG_DEST_SERIAL
    );

  Status = PostDisplayRegisterEventHandler ();
  if (EFI_ERROR (Status)) {
    DEBUG ((
      DEBUG_WARN,
      "[NA] POST display event bridge registration failed: %r\n",
      Status
      ));
  }

  //
  // Load the most recent validated run for per-stage comparison.
  //
  PostDisplaySetPreviousResults (NULL, 0);
  ZeroMem (&PreviousLog, sizeof (PreviousLog));
  Status = PostHistoryLoad (&PreviousLog);
  if (!EFI_ERROR (Status) && (PreviousLog.Count != 0)) {
    Status = PostHistoryGetEntry (0, &PreviousEntry);
    if (!EFI_ERROR (Status) &&
        (PreviousEntry.StageCount <= WS_POST_MAX_STAGES)) {
      PostDisplaySetPreviousResults (
        PreviousEntry.Stages,
        PreviousEntry.StageCount
        );
    } else {
      DEBUG ((
        DEBUG_WARN,
        "[NA] Previous POST comparison unavailable: history entry invalid (%r)\n",
        EFI_ERROR (Status) ? Status : EFI_COMPROMISED_DATA
        ));
    }
  } else if ((Status != EFI_NOT_FOUND) && EFI_ERROR (Status)) {
    DEBUG ((
      DEBUG_WARN,
      "[NA] Previous POST comparison unavailable: history load failed (%r)\n",
      Status
      ));
  }

  PostDisplayBanner ();

  PostManagerEmitEvent (
    PostEventModeChanged,
    PostStageEntry,
    PostResultPass,
    WS_POST_CODE_ENTRY,
    PostGetModeName (Mode)
    );

  PostManagerEmitEvent (
    PostEventStarted,
    PostStageEntry,
    PostResultNotPerformed,
    WS_POST_CODE_ENTRY,
    L"POST sequence started"
    );

  PostStartUs = PostGetTimeUs ();
  mPostManagerExecuting = TRUE;

  //
  // Execute all stages from the validated registry.
  //
  for (Index = 0; Index < POST_STAGE_COUNT; Index++) {
    Desc = &mPostStages[Index];

    DEBUG ((
      DEBUG_INFO,
      "[NA] POST stage start: %s (code %02x)\n",
      Desc->Name,
      Desc->PostCode
      ));

    if ((Desc->Stage != PostStageEntry) &&
        (Desc->Stage != PostStageComplete)) {
      PostDisplayStageHeader (
        (UINT8)Index,
        Desc->Name,
        Desc->PostCode
        );
    }

    PostManagerEmitEvent (
      PostEventStageStarted,
      Desc->Stage,
      PostResultNotPerformed,
      Desc->PostCode,
      Desc->Name
      );

    ZeroMem (&Record, sizeof (Record));

    Record.Stage    = Desc->Stage;
    Record.Result   = PostResultNotPerformed;
    Record.PostCode = Desc->PostCode;
    Record.Required = Desc->Required;
    Record.Category = Desc->Category;

    //
    // QUICK mode skips optional hardware probes but records the skipped
    // stages explicitly so the summary cannot imply that they passed.
    //
    if ((Mode == PostModeQuick) && !Desc->Required) {
      Record.Result     = PostResultSkipped;
      Record.StatusCode = EFI_SUCCESS;

      UnicodeSPrint (
        Record.Detail,
        sizeof (Record.Detail),
        L"Skipped in QUICK mode"
        );

      Status = EFI_SUCCESS;
    } else {
      AnimationStartUs = PostDisplayGetAnimationDelayUs ();
      Status = Desc->Execute (&Record);
      AnimationEndUs = PostDisplayGetAnimationDelayUs ();
      if ((AnimationEndUs >= AnimationStartUs) && (Record.DurationUs != 0)) {
        AnimationDelayUs = AnimationEndUs - AnimationStartUs;
        Record.DurationUs = (AnimationDelayUs < Record.DurationUs)
                              ? Record.DurationUs - AnimationDelayUs
                              : 0;
      }

      if (EFI_ERROR (Status)) {
        Record.Stage      = Desc->Stage;
        Record.Result     = PostResultError;
        Record.StatusCode = Status;
      }
    }

    //
    // Restore descriptor-owned fields in case a stage implementation
    // accidentally modified them.
    //
    Record.Stage    = Desc->Stage;
    Record.PostCode = Desc->PostCode;
    Record.Required = Desc->Required;
    Record.Category = Desc->Category;

    //
    // Preserve a stage-provided detail string, but ensure it is terminated.
    //
    Record.Detail[ARRAY_SIZE (Record.Detail) - 1] = L'\0';

    Status = PostRecordStage (&Record);
    if (EFI_ERROR (Status)) {
      mPostManagerExecuting = FALSE;
      PostDisplayUnregisterEventHandler ();
      return Status;
    }

    PostUpdateStatistics (&Record, Desc);
    DEBUG ((
      DEBUG_INFO,
      "[NA] POST stage done: %s result %u required %u (%Lu us)\n",
      Desc->Name,
      Record.Result,
      Desc->Required,
      Record.DurationUs
      ));

    if (Desc->Required && (Record.Result == PostResultError)) {
      mPostContext.RequiredStageFailed = TRUE;
    }

    if (Record.Result == PostResultWarning) {
      mPostContext.HasWarnings = TRUE;
    }

    if (Record.Result == PostResultUnavailable) {
      mPostContext.HasUnavailable = TRUE;
    }

    //
    // Optional stage errors remain errors in their records and statistics,
    // but affect the overall result as warnings.
    //
    if (!Desc->Required && (Record.Result == PostResultError)) {
      mPostContext.HasWarnings = TRUE;

      mPostContext.OverallResult = PostCombineResults (
                                     mPostContext.OverallResult,
                                     PostResultWarning
                                     );
    } else {
      mPostContext.OverallResult = PostCombineResults (
                                     mPostContext.OverallResult,
                                     Record.Result
                                     );
    }

    //
    // Publish only after the stage record and aggregate statistics have
    // accepted the result.
    //
    PostDisplayStageResult (
      (UINT8)Index,
      Record.PostCode,
      Desc->Name,
      Record.Result,
      Record.DurationUs
      );

    PostManagerEmitEvent (
      PostEventStageCompleted,
      Record.Stage,
      Record.Result,
      Record.PostCode,
      Record.Detail
      );

    if (Record.Result == PostResultWarning) {
      PostManagerEmitEvent (
        PostEventWarning,
        Record.Stage,
        Record.Result,
        Record.PostCode,
        Record.Detail
        );
    } else if (Record.Result == PostResultError) {
      PostManagerEmitEvent (
        PostEventError,
        Record.Stage,
        Record.Result,
        Record.PostCode,
        Record.Detail
        );
    }
  }

  PostEndUs = PostGetTimeUs ();
  mPostManagerExecuting = FALSE;

  if (PostEndUs >= PostStartUs) {
    mPostContext.TotalDurationUs = PostEndUs - PostStartUs;
  } else {
    mPostContext.TotalDurationUs = 0;
  }

  mPostContext.Stats.TotalDurationUs = mPostContext.TotalDurationUs;

  DEBUG ((
    DEBUG_INFO,
    "[NA] POST complete: %u stages, overall %u, duration %Lu us\n",
    mPostContext.Stats.StagesExecuted,
    mPostContext.OverallResult,
    mPostContext.TotalDurationUs
    ));

  //
  // Mark initialized before emitting completion so event handlers can query
  // the final context. Preserve UNAVAILABLE and SKIPPED outcomes.
  //
  mPostContext.Initialized = TRUE;

  PostManagerEmitEvent (
    PostEventCompleted,
    PostStageComplete,
    mPostContext.OverallResult,
    WS_POST_CODE_COMPLETE,
    L"POST sequence completed"
    );

  //
  // Print the summary appropriate to the selected mode.
  //
  if (Mode == PostModeQuick) {
    PostDisplayCompactSummary (&mPostContext);
  } else {
    PostDisplaySummary (&mPostContext);
  }

  //
  // Persist the result history on a best-effort basis.
  //
  Status = PostHistorySave (&mPostContext);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_WARN, "[NA] POST history was not persisted: %r\n", Status));
  }

  return EFI_SUCCESS;
}

/**
  Reset the POST Manager, returning it to an uninitialized state.

  @retval EFI_SUCCESS  POST Manager reset successfully.
**/
EFI_STATUS
EFIAPI
WsPostManagerReset (
  VOID
  )
{
  PostDisplayUnregisterEventHandler ();
  mPostManagerExecuting = FALSE;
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

  CopyMem (
    Context,
    &mPostContext,
    sizeof (WS_POST_MANAGER_CONTEXT)
    );

  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
WsPostManagerGetMode (
  OUT WS_POST_MODE  *Mode
  )
{
  if (Mode == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (!mPostManagerExecuting) {
    return EFI_NOT_READY;
  }

  *Mode = mPostContext.Mode;
  return EFI_SUCCESS;
}