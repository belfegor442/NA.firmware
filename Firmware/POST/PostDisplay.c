/** @file
 *  POST Display Implementation
 *
 *  Provides visual output functions for the POST sequence.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/UefiLib.h>
#include <Library/PrintLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/TimerLib.h>

#include "WsPostManager.h"

/**
  Print the POST banner.
**/
VOID
PostDisplayBanner (
  VOID
  )
{
  Print (L"\n");
  Print (L"============================================================\n");
  Print (L"                     WS.firmware POST\n");
  Print (L"============================================================\n\n");
}

/**
  Print a stage header line.

  @param[in] StageNumber  Two-digit stage number.
  @param[in] Name         Stage name.
**/
VOID
PostDisplayStageHeader (
  IN UINT8        StageNumber,
  IN CONST CHAR16 *Name
  )
{
  Print (L"[%02d] %s\n", StageNumber, Name);
}

/**
  Print a detail line with label and value.

  @param[in] Label  Detail label.
  @param[in] Value  Detail value.
**/
VOID
PostDisplayDetail (
  IN CONST CHAR16 *Label,
  IN CONST CHAR16 *Value
  )
{
  UINTN  LabelLen;
  UINTN  Index;
  UINTN  PadLen;

  Print (L"     ");
  Print (L"%s", Label);

  LabelLen = StrLen (Label);
  PadLen = (LabelLen < 26) ? (26 - LabelLen) : 1;
  for (Index = 0; Index < PadLen; Index++) {
    Print (L".");
  }

  Print (L" %s\n", Value);
}

/**
  Print a detail line with label and integer value.

  @param[in] Label  Detail label.
  @param[in] Value  Integer value.
**/
VOID
PostDisplayDetailInt (
  IN CONST CHAR16 *Label,
  IN UINT64        Value
  )
{
  CHAR16  ValueStr[32];

  UnicodeSPrint (ValueStr, sizeof (ValueStr), L"%lu", Value);
  PostDisplayDetail (Label, ValueStr);
}

/**
  Print stage result and duration.

  @param[in] Result     Stage result.
  @param[in] DurationUs Duration in microseconds.
**/
VOID
PostDisplayResult (
  IN WS_POST_RESULT Result,
  IN UINT64         DurationUs
  )
{
  CHAR16  DurationStr[32];

  if (DurationUs >= 1000000) {
    UnicodeSPrint (
      DurationStr,
      sizeof (DurationStr),
      L"%u.%03u s",
      (UINT32)(DurationUs / 1000000),
      (UINT32)((DurationUs % 1000000) / 1000)
      );
  } else if (DurationUs >= 1000) {
    UnicodeSPrint (
      DurationStr,
      sizeof (DurationStr),
      L"%u.%02u ms",
      (UINT32)(DurationUs / 1000),
      (UINT32)((DurationUs % 1000) / 10)
      );
  } else {
    UnicodeSPrint (
      DurationStr,
      sizeof (DurationStr),
      L"%u us",
      (UINT32)DurationUs
      );
  }

  PostDisplayDetail (L"Result", PostGetResultName (Result));
  Print (L"     Duration: %s\n\n", DurationStr);
}

/**
  Print the POST summary.

  @param[in] Context  The POST manager context.
**/
VOID
PostDisplaySummary (
  IN WS_POST_MANAGER_CONTEXT *Context
  )
{
  UINT32  PassCount;
  UINT32  WarningCount;
  UINT32  ErrorCount;
  UINT32  SkippedCount;
  UINT32  UnavailableCount;
  UINT32  NotPerformedCount;
  UINTN   Index;
  CHAR16  TotalStr[32];

  PassCount         = 0;
  WarningCount      = 0;
  ErrorCount        = 0;
  SkippedCount      = 0;
  UnavailableCount  = 0;
  NotPerformedCount = 0;

  for (Index = 0; Index < Context->StageCount; Index++) {
    switch (Context->Stages[Index].Result) {
      case PostResultPass:         PassCount++;         break;
      case PostResultWarning:      WarningCount++;      break;
      case PostResultError:        ErrorCount++;        break;
      case PostResultSkipped:      SkippedCount++;      break;
      case PostResultUnavailable:  UnavailableCount++;  break;
      case PostResultNotPerformed: NotPerformedCount++; break;
      default: break;
    }
  }

  if (Context->TotalDurationUs >= 1000000) {
    UnicodeSPrint (
      TotalStr,
      sizeof (TotalStr),
      L"%u.%03u s",
      (UINT32)(Context->TotalDurationUs / 1000000),
      (UINT32)((Context->TotalDurationUs % 1000000) / 1000)
      );
  } else {
    UnicodeSPrint (
      TotalStr,
      sizeof (TotalStr),
      L"%u.%03u ms",
      (UINT32)(Context->TotalDurationUs / 1000),
      (UINT32)(Context->TotalDurationUs % 1000)
      );
  }

  Print (L"============================================================\n");
  Print (L"POST SUMMARY\n");
  Print (L"============================================================\n\n");

  for (Index = 0; Index < Context->StageCount; Index++) {
    Print (
      L"%-16s %s\n",
      PostGetStageName (Context->Stages[Index].Stage),
      PostGetResultName (Context->Stages[Index].Result)
      );
  }

  Print (L"\n------------------------------------------------------------\n");
  Print (L"Overall Result: %s\n", PostGetResultName (Context->OverallResult));
  Print (
    L"Stages: %u PASS / %u WARNING / %u ERROR / %u SKIPPED / %u UNAVAILABLE / %u NOT PERFORMED\n",
    PassCount,
    WarningCount,
    ErrorCount,
    SkippedCount,
    UnavailableCount,
    NotPerformedCount
    );
  Print (L"Duration: %s\n", TotalStr);
  Print (L"------------------------------------------------------------\n\n");
}

/**
  Get current time in microseconds using performance counter.

  @retval UINT64  Time in microseconds.
**/
UINT64
PostGetTimeUs (
  VOID
  )
{
  UINT64  Counter;
  UINT64  StartValue;
  UINT64  EndValue;
  UINT64  Frequency;

  Counter   = GetPerformanceCounter ();
  Frequency = GetPerformanceCounterProperties (&StartValue, &EndValue);

  if (Frequency == 0) {
    return 0;
  }

  return DivU64x32 (MultU64x32 (Counter - StartValue, 1000000), (UINT32)Frequency);
}
