/** @file
 *  POST diagnostic execution helpers.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>

#include <Library/BaseMemoryLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>

#include "PostDiagnosticEngine.h"
#include "PostDisplay.h"

#define CHAR_ESC  0x1B

STATIC
BOOLEAN
PostDiagnosticBurnInEscapeRequested (
  VOID
  )
{
  EFI_INPUT_KEY Key;
  EFI_STATUS    Status;

  if ((gST == NULL) ||
      (gST->ConIn == NULL) ||
      (gST->ConIn->ReadKeyStroke == NULL)) {
    return FALSE;
  }

  //
  // Drain pending keystrokes so that an earlier non-ESC key does not
  // prevent a subsequent ESC from cancelling the burn-in test.
  //
  while (TRUE) {
    Status = gST->ConIn->ReadKeyStroke (gST->ConIn, &Key);
    if (EFI_ERROR (Status)) {
      break;
    }

    if ((Key.UnicodeChar == CHAR_ESC) || (Key.ScanCode == SCAN_ESC)) {
      return TRUE;
    }
  }

  return FALSE;
}

/**
Execute repeated POST runs and collect aggregate results.

@param[in]  Mode      POST execution mode.
@param[in]  RunCount  Number of requested runs.
@param[out] Result    Receives the aggregate burn-in results.

@retval EFI_SUCCESS           All requested runs completed.
@retval EFI_ABORTED           Execution was cancelled by the operator.
@retval EFI_INVALID_PARAMETER An argument is invalid.
@retval Others                A POST manager operation failed.
**/
EFI_STATUS
EFIAPI
PostDiagnosticBurnInDetailed (
IN  WS_POST_MODE          Mode,
IN  UINTN                 RunCount,
OUT WS_POST_BURNIN_RESULT *Result
)
{
EFI_STATUS               Status;
UINTN                    Run;
UINTN                    StageIndex;
WS_POST_MANAGER_CONTEXT  Context;
UINT64                   TotalDuration;

if (Result == NULL) {
return EFI_INVALID_PARAMETER;
}

ZeroMem (Result, sizeof (*Result));

if ((Mode >= PostModeCount) ||
(RunCount == 0) ||
(RunCount > WS_POST_DIAGNOSTIC_BURNIN_MAX_RUNS))
{
return EFI_INVALID_PARAMETER;
}

Result->RequestedRuns = RunCount;
TotalDuration = 0;

for (Run = 0; Run < RunCount; Run++) {
  if (PostDiagnosticBurnInEscapeRequested ()) {
    Result->Aborted = TRUE;
    break;
  }

  ZeroMem (&Context, sizeof (Context));

  WsPostManagerReset ();

  Status = WsPostManagerInitializeMode (Mode);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = WsPostManagerGetContext (&Context);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Result->CompletedRuns++;
  TotalDuration += Context.TotalDurationUs;

  if ((Result->CompletedRuns == 1) ||
      (Context.TotalDurationUs < Result->MinDurationUs)) {
    Result->MinDurationUs = Context.TotalDurationUs;
  }

  if (Context.TotalDurationUs > Result->MaxDurationUs) {
    Result->MaxDurationUs = Context.TotalDurationUs;
  }

  if (Context.OverallResult != PostResultPass) {
    Result->FailedRuns++;

    if ((Context.OverallResult == PostResultError) &&
        (Result->FirstFailureRun == 0)) {
      Result->FirstFailureRun = Run + 1;

      for (StageIndex = 0; StageIndex < Context.StageCount; StageIndex++) {
        if (Context.Stages[StageIndex].Result == PostResultError) {
          Result->FirstFailureStage =
            (UINT8)Context.Stages[StageIndex].Stage;
          Result->FirstFailurePostCode =
            Context.Stages[StageIndex].PostCode;
          break;
        }
      }
    }

    PostDisplayBurnInRunResult (
      (UINT8)(Run + 1),
      (UINT8)RunCount,
      Context.OverallResult,
      Context.TotalDurationUs
      );
  } else {
    Result->PassedRuns++;

    PostDisplayBurnInRunResult (
      (UINT8)(Run + 1),
      (UINT8)RunCount,
      PostResultPass,
      Context.TotalDurationUs
      );
  }
}

if (Result->CompletedRuns > 0) {
Result->AverageDurationUs =
TotalDuration / Result->CompletedRuns;
}

if (Result->Aborted) {
return EFI_ABORTED;
}

return EFI_SUCCESS;
}

/**
Execute repeated POST runs and return the pass/fail totals.

@param[in]  Mode       POST execution mode.
@param[in]  RunCount   Number of requested runs.
@param[out] PassedRuns Number of runs that passed.
@param[out] FailedRuns Number of runs that failed.

@retval EFI_SUCCESS           All requested runs completed.
@retval EFI_ABORTED           Execution was cancelled by the operator.
@retval EFI_INVALID_PARAMETER An argument is invalid.
@retval Others                A POST manager operation failed.
**/
EFI_STATUS
EFIAPI
PostDiagnosticBurnIn (
IN  WS_POST_MODE Mode,
IN  UINTN        RunCount,
OUT UINTN        *PassedRuns,
OUT UINTN        *FailedRuns
)
{
EFI_STATUS           Status;
WS_POST_BURNIN_RESULT Result;

if ((PassedRuns == NULL) || (FailedRuns == NULL)) {
return EFI_INVALID_PARAMETER;
}

*PassedRuns = 0;
*FailedRuns = 0;
ZeroMem (&Result, sizeof (Result));

Status = PostDiagnosticBurnInDetailed (Mode, RunCount, &Result);

*PassedRuns = Result.PassedRuns;
*FailedRuns = Result.FailedRuns;

return Status;
}