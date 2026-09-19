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

#define CHAR_ESC 0x1B

STATIC
BOOLEAN
PostDiagnosticBurnInEscapeRequested (
  VOID
  )
{
  EFI_INPUT_KEY Key;

  if (gST == NULL || gST->ConIn == NULL) {
    return FALSE;
  }

  while (!EFI_ERROR (gST->ConIn->ReadKeyStroke (gST->ConIn, &Key))) {
    if (Key.UnicodeChar == CHAR_ESC || Key.ScanCode == SCAN_ESC) {
      return TRUE;
    }
  }

  return FALSE;
}

EFI_STATUS
EFIAPI
PostDiagnosticBurnInDetailed (
  IN  WS_POST_MODE Mode,
  IN  UINTN RunCount,
  OUT WS_POST_BURNIN_RESULT *Result
  )
{
  EFI_STATUS Status;
  UINTN Run;
  WS_POST_MANAGER_CONTEXT Context;
  UINT64 TotalDuration;

  if (Result == NULL || RunCount == 0 ||
      RunCount > WS_POST_DIAGNOSTIC_BURNIN_MAX_RUNS) {
    return EFI_INVALID_PARAMETER;
  }

  ZeroMem (Result, sizeof (*Result));
  Result->RequestedRuns = RunCount;
  TotalDuration = 0;

  for (Run = 0; Run < RunCount; Run++) {
    if (PostDiagnosticBurnInEscapeRequested ()) {
      Result->Aborted = TRUE;
      return EFI_ABORTED;
    }

    WsPostManagerReset ();
    Status = WsPostManagerInitializeMode (Mode);
    if (EFI_ERROR (Status)) {
      Result->Aborted = TRUE;
      return Status;
    }

    Status = WsPostManagerGetContext (&Context);
    if (EFI_ERROR (Status)) {
      Result->Aborted = TRUE;
      return Status;
    }

    Result->CompletedRuns++;
    TotalDuration += Context.TotalDurationUs;

    if (Result->CompletedRuns == 1 ||
        Context.TotalDurationUs < Result->MinDurationUs) {
      Result->MinDurationUs = Context.TotalDurationUs;
    }
    if (Context.TotalDurationUs > Result->MaxDurationUs) {
      Result->MaxDurationUs = Context.TotalDurationUs;
    }

    if (Context.OverallResult == PostResultError) {
      Result->FailedRuns++;
      if (Result->FirstFailureRun == 0) {
        UINTN StageIndex;

        Result->FirstFailureRun = Run + 1;
        for (StageIndex = 0; StageIndex < Context.StageCount; StageIndex++) {
          if (Context.Stages[StageIndex].Result == PostResultError) {
            Result->FirstFailureStage =
              (UINT8)Context.Stages[StageIndex].Stage;
            Result->FirstFailurePostCode = Context.Stages[StageIndex].PostCode;
            break;
          }
        }
      }

      PostDisplayBurnInRunResult (
        (UINT8)(Run + 1), (UINT8)RunCount,
        PostResultError, Context.TotalDurationUs);
    } else {
      Result->PassedRuns++;
      PostDisplayBurnInRunResult (
        (UINT8)(Run + 1), (UINT8)RunCount,
        PostResultPass, Context.TotalDurationUs);
    }
  }

  if (Result->CompletedRuns != 0) {
    Result->AverageDurationUs = TotalDuration / Result->CompletedRuns;
  }

  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
PostDiagnosticBurnIn (
  IN  WS_POST_MODE Mode,
  IN  UINTN RunCount,
  OUT UINTN *PassedRuns,
  OUT UINTN *FailedRuns
  )
{
  EFI_STATUS Status;
  WS_POST_BURNIN_RESULT Result;

  if (PassedRuns == NULL || FailedRuns == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Status = PostDiagnosticBurnInDetailed (Mode, RunCount, &Result);
  *PassedRuns = Result.PassedRuns;
  *FailedRuns = Result.FailedRuns;
  return Status;
}
