/** @file

* POST diagnostic execution helpers.
*
* Public interface for detailed burn-in execution and aggregate
* strict PASS/non-PASS reporting.
*
* SPDX-License-Identifier: BSD-2-Clause-Patent
  */

#ifndef WS_POST_DIAGNOSTIC_ENGINE_H_
#define WS_POST_DIAGNOSTIC_ENGINE_H_

#include <Uefi.h>

#include "WsPostManager.h"
#include "PostDiagnosticTypes.h"

/**
Execute repeated POST runs and collect aggregate diagnostic results.

@param[in]  Mode      POST execution mode.
@param[in]  RunCount  Number of requested runs.
@param[out] Result    Receives the aggregate results.

@retval EFI_SUCCESS           All requested runs completed.
@retval EFI_ABORTED           Execution was cancelled by the operator.
@retval EFI_INVALID_PARAMETER A required argument is invalid.
@retval Others                A POST manager operation failed.
**/
EFI_STATUS
EFIAPI
PostDiagnosticBurnInDetailed (
IN  WS_POST_MODE          Mode,
IN  UINTN                 RunCount,
OUT WS_POST_BURNIN_RESULT *Result
);

/**
Execute repeated POST runs and return the pass/fail totals.

@param[in]  Mode       POST execution mode.
@param[in]  RunCount   Number of requested runs.
@param[out] PassedRuns Number of runs that passed.
@param[out] FailedRuns Number of completed runs whose result was not PASS.

@retval EFI_SUCCESS           All requested runs completed.
@retval EFI_ABORTED           Execution was cancelled by the operator.
@retval EFI_INVALID_PARAMETER A required argument is invalid.
@retval Others                A POST manager operation failed.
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
