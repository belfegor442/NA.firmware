/** @file
 *  POST Display Implementation
 *
 *  Provides visual output functions for the POST sequence.
 *  Supports normal, verbose, and compact display modes.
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

#define WS_DISPLAY_LINE_WIDTH  64

/**
  Print a horizontal line.
**/
STATIC
VOID
PostDisplayLine (
  IN CHAR16 Char
  )
{
  UINTN Index;
  for (Index = 0; Index < WS_DISPLAY_LINE_WIDTH; Index++) {
    Print (L"%c", Char);
  }
  Print (L"\n");
}

/**
  Print the POST banner.
**/
VOID
PostDisplayBanner (
  VOID
  )
{
  Print (L"\n");
  PostDisplayLine (L'=');
  Print (L"                     WS.firmware POST\n");
  Print (L"                   v%d.%d.%d DXE Phase\n",
    WS_POST_MANAGER_VERSION_MAJOR,
    WS_POST_MANAGER_VERSION_MINOR,
    0);
  PostDisplayLine (L'=');
  Print (L"\n");
}

/**
  Print a stage header line.

  @param[in] StageNumber  Two-digit stage number.
  @param[in] Name         Stage name.
  @param[in] PostCode     POST code for the stage.
**/
VOID
PostDisplayStageHeader (
  IN UINT8        StageNumber,
  IN CONST CHAR16 *Name,
  IN UINT8        PostCode
  )
{
  Print (L"[%02d] %-12s (0x%02X)\n", StageNumber, Name, PostCode);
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
  Print stage result line with POST code, result, and duration.

  @param[in] PostCode  POST code for the stage.
  @param[in] Name      Stage name.
  @param[in] Result    Stage result.
  @param[in] DurationUs Duration in microseconds.
**/
VOID
PostDisplayStageResult (
  IN UINT8         PostCode,
  IN CONST CHAR16  *Name,
  IN WS_POST_RESULT Result,
  IN UINT64        DurationUs
  )
{
  CHAR16  DurationStr[32];
  CHAR16  ResultStr[16];

  //
  // Format duration.
  //
  if (DurationUs >= 1000000) {
    UnicodeSPrint (
      DurationStr, sizeof (DurationStr),
      L"%u.%03u s",
      (UINT32)(DurationUs / 1000000),
      (UINT32)((DurationUs % 1000000) / 1000)
      );
  } else if (DurationUs >= 1000) {
    UnicodeSPrint (
      DurationStr, sizeof (DurationStr),
      L"%u.%02u ms",
      (UINT32)(DurationUs / 1000),
      (UINT32)((DurationUs % 1000) / 10)
      );
  } else {
    UnicodeSPrint (
      DurationStr, sizeof (DurationStr),
      L"%u us",
      (UINT32)DurationUs
      );
  }

  //
  // Format result.
  //
  switch (Result) {
    case PostResultPass:         CopyMem (ResultStr, L"PASS", sizeof (L"PASS"));         break;
    case PostResultWarning:      CopyMem (ResultStr, L"WARNING", sizeof (L"WARNING"));      break;
    case PostResultError:        CopyMem (ResultStr, L"ERROR", sizeof (L"ERROR"));        break;
    case PostResultSkipped:      CopyMem (ResultStr, L"SKIPPED", sizeof (L"SKIPPED"));      break;
    case PostResultUnavailable:  CopyMem (ResultStr, L"N/A", sizeof (L"N/A"));          break;
    case PostResultNotPerformed: CopyMem (ResultStr, L"SKIP", sizeof (L"SKIP"));         break;
    default:                     CopyMem (ResultStr, L"???", sizeof (L"???"));          break;
  }

  Print (
    L"  [0x%02X] %-12s %-10s %s\n",
    PostCode,
    Name,
    ResultStr,
    DurationStr
    );
}

/**
  Format a duration value to a compact string.

  @param[in]  DurationUs  Duration in microseconds.
  @param[out] Buf         Output buffer.
  @param[in]  BufSize     Size of buffer in CHAR16.
**/
STATIC
VOID
FormatDuration (
  IN  UINT64  DurationUs,
  OUT CHAR16  *Buf,
  IN  UINTN   BufSize
  )
{
  if (DurationUs >= 1000000) {
    UnicodeSPrint (
      Buf, BufSize,
      L"%u.%03u s",
      (UINT32)(DurationUs / 1000000),
      (UINT32)((DurationUs % 1000000) / 1000)
      );
  } else if (DurationUs >= 1000) {
    UnicodeSPrint (
      Buf, BufSize,
      L"%u.%02u ms",
      (UINT32)(DurationUs / 1000),
      (UINT32)((DurationUs % 1000) / 10)
      );
  } else {
    UnicodeSPrint (
      Buf, BufSize,
      L"%u us",
      (UINT32)DurationUs
      );
  }
}

/**
  Print the POST summary with statistics.

  @param[in] Context  The POST manager context.
**/
VOID
PostDisplaySummary (
  IN WS_POST_MANAGER_CONTEXT *Context
  )
{
  UINTN   Index;
  CHAR16  TotalStr[32];
  CHAR16  SlowestStr[32];
  CHAR16  FastestStr[32];

  PostDisplayLine (L'=');
  Print (L"POST SUMMARY\n");
  PostDisplayLine (L'=');
  Print (L"\n");

  //
  // Stage results table.
  //
  for (Index = 0; Index < Context->StageCount; Index++) {
    if (Context->Stages[Index].Stage == PostStageEntry ||
        Context->Stages[Index].Stage == PostStageComplete) {
      continue;
    }
    PostDisplayStageResult (
      Context->Stages[Index].PostCode,
      PostGetStageName (Context->Stages[Index].Stage),
      Context->Stages[Index].Result,
      Context->Stages[Index].DurationUs
      );
  }

  Print (L"\n");
  PostDisplayLine (L'-');

  //
  // Overall result.
  //
  Print (L"POST RESULT: %s\n", PostGetResultName (Context->OverallResult));

  //
  // Statistics.
  //
  FormatDuration (Context->TotalDurationUs, TotalStr, sizeof (TotalStr));
  Print (L"TOTAL TIME: %s\n", TotalStr);

  if (Context->Stats.SlowestStageUs > 0) {
    FormatDuration (Context->Stats.SlowestStageUs, SlowestStr, sizeof (SlowestStr));
    Print (L"Slowest Stage: %s (%s)\n",
      PostGetStageName (Context->Stats.SlowestStage), SlowestStr);
  }

  if (Context->Stats.FastestStageUs > 0 && Context->Stats.FastestStageUs < Context->Stats.SlowestStageUs) {
    FormatDuration (Context->Stats.FastestStageUs, FastestStr, sizeof (FastestStr));
    Print (L"Fastest Stage: %s (%s)\n",
      PostGetStageName (Context->Stats.FastestStage), FastestStr);
  }

  //
  // Stage counts.
  //
  Print (L"Stages: %u PASS / %u WARN / %u ERR / %u UNAVAIL\n",
    Context->Stats.PassCount,
    Context->Stats.WarningCount,
    Context->Stats.ErrorCount,
    Context->Stats.UnavailableCount
    );

  PostDisplayLine (L'-');
  Print (L"\n");
}

/**
  Print the compact POST summary (single-line per stage).

  @param[in] Context  The POST manager context.
**/
VOID
PostDisplayCompactSummary (
  IN WS_POST_MANAGER_CONTEXT *Context
  )
{
  UINTN   Index;
  CHAR16  DurationStr[32];
  CHAR16  ResultStr[16];
  CHAR16  OverallStr[16];

  PostDisplayLine (L'=');
  Print (L"                     WS.firmware POST\n");
  PostDisplayLine (L'=');
  Print (L"\n");

  for (Index = 0; Index < Context->StageCount; Index++) {
    if (Context->Stages[Index].Stage == PostStageEntry ||
        Context->Stages[Index].Stage == PostStageComplete) {
      continue;
    }

    FormatDuration (Context->Stages[Index].DurationUs, DurationStr, sizeof (DurationStr));

    switch (Context->Stages[Index].Result) {
      case PostResultPass:         CopyMem (ResultStr, L"PASS", sizeof (L"PASS"));         break;
      case PostResultWarning:      CopyMem (ResultStr, L"WARNING", sizeof (L"WARNING"));      break;
      case PostResultError:        CopyMem (ResultStr, L"ERROR", sizeof (L"ERROR"));        break;
      case PostResultSkipped:      CopyMem (ResultStr, L"SKIPPED", sizeof (L"SKIPPED"));      break;
      case PostResultUnavailable:  CopyMem (ResultStr, L"N/A", sizeof (L"N/A"));          break;
      case PostResultNotPerformed: CopyMem (ResultStr, L"SKIP", sizeof (L"SKIP"));         break;
      default:                     CopyMem (ResultStr, L"???", sizeof (L"???"));          break;
    }

    Print (
      L"[0x%02X] %-12s %-10s %s\n",
      Context->Stages[Index].PostCode,
      PostGetStageName (Context->Stages[Index].Stage),
      ResultStr,
      DurationStr
      );
  }

  Print (L"\n");
  PostDisplayLine (L'-');

  switch (Context->OverallResult) {
    case PostResultPass:    CopyMem (OverallStr, L"PASS", sizeof (L"PASS"));    break;
    case PostResultWarning: CopyMem (OverallStr, L"WARNING", sizeof (L"WARNING")); break;
    case PostResultError:   CopyMem (OverallStr, L"ERROR", sizeof (L"ERROR"));   break;
    default:                CopyMem (OverallStr, L"???", sizeof (L"???"));     break;
  }

  Print (L"POST RESULT: %s\n", OverallStr);

  FormatDuration (Context->TotalDurationUs, DurationStr, sizeof (DurationStr));
  Print (L"TOTAL TIME: %s\n", DurationStr);

  PostDisplayLine (L'-');
  Print (L"\n");
}

/**
  Print stage result and duration (legacy format).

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

  FormatDuration (DurationUs, DurationStr, sizeof (DurationStr));

  PostDisplayDetail (L"Result", PostGetResultName (Result));
  Print (L"     Duration: %s\n\n", DurationStr);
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
