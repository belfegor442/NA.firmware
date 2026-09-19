/** @file Shared POST diagnostic data types. */
#ifndef WS_POST_DIAGNOSTIC_TYPES_H_
#define WS_POST_DIAGNOSTIC_TYPES_H_

#include <Uefi.h>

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

#endif
