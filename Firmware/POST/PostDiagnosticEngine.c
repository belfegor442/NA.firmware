/** @file
 *  POST diagnostic execution helpers.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/BaseMemoryLib.h>

#include "PostDiagnosticEngine.h"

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
  Result->FirstFailureRun = 0;
  TotalDuration = 0;

  for (Run = 0; Run < RunCount; Run++) {
    WsPostManagerReset ();
    Status = WsPostManagerInitializeMode (Mode);
    if (EFI_ERROR (Status)) {
      Result->Aborted = TRUE;
      return EFI_ABORTED;
    }

    Status = WsPostManagerGetContext (&Context);
    if (EFI_ERROR (Status)) {
      Result->Aborted = TRUE;
      return Status;
    }

    Result->CompletedRuns++;
    TotalDuration += Context.TotalDurationUs;
    if (Result->CompletedRuns == 1 || Context.TotalDurationUs < Result->MinDurationUs) {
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
            Result->FirstFailureStage = (UINT8)Context.Stages[StageIndex].Stage;
            Result->FirstFailurePostCode = Context.Stages[StageIndex].PostCode;
            break;
          }
        }
      }
    } else {
      Result->PassedRuns++;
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
