/** @file
 *  POST Display Implementation
 *
 *  Technical firmware-style POST presentation for text-mode UEFI consoles.
 *  The live view uses fixed screen rows so stage state and diagnostics update
 *  in place instead of continuously scrolling the console.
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

#define WS_LIVE_STAGE_FIRST_ROW  6
#define WS_LIVE_DETAIL_FIRST_ROW 20
#define WS_LIVE_DETAIL_ROWS      4
#define WS_LIVE_STATUS_ROW       24

#define WS_COLOR_NORMAL EFI_TEXT_ATTR (EFI_LIGHTGRAY, EFI_BLACK)
#define WS_COLOR_HEADER EFI_TEXT_ATTR (EFI_WHITE, EFI_BLUE)
#define WS_COLOR_INFO   EFI_TEXT_ATTR (EFI_LIGHTCYAN, EFI_BLACK)
#define WS_COLOR_PASS   EFI_TEXT_ATTR (EFI_LIGHTGREEN, EFI_BLACK)
#define WS_COLOR_WARN   EFI_TEXT_ATTR (EFI_YELLOW, EFI_BLACK)
#define WS_COLOR_ERROR  EFI_TEXT_ATTR (EFI_LIGHTRED, EFI_BLACK)
#define WS_COLOR_MUTED  EFI_TEXT_ATTR (EFI_DARKGRAY, EFI_BLACK)

STATIC INT32 mPostDisplayCurrentStageRow = -1;
STATIC INT32 mPostDisplayCurrentDetailRow = WS_LIVE_DETAIL_FIRST_ROW;
STATIC BOOLEAN mPostDisplayLive = FALSE;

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

STATIC
VOID
PostDisplayResetColor (
  VOID
  )
{
  PostDisplayColor (WS_COLOR_NORMAL);
}

STATIC
BOOLEAN
PostDisplaySetCursor (
  IN INT32 Column,
  IN INT32 Row
  )
{
  if (gST == NULL || gST->ConOut == NULL ||
      gST->ConOut->Mode == NULL || Row < 0 || Column < 0) {
    return FALSE;
  }

  if (Row >= gST->ConOut->Mode->Rows ||
      Column >= gST->ConOut->Mode->Columns) {
    return FALSE;
  }

  return !EFI_ERROR (gST->ConOut->SetCursorPosition (
    gST->ConOut, Column, Row));
}

STATIC
VOID
PostDisplayClearRow (
  IN INT32 Row
  )
{
  if (!PostDisplaySetCursor (0, Row)) {
    return;
  }

  PostDisplayColor (WS_COLOR_NORMAL);
  Print (L"                                                                              ");
  PostDisplaySetCursor (0, Row);
}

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

STATIC
VOID
PostDisplayFrameTop (
  VOID
  )
{
  PostDisplayColor (WS_COLOR_MUTED);
  Print (L"+------------------------------------------------------------------------------+\n");
  PostDisplayResetColor ();
}

STATIC
VOID
PostDisplayFrameBottom (
  VOID
  )
{
  PostDisplayColor (WS_COLOR_MUTED);
  Print (L"+------------------------------------------------------------------------------+\n");
  PostDisplayResetColor ();
}

STATIC
VOID
PostDisplaySection (
  IN CONST CHAR16 *Title
  )
{
  PostDisplayColor (WS_COLOR_MUTED);
  Print (L"+-- ");
  PostDisplayColor (WS_COLOR_INFO);
  Print (L"%-68s", Title != NULL ? Title : L"");
  PostDisplayColor (WS_COLOR_MUTED);
  Print (L" --+\n");
  PostDisplayResetColor ();
}

STATIC
VOID
PostDisplayLiveFrame (
  VOID
  )
{
  INT32 Row;

  PostDisplaySetCursor (0, 0);
  PostDisplayResetColor ();
  PostDisplayFrameTop ();

  PostDisplayColor (WS_COLOR_HEADER);
  Print (L"| WS.firmware POST                                      v%d.%d.%d |");
  PostDisplayResetColor ();
  Print (L"\n", WS_POST_MANAGER_VERSION_MAJOR,
    WS_POST_MANAGER_VERSION_MINOR, 0);

  Print (L"| Hardware Diagnostic Environment                                      |\n");
  PostDisplayFrameBottom ();

  PostDisplayColor (WS_COLOR_MUTED);
  Print (L"  POST STAGE                      STATUS              TIME\n");
  PostDisplayResetColor ();

  for (Row = 5; Row < WS_LIVE_STAGE_FIRST_ROW; Row++) {
    PostDisplayClearRow (Row);
  }

  for (Row = 0; Row < 13; Row++) {
    PostDisplayClearRow (WS_LIVE_STAGE_FIRST_ROW + Row);
  }

  PostDisplayColor (WS_COLOR_MUTED);
  PostDisplaySetCursor (0, 19);
  Print (L"  ------------------------------------------------------------------------------");
  PostDisplayResetColor ();

  for (Row = 0; Row < WS_LIVE_DETAIL_ROWS; Row++) {
    PostDisplayClearRow (WS_LIVE_DETAIL_FIRST_ROW + Row);
  }

  PostDisplayClearRow (WS_LIVE_STATUS_ROW);
  PostDisplaySetCursor (0, WS_LIVE_STATUS_ROW);
  PostDisplayColor (WS_COLOR_MUTED);
  Print (L"  Waiting for POST sequence...");
  PostDisplayResetColor ();

  mPostDisplayCurrentStageRow = -1;
  mPostDisplayCurrentDetailRow = WS_LIVE_DETAIL_FIRST_ROW;
  mPostDisplayLive = TRUE;
}

VOID
PostDisplayBanner (
  VOID
  )
{
  if (gST != NULL && gST->ConOut != NULL) {
    gST->ConOut->ClearScreen (gST->ConOut);
  }

  PostDisplayLiveFrame ();
}

/**
  Print or update the current stage header.

  Stage rows are permanent. A running stage therefore replaces its own row
  instead of pushing previous output down the console.
**/
VOID
PostDisplayStageHeader (
  IN UINT8        StageNumber,
  IN CONST CHAR16 *Name,
  IN UINT8        PostCode
  )
{
  INT32 Row;

  if (!mPostDisplayLive) {
    PostDisplayColor (WS_COLOR_INFO);
    Print (L"  POST %02X", PostCode);
    PostDisplayResetColor ();
    Print (L"  %-14s", Name != NULL ? Name : L"Unknown");
    PostDisplayColor (WS_COLOR_MUTED);
    Print (L"  STAGE %02u  ", StageNumber);
    PostDisplayColor (WS_COLOR_INFO);
    Print (L"[>> RUNNING]");
    PostDisplayResetColor ();
    Print (L"\n");
    return;
  }

  Row = WS_LIVE_STAGE_FIRST_ROW + ((StageNumber > 0) ? StageNumber - 1 : 0);
  if (!PostDisplaySetCursor (0, Row)) {
    return;
  }

  PostDisplayClearRow (Row);
  PostDisplaySetCursor (0, Row);
  PostDisplayColor (WS_COLOR_INFO);
  Print (L"  %02u  POST %02X  %-14s", StageNumber, PostCode,
    Name != NULL ? Name : L"Unknown");
  PostDisplayResetColor ();
  Print (L"  ");
  PostDisplayColor (WS_COLOR_INFO);
  Print (L"[>> RUNNING]");
  PostDisplayResetColor ();

  mPostDisplayCurrentStageRow = Row;
  mPostDisplayCurrentDetailRow = WS_LIVE_DETAIL_FIRST_ROW;

  for (Row = 0; Row < WS_LIVE_DETAIL_ROWS; Row++) {
    PostDisplayClearRow (WS_LIVE_DETAIL_FIRST_ROW + Row);
  }

  PostDisplaySetCursor (0, WS_LIVE_STATUS_ROW);
  PostDisplayClearRow (WS_LIVE_STATUS_ROW);
  PostDisplaySetCursor (0, WS_LIVE_STATUS_ROW);
  PostDisplayColor (WS_COLOR_MUTED);
  Print (L"  POST %02X / STAGE %02u / RUNNING", PostCode, StageNumber);
  PostDisplayResetColor ();
}

