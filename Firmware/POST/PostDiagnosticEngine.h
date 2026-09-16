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

/**
  Execute a complete POST run repeatedly for diagnostic/burn-in testing.

  The manager is reset between runs. The final run remains available through
  WsPostManagerGetContext().

  @param[in]  Mode       POST mode to use for each run.
  @param[in]  RunCount   Number of complete POST runs (1..16).
  @param[out] PassedRuns Number of runs that completed without an ERROR.
  @param[out] FailedRuns Number of runs containing an ERROR result.

  @retval EFI_SUCCESS            All requested runs completed.
  @retval EFI_INVALID_PARAMETER  Invalid arguments.
  @retval EFI_ABORTED            A POST run could not be initialized.
**/
EFI_STATUS
EFIAPI
PostDiagnosticBurnIn (
  IN  WS_POST_MODE Mode,
  IN  UINTN        RunCount,
  OUT UINTN        *PassedRuns,
  OUT UINTN        *FailedRuns
  );

#endif /* WS_POST_DIAGNOSTIC_ENGINE_H_ */
