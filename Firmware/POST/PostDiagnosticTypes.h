/** @file

* Shared POST diagnostic data types.
*
* Defines the result structure used to report POST burn-in execution
* statistics, cancellation state, and first-failure details.
*
* SPDX-License-Identifier: BSD-2-Clause-Patent
  */

#ifndef WS_POST_DIAGNOSTIC_TYPES_H_
#define WS_POST_DIAGNOSTIC_TYPES_H_

#include <Uefi.h>

#define WS_POST_DIAGNOSTIC_BURNIN_MAX_RUNS  16

/**
Aggregated results from a POST burn-in execution.

Duration values are expressed in microseconds. PassedRuns counts only
PostResultPass outcomes; FailedRuns counts every completed non-PASS outcome,
including warnings, skipped checks, unavailable checks, and checks not performed.
FirstFailureRun is one-based and records the first run with an actual error.
**/
typedef struct {
UINTN   RequestedRuns;
UINTN   CompletedRuns;
UINTN   PassedRuns;
UINTN   FailedRuns;  // Completed runs whose overall result was not PASS.

BOOLEAN Aborted;

UINT64  MinDurationUs;
UINT64  MaxDurationUs;
UINT64  AverageDurationUs;

UINTN   FirstFailureRun;
UINT8   FirstFailureStage;
UINT8   FirstFailurePostCode;
} WS_POST_BURNIN_RESULT;

#endif /* WS_POST_DIAGNOSTIC_TYPES_H_ */