VOID
PostDisplayDetail (
  IN CONST CHAR16 *Label,
  IN CONST CHAR16 *Value
  )
{
  if (Label == NULL) {
    return;
  }

  if (mPostDisplayLive) {
    if (mPostDisplayCurrentDetailRow >=
        WS_LIVE_DETAIL_FIRST_ROW + WS_LIVE_DETAIL_ROWS) {
      mPostDisplayCurrentDetailRow = WS_LIVE_DETAIL_FIRST_ROW;
    }

    PostDisplayClearRow (mPostDisplayCurrentDetailRow);
    PostDisplaySetCursor (0, mPostDisplayCurrentDetailRow);
    PostDisplayColor (WS_COLOR_MUTED);
    Print (L"    %-24s", Label);
    PostDisplayResetColor ();
    Print (L" %s", Value != NULL ? Value : L"-");
    mPostDisplayCurrentDetailRow++;
    return;
  }

  PostDisplayColor (WS_COLOR_MUTED);
  Print (L"    %-24s", Label);
  PostDisplayResetColor ();
  Print (L" %s\n", Value != NULL ? Value : L"-");
}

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

STATIC
CONST CHAR16 *
PostDisplayResultLabel (
  IN WS_POST_RESULT Result
  )
{
  switch (Result) {
    case PostResultPass:
      return L"OK";
    case PostResultWarning:
      return L"WARN";
    case PostResultError:
      return L"FAIL";
    case PostResultSkipped:
      return L"SKIP";
    case PostResultUnavailable:
      return L"--";
    case PostResultNotPerformed:
      return L"----";
    default:
      return L"????";
  }
}

