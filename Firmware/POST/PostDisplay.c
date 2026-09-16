/** @file
 *  POST Display Implementation
 *
 *  Provides visual output functions for the POST sequence.
 *  Uses a compact firmware-dashboard style that remains compatible with
 *  text-mode UEFI consoles.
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

#define WS_DISPLAY_WIDTH       78
#define WS_DISPLAY_LINE_WIDTH  78
#define WS_DISPLAY_INNER_WIDTH 76

#define WS_COLOR_NORMAL EFI_TEXT_ATTR (EFI_LIGHTGRAY, EFI_BLACK)
#define WS_COLOR_HEADER EFI_TEXT_ATTR (EFI_WHITE, EFI_BLUE)
#define WS_COLOR_INFO   EFI_TEXT_ATTR (EFI_LIGHTCYAN, EFI_BLACK)
#define WS_COLOR_PASS   EFI_TEXT_ATTR (EFI_LIGHTGREEN, EFI_BLACK)
#define WS_COLOR_WARN   EFI_TEXT_ATTR (EFI_YELLOW, EFI_BLACK)
#define WS_COLOR_ERROR  EFI_TEXT_ATTR (EFI_LIGHTRED, EFI_BLACK)
#define WS_COLOR_MUTED  EFI_TEXT_ATTR (EFI_GRAY, EFI_BLACK)

/**
  Set the POST console color.
**/
STATIC
VOID
PostDisplayColor (
  IN UINTN Attribute
  )
{
  if (gST != NULL && gST->ConOut != NULL) {
    gST->ConOut->SetAttribute (gST->ConOut, Attribute);
  }
}

/**
  Restore the normal console attribute.
**/
STATIC
VOID
PostDisplayResetColor (
  VOID
  )
{
  PostDisplayColor (WS_COLOR_NORMAL);
}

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
  Print the POST banner and establish the visual theme.
**/
VOID
PostDisplayBanner (
  VOID
  )
{
  if (gST != NULL && gST->ConOut != NULL) {
    gST->ConOut->ClearScreen (gST->ConOut);
  }

  PostDisplayResetColor ();
  Print (L"\n");

  PostDisplayColor (WS_COLOR_HEADER);
  Print (L"  WS.FIRMWARE POST - POWER ON SELF TEST                                      ");
  Print (L"\n");
  PostDisplayResetColor ();

  Print (L"  Firmware diagnostics console  |  DXE Phase  |  v%d.%d.%d\n",
    WS_POST_MANAGER_VERSION_MAJOR,
    WS_POST_MANAGER_VERSION_MINOR,
    0);

  PostDisplayColor (WS_COLOR_MUTED);
  PostDisplayLine (L'-');
  PostDisplayResetColor ();
  Print (L"\n");
}

/**
  Print a stage header line.

  @param[in] StageNumber  Stage number.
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
  PostDisplayColor (WS_COLOR_INFO);
  Print (L"  STAGE %02u", StageNumber);
  PostDisplayResetColor ();
  Print (L"  %-14s  ", Name);
  PostDisplayColor (WS_COLOR_MUTED);
  Print (L"POST 0x%02X", PostCode);
  PostDisplayResetColor ();
  Print (L"\n");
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
  UINTN LabelLen;
  UINTN Index;
  UINTN PadLen;

  if (Label == NULL) {
    return;
  }

  Print (L"    %s", Label);
  LabelLen = StrLen (Label);
  PadLen = (LabelLen < 24) ? (24 - LabelLen) : 1;

  for (Index = 0; Index < PadLen; Index++) {
    Print (L".");
  }

  Print (L" %s\n", Value != NULL ? Value : L"-");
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
  CHAR16 ValueStr[32];

  UnicodeSPrint (ValueStr, sizeof (ValueStr), L"%lu", Value);
  PostDisplayDetail (Label, ValueStr);
}

/**
  Format a duration value to a compact string.
**/
STATIC
VOID
FormatDuration (
  IN  UINT64 DurationUs,
  OUT CHAR16 *Buf,
  IN  UINTN  BufSize
  )
{
  if (Buf == NULL || BufSize == 0) {
    return;
  }

  if (DurationUs >= 1000000) {
    UnicodeSPrint (Buf, BufSize, L"%u.%03u s",
      (UINT32)(DurationUs / 1000000),
      (UINT32)((DurationUs % 1000000) / 1000));
  } else if (DurationUs >= 1000) {
    UnicodeSPrint (Buf, BufSize, L"%u.%02u ms",
      (UINT32)(DurationUs / 1000),
      (UINT32)((DurationUs % 1000) / 10));
  } else {
    UnicodeSPrint (Buf, BufSize, L"%u us", (UINT32)DurationUs);
  }
}

