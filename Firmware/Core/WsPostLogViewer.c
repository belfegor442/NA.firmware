/** @file
 *  POST History Log Viewer.
 *
 *  Responsive UEFI shell application for inspecting persistent POST history.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/UefiLib.h>
#include <Library/PrintLib.h>

#include "../POST/PostHistory.h"
#include "../POST/PostStage.h"
#include "../POST/WsPostManager.h"
#include "../POST/PostDisplayFormat.h"
#include "../UI/UiRenderer.h"
#include "../UI/UiTheme.h"

#define WS_LOG_VIEWER_TITLE  L"WS.firmware POST History"

STATIC
VOID
PrintBounded (
  IN CONST CHAR16 *Text,
  IN INT32         MaxChars
  )
{
  INT32 Length;
  INT32 Index;

  if (Text == NULL || MaxChars <= 0) {
    return;
  }

  Length = UiRenderStrLen (Text);
  if (Length > MaxChars) {
    Length = MaxChars;
  }

  for (Index = 0; Index < Length; Index++) {
    UiRenderPrintf (L"%c", Text[Index]);
  }
}

STATIC
VOID
PrintStageNameBounded (
  IN WS_POST_STAGE Stage,
  IN INT32      MaxChars
  )
{
  PrintBounded (PostGetStageName (Stage), MaxChars);
}

STATIC
VOID
PrintStageResult (
  IN WS_POST_RESULT Result
  )
{
  UiRenderColor (PostDisplayResultColor (Result));
  UiRenderPrintf (L"[%s]", PostDisplayResultLabel (Result));
  UiRenderResetColor ();
}

STATIC
VOID
PrintEntryDetails (
  IN CONST WS_POST_HISTORY_ENTRY *Entry,
  IN INT32                        Width
  )
{
  UINTN Index;
  INT32 NameWidth;

  if (Entry == NULL) {
    return;
  }

  NameWidth = (Width >= 80) ? 18 : Width - 18;
  if (NameWidth < 1) {
    NameWidth = 1;
  }

  for (Index = 0; Index < Entry->StageCount && Index < WS_POST_MAX_STAGES; Index++) {
    if (Entry->Stages[Index].Stage == PostStageEntry ||
        Entry->Stages[Index].Stage == PostStageComplete) {
      continue;
    }

    if (Width < 24) {
      UiRenderPrintf (L"  ");
      PrintStageNameBounded (Entry->Stages[Index].Stage, Width - 2);
      UiRenderPrintf (L"\n  ");
      PrintStageResult (Entry->Stages[Index].Result);
      UiRenderPrintf (L"\n");
    } else {
      UiRenderPrintf (L"  ");
      PrintStageNameBounded (Entry->Stages[Index].Stage, NameWidth);
      UiRenderPrintf (L" ");
      PrintStageResult (Entry->Stages[Index].Result);
      UiRenderPrintf (L"\n");
    }
  }
}

STATIC
VOID
PrintHistory (
  IN INT32 Width
  )
{
  EFI_STATUS Status;
  WS_POST_HISTORY_LOG Log;
  UINT32 Count;
  UINTN Index;
  WS_POST_HISTORY_ENTRY Entry;
  CHAR16 TimeBuf[24];
  CHAR16 DurationBuf[32];

  Status = PostHistoryLoad (&Log);
  if (EFI_ERROR (Status)) {
    UiRenderColor (WS_COLOR_WARN);
    UiRenderPrintf (L"\nNo POST history available.\n");
    UiRenderResetColor ();
    UiRenderPrintf (L"Run WSFirmwareCore first to generate persistent history.\n");
    return;
  }

  Status = PostHistoryGetCount (&Count);
  if (EFI_ERROR (Status) || Count == 0) {
    UiRenderPrintf (L"\nNo POST history entries recorded.\n");
    return;
  }

  UiRenderPrintf (L"\n");
  UiRenderColor (WS_COLOR_CYAN);
  UiRenderPrintf (L"POST HISTORY LOG");
  UiRenderResetColor ();
  UiRenderPrintf (L"  (%u entries)\n", Count);

  UiRenderColor (WS_COLOR_DIM);
  UiRenderRepeatChar (L'=', Width);
  UiRenderResetColor ();
  UiRenderPrintf (L"\n");

  for (Index = 0; Index < Count; Index++) {
    Status = PostHistoryGetEntry (Index, &Entry);
    if (EFI_ERROR (Status)) {
      continue;
    }

    UnicodeSPrint (
      TimeBuf,
      sizeof (TimeBuf),
      L"%04u-%02u-%02u %02u:%02u:%02u",
      (UINT32)Entry.Timestamp.Year,
      (UINT32)Entry.Timestamp.Month,
      (UINT32)Entry.Timestamp.Day,
      (UINT32)Entry.Timestamp.Hour,
      (UINT32)Entry.Timestamp.Minute,
      (UINT32)Entry.Timestamp.Second
      );
    PostDisplayFormatDuration (
      Entry.TotalDurationUs,
      DurationBuf,
      sizeof (DurationBuf)
      );

    UiRenderColor (WS_COLOR_BRIGHT);
    if (Width >= 80) {
      UiRenderPrintf (L"[%u] %s  Overall: ", (UINT32)Index, TimeBuf);
      PrintStageResult (Entry.OverallResult);
      UiRenderColor (WS_COLOR_DIM);
      UiRenderPrintf (L"  %s", DurationBuf);
      UiRenderResetColor ();
      UiRenderPrintf (L"\n");
    } else if (Width >= 40) {
      UiRenderPrintf (L"[%u] %s  ", (UINT32)Index, TimeBuf);
      PrintStageResult (Entry.OverallResult);
      UiRenderColor (WS_COLOR_DIM);
      UiRenderPrintf (L"  %s", DurationBuf);
      UiRenderResetColor ();
      UiRenderPrintf (L"\n");
    } else if (Width >= 24) {
      UiRenderPrintf (L"[%u] ", (UINT32)Index);
      PrintStageResult (Entry.OverallResult);
      UiRenderPrintf (L"\n");
      UiRenderColor (WS_COLOR_DIM);
      UiRenderPrintf (L"  %s  %s\n", TimeBuf, DurationBuf);
      UiRenderResetColor ();
    } else {
      UiRenderPrintf (L"[%u] ", (UINT32)Index);
      PrintStageResult (Entry.OverallResult);
      UiRenderPrintf (L"\n");
      UiRenderColor (WS_COLOR_DIM);
      UiRenderPrintf (L"  %02u-%02u  %s\n",
        (UINT32)Entry.Timestamp.Month,
        (UINT32)Entry.Timestamp.Day,
        DurationBuf);
      UiRenderResetColor ();
    }

    PrintEntryDetails (&Entry, Width);

    if (Index + 1 < Count) {
      UiRenderColor (WS_COLOR_DIM);
      UiRenderRepeatChar (L'-', Width >= 40 ? Width - 1 : Width);
      UiRenderResetColor ();
      UiRenderPrintf (L"\n");
    }
  }
}

EFI_STATUS
EFIAPI
WsPostLogViewerEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE *SystemTable
  )
{
  UINTN Columns;
  UINTN Rows;
  UINT32 Count;
  INT32 ConsoleWidth;

  (VOID)ImageHandle;
  (VOID)SystemTable;

  Columns = 80;
  Rows = 25;
  (VOID)UiRendererGetSize (&Columns, &Rows);
  ConsoleWidth = (Columns > 0x7FFFFFFF) ? 0x7FFFFFFF : (INT32)Columns;
  if (ConsoleWidth < 10) {
    ConsoleWidth = 80;
  }

  UiRendererSetSize (
    ConsoleWidth,
    (Rows > 0x7FFFFFFF) ? 0x7FFFFFFF : (INT32)Rows
    );

  UiRenderClearScreen ();

  UiRenderColor (WS_COLOR_DIM);
  UiRenderDrawHLine (
    0,
    0,
    ConsoleWidth,
    L'+',
    L'=',
    L'+'
    );
  UiRenderResetColor ();
  UiRenderSetCursor (2, 1);
  UiRenderColor (WS_COLOR_CYAN);
  PrintBounded (WS_LOG_VIEWER_TITLE, ConsoleWidth - 4);
  UiRenderResetColor ();
  UiRenderColor (WS_COLOR_DIM);
  UiRenderDrawHLine (
    2,
    0,
    ConsoleWidth,
    L'+',
    L'=',
    L'+'
    );
  UiRenderResetColor ();

  PrintHistory (ConsoleWidth);

  if (!EFI_ERROR (PostHistoryGetCount (&Count))) {
    UiRenderPrintf (L"\n");
    UiRenderColor (WS_COLOR_DIM);
    UiRenderPrintf (L"Stages defined: %u  |  History slots: %u/%u\n",
      (UINT32)PostStageCount,
      Count,
      WS_POST_HISTORY_MAX);
    UiRenderResetColor ();
  }

  UiRenderResetColor ();
  return EFI_SUCCESS;
}