VOID
PostDisplayStageResult (
  IN UINT8          PostCode,
  IN CONST CHAR16   *Name,
  IN WS_POST_RESULT Result,
  IN UINT64         DurationUs
  )
{
  CHAR16 DurationStr[32];

  FormatDuration (DurationUs, DurationStr, sizeof (DurationStr));

  if (mPostDisplayLive && mPostDisplayCurrentStageRow >= 0) {
    PostDisplayClearRow (mPostDisplayCurrentStageRow);
    PostDisplaySetCursor (0, mPostDisplayCurrentStageRow);

    PostDisplayColor (WS_COLOR_INFO);
    Print (L"  POST %02X  %-14s", PostCode,
      Name != NULL ? Name : L"Unknown");
    PostDisplayResetColor ();
    Print (L"  ");
    PostDisplayColor (PostDisplayResultColor (Result));
    Print (L"[%s]", PostDisplayResultLabel (Result));
    PostDisplayResetColor ();
    PostDisplayColor (WS_COLOR_MUTED);
    Print (L"  %10s", DurationStr);
    PostDisplayResetColor ();

    PostDisplayClearRow (WS_LIVE_STATUS_ROW);
    PostDisplaySetCursor (0, WS_LIVE_STATUS_ROW);
    PostDisplayColor (PostDisplayResultColor (Result));
    Print (L"  POST %02X / %-14s / [%s]", PostCode,
      Name != NULL ? Name : L"Unknown", PostDisplayResultLabel (Result));
    PostDisplayResetColor ();
    return;
  }

  Print (L"    RESULT       ");
  PostDisplayColor (PostDisplayResultColor (Result));
  Print (L"[%s]", PostDisplayResultLabel (Result));
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_MUTED);
  Print (L"  POST 0x%02X  %-14s  %10s", PostCode,
    Name != NULL ? Name : L"Unknown", DurationStr);
  PostDisplayResetColor ();
  Print (L"\n\n");
}

