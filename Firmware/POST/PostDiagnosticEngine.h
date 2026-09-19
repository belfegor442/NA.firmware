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


#endif /* WS_POST_DIAGNOSTIC_ENGINE_H_ */