/**
  Select the console color for a POST result.
**/
STATIC
UINTN
PostDisplayResultColor (
  IN WS_POST_RESULT Result
  )
{
  switch (Result) {
    case PostResultPass:
      return WS_COLOR_PASS;
    case PostResultWarning:
      return WS_COLOR_WARN;
    case PostResultError:
      return WS_COLOR_ERROR;
    default:
      return WS_COLOR_MUTED;
  }
}

/**
  Get the short result label used by the visual theme.
**/
STATIC
CONST CHAR16 *
PostDisplayResultLabel (
  IN WS_POST_RESULT Result
  )
{
  switch (Result) {
    case PostResultPass:
      return L"PASS";
    case PostResultWarning:
      return L"WARN";
    case PostResultError:
      return L"FAIL";
    case PostResultSkipped:
      return L"SKIP";
    case PostResultUnavailable:
      return L"N/A";
    case PostResultNotPerformed:
      return L"----";
    default:
      return L"????";
  }
}

/**
  Print stage result line with POST code, result, and duration.
**/
VOID
PostDisplayStageResult (
  IN UINT8         PostCode,
  IN CONST CHAR16  *Name,
  IN WS_POST_RESULT Result,
  IN UINT64        DurationUs
  )
{
  CHAR16 DurationStr[32];

  FormatDuration (DurationUs, DurationStr, sizeof (DurationStr));

  Print (L"  [0x%02X] %-14s  ", PostCode, Name != NULL ? Name : L"Unknown");
  PostDisplayColor (PostDisplayResultColor (Result));
  Print (L"%-5s", PostDisplayResultLabel (Result));
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_MUTED);
  Print (L"  %10s", DurationStr);
  PostDisplayResetColor ();
  Print (L"\n");
}

/**
  Print the POST summary with statistics.
**/
VOID
PostDisplaySummary (
  IN WS_POST_MANAGER_CONTEXT *Context
  )
{
  UINTN Index;
  CHAR16 TotalStr[32];
  CHAR16 SlowestStr[32];
  CHAR16 FastestStr[32];
  WS_POST_RESULT OverallResult;

  if (Context == NULL) {
    return;
  }

  OverallResult = Context->OverallResult;

  PostDisplayResetColor ();
  Print (L"\n");
  PostDisplayColor (WS_COLOR_HEADER);
  Print (L"  POST DIAGNOSTICS SUMMARY                                                  ");
  Print (L"\n");
  PostDisplayResetColor ();

  PostDisplayColor (WS_COLOR_MUTED);
  Print (L"  CODE      STAGE             RESULT        DURATION\n");
  PostDisplayLine (L'-');
  PostDisplayResetColor ();

  for (Index = 0; Index < Context->StageCount; Index++) {
    if (Context->Stages[Index].Stage == PostStageEntry ||
        Context->Stages[Index].Stage == PostStageComplete) {
      continue;
    }

    PostDisplayStageResult (
      Context->Stages[Index].PostCode,
      PostGetStageName (Context->Stages[Index].Stage),
      Context->Stages[Index].Result,
      Context->Stages[Index].DurationUs);
  }

  Print (L"\n");
  PostDisplayColor (WS_COLOR_MUTED);
  PostDisplayLine (L'-');
  PostDisplayResetColor ();

  Print (L"  OVERALL RESULT   ");
  PostDisplayColor (PostDisplayResultColor (OverallResult));
  Print (L"%s", PostDisplayResultLabel (OverallResult));
  PostDisplayResetColor ();
  Print (L"\n");

  FormatDuration (Context->TotalDurationUs, TotalStr, sizeof (TotalStr));
  Print (L"  TOTAL TIME       %s\n", TotalStr);

  if (Context->Stats.SlowestStageUs > 0) {
    FormatDuration (Context->Stats.SlowestStageUs, SlowestStr, sizeof (SlowestStr));
    Print (L"  SLOWEST STAGE    %-14s %s\n",
      PostGetStageName (Context->Stats.SlowestStage), SlowestStr);
  }

  if (Context->Stats.FastestStageUs > 0) {
    FormatDuration (Context->Stats.FastestStageUs, FastestStr, sizeof (FastestStr));
    Print (L"  FASTEST STAGE    %-14s %s\n",
      PostGetStageName (Context->Stats.FastestStage), FastestStr);
  }

  Print (L"\n");
  Print (L"  RESULTS          ");
  PostDisplayColor (WS_COLOR_PASS);
  Print (L"%u PASS", Context->Stats.PassCount);
  PostDisplayResetColor ();
  Print (L"  ");
  PostDisplayColor (WS_COLOR_WARN);
  Print (L"%u WARN", Context->Stats.WarningCount);
  PostDisplayResetColor ();
  Print (L"  ");
  PostDisplayColor (WS_COLOR_ERROR);
  Print (L"%u ERR", Context->Stats.ErrorCount);
  PostDisplayResetColor ();
  Print (L"  %u N/A\n", Context->Stats.UnavailableCount);

  PostDisplayColor (WS_COLOR_MUTED);
  PostDisplayLine (L'-');
  PostDisplayResetColor ();
  Print (L"  WS.firmware diagnostics complete.\n\n");
}

