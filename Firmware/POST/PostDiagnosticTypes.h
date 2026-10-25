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

Duration values are expressed in microseconds. FirstFailureRun is
one-based; zero indicates that no failed run was recorded. The stage
and POST code fields are meaningful when a failing stage was identified.
**/
typedef struct {
UINTN   RequestedRuns;
UINTN   CompletedRuns;
UINTN   PassedRuns;
UINTN   FailedRuns;

BOOLEAN Aborted;

UINT64  MinDurationUs;
UINT64  MaxDurationUs;
UINT64  AverageDurationUs;

UINTN   FirstFailureRun;
UINT8   FirstFailureStage;
UINT8   FirstFailurePostCode;
} WS_POST_BURNIN_RESULT;

#endif /* WS_POST_DIAGNOSTIC_TYPES_H_ */
