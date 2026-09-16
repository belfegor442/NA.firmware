/** @file
 *  POST Display Implementation
 *
 *  Technical firmware-style POST presentation for text-mode UEFI consoles.
 *  The display deliberately favors dense diagnostic information over a
 *  desktop-style dashboard while keeping the output readable on real
 *  firmware consoles.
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
#define WS_COLOR_MUTED  EFI_TEXT_ATTR (EFI_DARKGRAY, EFI_BLACK)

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
  PostDisplayFrameTop ();

  PostDisplayColor (WS_COLOR_HEADER);
  Print (L"| WS.firmware POST                                      v%d.%d.%d |");
  PostDisplayResetColor ();
  Print (L"\n", WS_POST_MANAGER_VERSION_MAJOR,
    WS_POST_MANAGER_VERSION_MINOR, 0);

  Print (L"| Hardware Diagnostic Environment                                      |\n");
  PostDisplayFrameBottom ();
  Print (L"\n");

  PostDisplayColor (WS_COLOR_MUTED);
  Print (L"  POST sequence initialized. Hardware checks will execute below.\n\n");
  PostDisplayResetColor ();
}

/**
  Print the current stage header.

  The header is emitted before the stage executes, making the last printed
  stage visibly represent the hardware operation currently being executed.
**/
VOID
PostDisplayStageHeader (
  IN UINT8        StageNumber,
  IN CONST CHAR16 *Name,
  IN UINT8        PostCode
  )
{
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