/**
  Print the compact POST summary.
**/
VOID
PostDisplayCompactSummary (
  IN WS_POST_MANAGER_CONTEXT *Context
  )
{
  UINTN Index;
  CHAR16 DurationStr[32];

  if (Context == NULL) {
    return;
  }

  PostDisplayResetColor ();
  Print (L"\n");
  PostDisplayColor (WS_COLOR_HEADER);
  Print (L"  WS.FIRMWARE POST  |  COMPACT DIAGNOSTICS                                   ");
  Print (L"\n");
  PostDisplayResetColor ();

  for (Index = 0; Index < Context->StageCount; Index++) {
    if (Context->Stages[Index].Stage == PostStageEntry ||
        Context->Stages[Index].Stage == PostStageComplete) {
      continue;
    }

    FormatDuration (Context->Stages[Index].DurationUs, DurationStr, sizeof (DurationStr));
    Print (L"  %02X  %-14s  ",
      Context->Stages[Index].PostCode,
      PostGetStageName (Context->Stages[Index].Stage));

    PostDisplayColor (PostDisplayResultColor (Context->Stages[Index].Result));
    Print (L"%-5s", PostDisplayResultLabel (Context->Stages[Index].Result));
    PostDisplayResetColor ();
    Print (L" %s\n", DurationStr);
  }

  Print (L"\n  RESULT  ");
  PostDisplayColor (PostDisplayResultColor (Context->OverallResult));
  Print (L"%s", PostDisplayResultLabel (Context->OverallResult));
  PostDisplayResetColor ();
  FormatDuration (Context->TotalDurationUs, DurationStr, sizeof (DurationStr));
  Print (L"  |  %s\n\n", DurationStr);
}

/**
  Print stage result and duration (legacy format).
**/
VOID
PostDisplayResult (
  IN WS_POST_RESULT Result,
  IN UINT64         DurationUs
  )
{
  CHAR16 DurationStr[32];

  FormatDuration (DurationUs, DurationStr, sizeof (DurationStr));

  PostDisplayDetail (L"Result", PostGetResultName (Result));
  Print (L"    Duration........ %s\n\n", DurationStr);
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
  UINT64 Counter;
  UINT64 StartValue;
  UINT64 EndValue;
  UINT64 Frequency;

  Counter   = GetPerformanceCounter ();
  Frequency = GetPerformanceCounterProperties (&StartValue, &EndValue);

  if (Frequency == 0) {
    return 0;
  }

  return DivU64x32 (
    MultU64x32 (Counter - StartValue, 1000000),
    (UINT32)Frequency);
}