STATIC
VOID
PostDisplaySummaryStats (
  IN WS_POST_MANAGER_CONTEXT *Context
  )
{
  CHAR16 TotalStr[32];

  FormatDuration (Context->TotalDurationUs, TotalStr, sizeof (TotalStr));

  PostDisplaySection (L"RESULT");

  Print (L"  RESULT          ");
  PostDisplayColor (PostDisplayResultColor (Context->OverallResult));
  Print (L"[%s]", PostDisplayResultLabel (Context->OverallResult));
  PostDisplayResetColor ();
  Print (L"\n");

  PostDisplayDetail (L"Elapsed", TotalStr);
  PostDisplayDetailInt (L"Stages completed", Context->Stats.PassCount +
    Context->Stats.WarningCount + Context->Stats.ErrorCount +
    Context->Stats.UnavailableCount);

  Print (L"\n");
  PostDisplayColor (WS_COLOR_MUTED);
  Print (L"  PASS %u    WARN %u    FAIL %u    N/A %u\n",
    Context->Stats.PassCount,
    Context->Stats.WarningCount,
    Context->Stats.ErrorCount,
    Context->Stats.UnavailableCount);
  PostDisplayResetColor ();
}

VOID
PostDisplaySummary (
  IN WS_POST_MANAGER_CONTEXT *Context
  )
{
  UINTN Index;
  CHAR16 SlowestStr[32];
  CHAR16 FastestStr[32];

  if (Context == NULL) {
    return;
  }

  if (mPostDisplayLive && gST != NULL && gST->ConOut != NULL) {
    gST->ConOut->ClearScreen (gST->ConOut);
    mPostDisplayLive = FALSE;
  }

  Print (L"\n");
  PostDisplayFrameTop ();
  PostDisplaySection (L"POST SEQUENCE");

  PostDisplayColor (WS_COLOR_MUTED);
  Print (L"  CODE  STAGE           STATUS       DURATION\n");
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
  PostDisplaySummaryStats (Context);

  if (Context->Stats.SlowestStageUs > 0) {
    FormatDuration (Context->Stats.SlowestStageUs, SlowestStr, sizeof (SlowestStr));
    PostDisplayDetail (L"Slowest stage", SlowestStr);
  }

  if (Context->Stats.FastestStageUs > 0) {
    FormatDuration (Context->Stats.FastestStageUs, FastestStr, sizeof (FastestStr));
    PostDisplayDetail (L"Fastest stage", FastestStr);
  }

  Print (L"\n");
  PostDisplayFrameBottom ();
  PostDisplayResetColor ();
  Print (L"\n");
}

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

  mPostDisplayLive = FALSE;
  PostDisplayResetColor ();
  Print (L"\n");
  PostDisplayFrameTop ();
  PostDisplayColor (WS_COLOR_HEADER);
  Print (L"| WS.firmware POST / COMPACT DIAGNOSTICS                                  |\n");
  PostDisplayResetColor ();
  PostDisplayFrameBottom ();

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
    Print (L"[%s]", PostDisplayResultLabel (Context->Stages[Index].Result));
    PostDisplayResetColor ();
    Print (L" %10s\n", DurationStr);
  }

  Print (L"\n  RESULT  ");
  PostDisplayColor (PostDisplayResultColor (Context->OverallResult));
  Print (L"[%s]", PostDisplayResultLabel (Context->OverallResult));
  PostDisplayResetColor ();
  Print (L"\n\n");
}

VOID
PostDisplayResult (
  IN WS_POST_RESULT Result,
  IN UINT64         DurationUs
  )
{
  CHAR16 DurationStr[32];

  FormatDuration (DurationUs, DurationStr, sizeof (DurationStr));

  Print (L"    RESULT       ");
  PostDisplayColor (PostDisplayResultColor (Result));
  Print (L"[%s]", PostDisplayResultLabel (Result));
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_MUTED);
  Print (L"  %10s", DurationStr);
  PostDisplayResetColor ();
  Print (L"\n\n");
}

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
