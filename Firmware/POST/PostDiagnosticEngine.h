/** @file
 *  POST diagnostic execution helpers.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#ifndef WS_POST_DIAGNOSTIC_ENGINE_H_
#define WS_POST_DIAGNOSTIC_ENGINE_H_

#include <Uefi.h>
#include "WsPostManager.h"

#define WS_POST_DIAGNOSTIC_BURNIN_MAX_RUNS  16

typedef struct {
  UINTN RequestedRuns;
  UINTN CompletedRuns;
  UINTN PassedRuns;
  UINTN FailedRuns;
  BOOLEAN Aborted;
  UINT64 MinDurationUs;
  UINT64 MaxDurationUs;
  UINT64 AverageDurationUs;
  UINTN FirstFailureRun;
  UINT8 FirstFailureStage;
  UINT8 FirstFailurePostCode;
} WS_POST_BURNIN_RESULT;

EFI_STATUS
EFIAPI
PostDiagnosticBurnInDetailed (
  IN  WS_POST_MODE Mode,
  IN  UINTN RunCount,
  OUT WS_POST_BURNIN_RESULT *Result
  );

EFI_STATUS
EFIAPI
PostDiagnosticBurnIn (
  IN  WS_POST_MODE Mode,
  IN  UINTN RunCount,
  OUT UINTN *PassedRuns,
  OUT UINTN *FailedRuns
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
  Print burn-in summary with styled frame and statistics.

  @param[in] Result  The burn-in result structure.
**/
VOID
PostDisplayBurnInSummary (
  IN CONST WS_POST_BURNIN_RESULT *Result
  );

#endif /* WS_POST_DIAGNOSTIC_ENGINE_H_ */
