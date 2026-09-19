/** @file
 *  POST Display Implementation - WS.firmware Two-Column Industrial Layout
 *
 *  Two-column layout with multiple titled panels, adaptive sizing,
 *  technical noise/system trace, and mode-specific presentations.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/UefiLib.h>
#include <Library/PrintLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/TimerLib.h>

#include "WsPostManager.h"
#include "PostDiagnosticTypes.h"
#include "PostDisplayFormat.h"
#include "PostDisplayEvents.h"
#include "../UI/UiRenderer.h"
#include "../UI/UiTheme.h"
#include "../UI/UiLayout.h"

/* ===========================================================================
 *  LAYOUT CONSTANTS
 * =========================================================================== */

#define WS_MIN_COLUMNS      60
#define WS_MIN_ROWS         20
#define WS_HEADER_ROWS      2
#define WS_STATUS_ROWS      1
#define WS_FRAME_TOP        0
#define WS_COL_DIV_GAP      1

/* ===========================================================================
 *  LAYOUT VARIABLES
 * =========================================================================== */

STATIC INT32  mScreenCols   = 80;
STATIC INT32  mScreenRows   = 25;

STATIC INT32  mLeftColEnd;
STATIC INT32  mRightColStart;
STATIC INT32  mContentStartRow;
STATIC INT32  mContentEndRow;
STATIC INT32  mStatusRow;

STATIC INT32  mSeqTableTitleRow;
STATIC INT32  mSeqTableHeaderRow;
STATIC INT32  mSeqTableFirstRow;
STATIC INT32  mSeqTableRowCount;
STATIC INT32  mCurrentOpTitleRow;
STATIC INT32  mCurrentOpStartRow;
STATIC INT32  mCurrentOpEndRow;
STATIC INT32  mTraceTitleRow;
STATIC INT32  mTraceFirstRow;
STATIC INT32  mTraceEndRow;
STATIC INT32  mTraceRowCount;

STATIC INT32  mHwStatusTitleRow;
STATIC INT32  mHwStatusFirstRow;
STATIC INT32  mSysInfoFirstRow;
STATIC INT32  mMetricsTitleRow;
STATIC INT32  mMetricsFirstRow;
STATIC INT32  mModeTitleRow;
STATIC INT32  mModeFirstRow;
STATIC INT32  mQuickInfoTitleRow;
STATIC INT32  mQuickInfoFirstRow;

STATIC INT32  mPostDisplayCurrentStageRow = -1;
STATIC INT32  mPostDisplayCurrentDetailRow;
STATIC BOOLEAN mPostDisplayLive = FALSE;
STATIC WS_POST_MODE mPostDisplayMode = PostModeNormal;

STATIC UINT8  mCurrentPostCode;
STATIC UINT8  mCurrentStageNum;
STATIC UINT8  mTotalStages;
STATIC WS_POST_RESULT mPostDisplayStageResults[PostStageCount];
STATIC BOOLEAN mPostDisplayStageKnown[PostStageCount];
STATIC INT32  mDetailWriteRow;

/* ===========================================================================
 *  TECHNICAL NOISE / SYSTEM TRACE BUFFER
 * =========================================================================== */

#define WS_NOISE_MAX_LINES  8

typedef struct {
  CHAR16  Lines[WS_NOISE_MAX_LINES][80];
  UINT64  Timestamps[WS_NOISE_MAX_LINES];
  UINT8   Count;
  UINT8   Index;
} WS_NOISE_BUFFER;

STATIC WS_NOISE_BUFFER mNoiseBuffer;

/* ===========================================================================
 *  LOW-LEVEL HELPERS
 * =========================================================================== */

/* ===========================================================================
 *  BOX DRAWING HELPERS
 * =========================================================================== */

STATIC
VOID
PostDisplayDrawVLine (
  IN INT32 Row
  )
{
  if (Row >= 0 && Row < mScreenRows) {
    UiRenderSetCursor (mLeftColEnd + 1, Row);
    UiRenderColor (WS_COLOR_DIM);
    Print (L"|");
    UiRenderResetColor ();
  }
}

/* ===========================================================================
 *  NOISE / TRACE BUFFER
 * =========================================================================== */

STATIC
VOID
PostDisplayNoiseRender (
  VOID
  );

VOID
PostDisplayNoiseUpdate (
  IN CONST CHAR16 *Line
  )
{
  UINTN Len;
  UINTN Src;
  UINT64 Now;

  if (Line == NULL || mScreenCols < 1) {
    return;
  }

  Now = PostGetTimeUs ();

  Len = 0;
  while (Line[Len] != L'\0' && Len < 77) {
    Len++;
  }

  for (Src = 0; Src < Len; Src++) {
    mNoiseBuffer.Lines[mNoiseBuffer.Index][Src] = Line[Src];
  }
  mNoiseBuffer.Lines[mNoiseBuffer.Index][Len] = L'\0';
  mNoiseBuffer.Timestamps[mNoiseBuffer.Index] = Now;

  mNoiseBuffer.Index = (mNoiseBuffer.Index + 1) % WS_NOISE_MAX_LINES;
  if (mNoiseBuffer.Count < WS_NOISE_MAX_LINES) {
    mNoiseBuffer.Count++;
  }

  if (mPostDisplayLive) {
    PostDisplayNoiseRender ();
  }
}

/* ===========================================================================
 *  LAYOUT INITIALIZATION
 * =========================================================================== */

STATIC
VOID
PostDisplayGetSafeDimensions (
  OUT UINTN *Columns,
  OUT UINTN *Rows
  )
{
  UINTN Cols;
  UINTN Rws;

  if (Columns == NULL || Rows == NULL) {
    return;
  }

  *Columns = 80;
  *Rows = 25;

  if (!EFI_ERROR (UiRendererGetSize (&Cols, &Rws))) {
    *Columns = Cols;
    *Rows = Rws;
  }
}

STATIC
VOID
PostDisplayInitLayout (
  VOID
  )
{
  WS_UI_LAYOUT Layout;
  UINTN Cols;
  UINTN Rows;

  PostDisplayGetSafeDimensions (&Cols, &Rows);
  UiLayoutCalculate (
    (Cols > 0x7FFFFFFF) ? 0x7FFFFFFF : (INT32)Cols,
    (Rows > 0x7FFFFFFF) ? 0x7FFFFFFF : (INT32)Rows,
    (PostStageCount > 255) ? 255 : (UINT8)PostStageCount,
    &Layout);

  mScreenCols = Layout.ScreenCols;
  mScreenRows = Layout.ScreenRows;
  mLeftColEnd = Layout.LeftColEnd;
  mRightColStart = Layout.RightColStart;
  mContentStartRow = Layout.ContentStartRow;
  mContentEndRow = Layout.ContentEndRow;
  mStatusRow = Layout.StatusRow;
  mSeqTableTitleRow = Layout.SeqTableTitleRow;
  mSeqTableHeaderRow = Layout.SeqTableHeaderRow;
  mSeqTableFirstRow = Layout.SeqTableFirstRow;
  mSeqTableRowCount = Layout.SeqTableRowCount;
  mCurrentOpTitleRow = Layout.CurrentOpTitleRow;
  mCurrentOpStartRow = Layout.CurrentOpStartRow;
  mCurrentOpEndRow = Layout.CurrentOpEndRow;
  mTraceTitleRow = Layout.TraceTitleRow;
  mTraceFirstRow = Layout.TraceFirstRow;
  mTraceEndRow = Layout.TraceEndRow;
  mTraceRowCount = Layout.TraceRowCount;
  mHwStatusTitleRow = Layout.HwStatusTitleRow;
  mHwStatusFirstRow = Layout.HwStatusFirstRow;
  mSysInfoFirstRow = Layout.SysInfoFirstRow;
  mMetricsTitleRow = Layout.MetricsTitleRow;
  mMetricsFirstRow = Layout.MetricsFirstRow;
  mModeTitleRow = Layout.ModeTitleRow;
  mModeFirstRow = Layout.ModeFirstRow;
  mQuickInfoTitleRow = Layout.QuickInfoTitleRow;
  mQuickInfoFirstRow = Layout.QuickInfoFirstRow;
  mTotalStages = (PostStageCount > 255) ? 255 : (UINT8)PostStageCount;
  if (mTotalStages == 0) mTotalStages = 1;
  UiRendererSetSize (mScreenCols, mScreenRows);
}


/* ===========================================================================
 *  SECTION RENDERERS
 * =========================================================================== */

STATIC
VOID
PostDisplayDrawHeader (
  VOID
  )
{
  CHAR16 ModeStr[16];

  PostDisplayModeString (mPostDisplayMode, ModeStr, sizeof (ModeStr));

  UiRenderClearRow (0);
  UiRenderClearRow (1);

  if (mScreenCols >= 60) {
    UiRenderSetCursor (0, 0);
    UiRenderColor (WS_COLOR_CYAN);
    Print (L" w ");
    UiRenderColor (WS_COLOR_BRIGHT);
    Print (L"WS.firmware");
    UiRenderResetColor ();

    UiRenderSetCursor (20, 0);
    UiRenderColor (WS_COLOR_CYAN);
    Print (L"WS.FIRMWARE POST ENVIRONMENT");
    UiRenderResetColor ();

    if (mScreenCols >= 50) {
      UiRenderSetCursor (mScreenCols - 10, 0);
      UiRenderColor (WS_COLOR_BADGE);
      Print (L"0x%02X", mCurrentPostCode);
      UiRenderResetColor ();
    }

    UiRenderSetCursor (0, 1);
    UiRenderColor (WS_COLOR_DIM);
    Print (L"BOOT MODE: ");
    UiRenderColor (WS_COLOR_CYAN);
    Print (L"%s", ModeStr);
    UiRenderResetColor ();

    if (mScreenCols >= 80) {
      UiRenderColor (WS_COLOR_DIM);
      Print (L"   |   BUILD: %d.%d.%d   |   PLATFORM: %a",
        WS_POST_MANAGER_VERSION_MAJOR,
        WS_POST_MANAGER_VERSION_MINOR,
        0,
        WS_FIRMWARE_PLATFORM);
      UiRenderResetColor ();

      {
        CHAR16 ElapsedStr[16];
        PostDisplayFormatElapsed (PostGetTimeUs (), ElapsedStr, sizeof (ElapsedStr));
        UiRenderSetCursor (mScreenCols - 12, 1);
        UiRenderColor (WS_COLOR_CYAN);
        Print (L"%s", ElapsedStr);
        UiRenderResetColor ();
      }
    } else {
      UiRenderColor (WS_COLOR_DIM);
      Print (L" | %d.%d.%d | %a",
        WS_POST_MANAGER_VERSION_MAJOR,
        WS_POST_MANAGER_VERSION_MINOR,
        0,
        WS_FIRMWARE_PLATFORM);
      UiRenderResetColor ();
    }
  } else if (mScreenCols >= 32) {
    UiRenderSetCursor (0, 0);
    UiRenderColor (WS_COLOR_CYAN);
    Print (L"WS.firmware");
    UiRenderResetColor ();
    UiRenderSetCursor (mScreenCols - 10, 0);
    UiRenderColor (WS_COLOR_BADGE);
    Print (L"0x%02X", mCurrentPostCode);
    UiRenderResetColor ();

    UiRenderSetCursor (0, 1);
    UiRenderColor (WS_COLOR_DIM);
    Print (L"POST %s | %d.%d.%d",
      ModeStr,
      WS_POST_MANAGER_VERSION_MAJOR,
      WS_POST_MANAGER_VERSION_MINOR,
      0);
    UiRenderResetColor ();
  } else {
    UiRenderSetCursor (0, 0);
    UiRenderColor (WS_COLOR_CYAN);
    Print (L"POST");
    UiRenderResetColor ();
    if (mScreenCols >= 10) {
      UiRenderSetCursor (5, 0);
      Print (L"%02X", mCurrentPostCode);
    }

    UiRenderSetCursor (0, 1);
    UiRenderColor (WS_COLOR_CYAN);
    Print (L"%s", ModeStr);
    UiRenderResetColor ();
  }

  UiRenderDrawHLine (2, 0, mScreenCols, L'+', L'=', L'+');
}
STATIC
VOID
PostDisplayDrawVerticalDividers (
  VOID
  )
{
  INT32 Row;
  for (Row = mContentStartRow; Row <= mContentEndRow; Row++) {
    PostDisplayDrawVLine (Row);
  }
}

STATIC
VOID
PostDisplayDrawSequenceFrame (
  VOID
  )
{
  UiRenderDrawBoxTitle (mSeqTableTitleRow, 0, mLeftColEnd, L"POST SEQUENCE");

  if (mSeqTableHeaderRow < mCurrentOpTitleRow) {
    UiRenderClearRowRegion (mSeqTableHeaderRow, 1, mLeftColEnd);
    UiRenderSetCursor (1, mSeqTableHeaderRow);
    UiRenderColor (WS_COLOR_DIM);
    Print (L" #  STAGE               POST    TIME       STATUS");
    UiRenderResetColor ();
  }
}

STATIC
VOID
PostDisplayDrawSequenceRow (
  IN INT32   Row,
  IN UINT8   Index,
  IN UINT8   PostCode,
  IN CONST CHAR16 *Name,
  IN UINT64  DurationUs,
  IN WS_POST_RESULT Result,
  IN BOOLEAN IsRunning
  )
{
  CHAR16 DurationStr[16];
  INT32 Col;

  if (Row < 0 || Row >= mScreenRows || mLeftColEnd < 2) {
    return;
  }

  UiRenderClearRowRegion (Row, 1, mLeftColEnd);

  //
  // Compact terminals cannot accommodate the full table columns. Render a
  // bounded single-line representation rather than relying on off-screen
  // cursor writes.
  //
  if (mLeftColEnd < 59) {
    INT32 MaxName;
    INT32 NameLen;
    INT32 I;

    MaxName = mLeftColEnd - 13;
    if (MaxName < 1) {
      MaxName = 1;
    }

    UiRenderSetCursor (1, Row);
    UiRenderColor (IsRunning ? WS_COLOR_BADGE : WS_COLOR_DIM);
    Print (L"%02u ", (UINT32)Index + 1);
    UiRenderResetColor ();

    UiRenderColor (IsRunning ? WS_COLOR_BADGE : WS_COLOR_CYAN);
    NameLen = UiRenderStrLen (Name);
    for (I = 0; I < NameLen && I < MaxName; I++) {
      Print (L"%c", Name[I]);
    }
    UiRenderResetColor ();
    Print (L" ");

    if (IsRunning) {
      UiRenderColor (WS_COLOR_BADGE);
      Print (L"[RUN]");
    } else {
      UiRenderColor (PostDisplayResultColor (Result));
      Print (L"%s", PostDisplayResultBracket (Result));
    }
    UiRenderResetColor ();
    return;
  }
  Col = 1;

  UiRenderSetCursor (Col, Row);
  if (IsRunning) {
    UiRenderColor (WS_COLOR_BADGE);
    Print (L" ");
    UiRenderResetColor ();
    UiRenderSetCursor (Col, Row);
    UiRenderColor (WS_COLOR_HIGHLIGHT);
    {
      INT32 C;
      for (C = 0; C < mLeftColEnd - 1; C++) {
        Print (L" ");
      }
    }
    UiRenderResetColor ();
    UiRenderSetCursor (Col, Row);
    UiRenderColor (WS_COLOR_BRIGHT);
    Print (L">%02X ", Index + 1);
  } else {
    UiRenderColor (WS_COLOR_DIM);
    Print (L" %02X ", Index + 1);
  }

  UiRenderSetCursor (6, Row);
  if (IsRunning) {
    UiRenderColor (WS_COLOR_BADGE);
  } else {
    UiRenderColor (WS_COLOR_CYAN);
  }
  {
    INT32 NameLen;
    INT32 Pad;
    NameLen = UiRenderStrLen (Name);
    Print (L"%s", Name);
    Pad = 20 - NameLen;
    while (Pad > 0) {
      Print (L" ");
      Pad--;
    }
  }

  UiRenderSetCursor (27, Row);
  if (IsRunning) {
    UiRenderColor (WS_COLOR_BADGE);
  } else {
    UiRenderColor (WS_COLOR_DIM);
  }
  Print (L"  0x%02X  ", PostCode);

  UiRenderSetCursor (37, Row);
  if (DurationUs > 0) {
    PostDisplayFormatDuration (DurationUs, DurationStr, sizeof (DurationStr));
    if (IsRunning) {
      UiRenderColor (WS_COLOR_BADGE);
    } else {
      UiRenderColor (WS_COLOR_DIM);
    }
    Print (L"%-10s", DurationStr);
  } else {
    UiRenderColor (WS_COLOR_DIM);
    Print (L"  --:--   ");
  }

  UiRenderSetCursor (48, Row);
  if (IsRunning) {
    UiRenderColor (WS_COLOR_BADGE);
    Print (L"[ RUNNING ]");
  } else {
    UiRenderColor (PostDisplayResultColor (Result));
    Print (L"%s", PostDisplayResultBracket (Result));
  }

  UiRenderResetColor ();
}

STATIC
VOID
PostDisplayDrawCurrentOpFrame (
  VOID
  )
{
  UiRenderDrawBoxTitle (mCurrentOpTitleRow, 0, mLeftColEnd, L"CURRENT OPERATION");

  if (mLeftColEnd >= 16) {
    UiRenderSetCursor (mLeftColEnd - 14, mCurrentOpTitleRow);
    if (mPostDisplayCurrentStageRow >= 0) {
      UiRenderColor (WS_COLOR_BADGE);
      Print (L" RUNNING ");
    } else {
      UiRenderColor (WS_COLOR_DIM);
      Print (L"  READY  ");
    }
    UiRenderResetColor ();
  }
}

STATIC
VOID
PostDisplayDrawCurrentOpContent (
  IN UINT8        PostCode,
  IN CONST CHAR16 *Name,
  IN UINT8        StageNum
  )
{
  INT32 Row;
  INT32 RightBadgeCol;

  RightBadgeCol = mLeftColEnd - 14;

  Row = mCurrentOpStartRow;
  UiRenderClearRowRegion (Row, 1, mLeftColEnd);
  UiRenderSetCursor (1, Row);
  UiRenderColor (WS_COLOR_BRIGHT);
  Print (L"%s", Name != NULL ? Name : L"Unknown");
  UiRenderResetColor ();

  UiRenderSetCursor (RightBadgeCol, Row);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"+----------+");
  UiRenderSetCursor (RightBadgeCol, Row + 1);
  Print (L"| POST CODE|");
  UiRenderSetCursor (RightBadgeCol, Row + 2);
  UiRenderColor (WS_COLOR_CYAN);
  Print (L"|  0x%02X    |", PostCode);
  UiRenderResetColor ();
  UiRenderSetCursor (RightBadgeCol, Row + 3);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"+----------+");

  {
    INT32 PRow;
    PRow = mCurrentOpEndRow;
    if (PRow < mTraceTitleRow - 1) {
      UiRenderClearRowRegion (PRow, 1, mLeftColEnd);
      {
        UINT8 Percent;
        Percent = (StageNum * 100) / mTotalStages;
        UiRenderDrawProgressBar (PRow, 2, RightBadgeCol - 3, Percent);
      }
    }
  }

  UiRenderResetColor ();
}

STATIC
VOID
PostDisplayDrawCurrentOpDetails (
  IN CONST CHAR16 *Label,
  IN CONST CHAR16 *Value
  )
{
  INT32 RightBadgeCol;

  RightBadgeCol = mLeftColEnd - 14;

  if (mDetailWriteRow < 0 || mDetailWriteRow >= mCurrentOpEndRow) {
    return;
  }

  UiRenderClearRowRegion (mDetailWriteRow, 1, RightBadgeCol - 1);
  UiRenderSetCursor (1, mDetailWriteRow);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"%s: ", Label);
  UiRenderResetColor ();
  Print (L"%s", Value != NULL ? Value : L"-");
  UiRenderResetColor ();

  mDetailWriteRow++;
}

STATIC
VOID
PostDisplayDrawTraceFrame (
  VOID
  )
{
  UiRenderDrawBoxTitle (mTraceTitleRow, 0, mLeftColEnd, L"SYSTEM TRACE");
}

STATIC
VOID
PostDisplayNoiseRender (
  VOID
  )
{
  UINT8 LinesToShow;
  UINT8 I;
  UINT8 BufIdx;
  INT32 Row;
  CHAR16 TimeStr[16];

  if (!mPostDisplayLive || mNoiseBuffer.Count == 0) {
    return;
  }

  switch (mPostDisplayMode) {
    case PostModeQuick:      LinesToShow = 0; break;
    case PostModeNormal:     LinesToShow = 1; break;
    case PostModeExtended:   LinesToShow = 2; break;
    case PostModeDiagnostic: LinesToShow = 3; break;
    default:                 LinesToShow = 1; break;
  }

  if ((INT32)LinesToShow > mTraceRowCount) {
    LinesToShow = (UINT8)mTraceRowCount;
  }
  if (LinesToShow > mNoiseBuffer.Count) {
    LinesToShow = mNoiseBuffer.Count;
  }

  BufIdx = (mNoiseBuffer.Index + WS_NOISE_MAX_LINES - LinesToShow) %
           WS_NOISE_MAX_LINES;

  Row = mTraceFirstRow + mTraceRowCount - LinesToShow;

  for (I = 0; I < LinesToShow; I++) {
    if (BufIdx >= WS_NOISE_MAX_LINES) {
      BufIdx = 0;
    }
    UiRenderClearRowRegion (Row, 1, mLeftColEnd);
    UiRenderSetCursor (1, Row);
    PostDisplayFormatElapsed (mNoiseBuffer.Timestamps[BufIdx], TimeStr, sizeof (TimeStr));
    UiRenderColor (WS_COLOR_DIM);
    Print (L"[%s]  ", TimeStr);
    UiRenderResetColor ();
    Print (L"%s", mNoiseBuffer.Lines[BufIdx]);
    Row++;
    BufIdx++;
  }

  UiRenderResetColor ();
}

/* Right column panel renderers */

STATIC
BOOLEAN
PostDisplayGetStageResult (
  IN WS_POST_MANAGER_CONTEXT *Context,
  IN WS_POST_STAGE            Stage,
  OUT WS_POST_RESULT          *Result
  )
{
  UINTN Index;

  if (Result == NULL) {
    return FALSE;
  }

  if (Context != NULL) {
    for (Index = 0; Index < Context->StageCount; Index++) {
      if (Context->Stages[Index].Stage == Stage) {
        *Result = Context->Stages[Index].Result;
        return TRUE;
      }
    }
  }

  if ((UINTN)Stage < PostStageCount && mPostDisplayStageKnown[Stage]) {
    *Result = mPostDisplayStageResults[Stage];
    return TRUE;
  }

  return FALSE;
}

STATIC
VOID
PostDisplayDrawHwStatusFrame (
  VOID
  )
{
  UiRenderDrawBoxTitle (mHwStatusTitleRow, mRightColStart, mScreenCols - 1, L"HARDWARE STATUS");
}

STATIC
VOID
PostDisplayDrawHwStatusDots (
  IN WS_POST_MANAGER_CONTEXT *Context
  )
{
  CONST CHAR16 *Names[] = { L"SYS", L"CPU", L"MEM", L"PCI", L"IO", L"STORAGE", L"NET" };
  WS_POST_STAGE StageIds[] = {
    PostStageEntry, PostStageCpu, PostStageMemory, PostStagePci,
    PostStageInput, PostStageStorage, PostStageNetwork
  };
  INT32 I;
  INT32 Row;
  INT32 DotCol;

  DotCol = mRightColStart + 14;

  for (I = 0; I < 7; I++) {
    WS_POST_RESULT StageResult;
    BOOLEAN Found;

    Row = mHwStatusFirstRow + I;
    if (Row >= mSysInfoFirstRow) {
      break;
    }

    UiRenderClearRowRegion (Row, mRightColStart + 1, mScreenCols - 1);
    UiRenderSetCursor (mRightColStart + 1, Row);
    UiRenderColor (WS_COLOR_DIM);
    Print (L"[*] ");
    UiRenderResetColor ();
    Print (L"%-8s", Names[I]);

    Found = PostDisplayGetStageResult (Context, StageIds[I], &StageResult);
    UiRenderSetCursor (DotCol, Row);

    if (!Found) {
      UiRenderColor (WS_COLOR_DIM);
      Print (L".");
    } else {
      switch (StageResult) {
        case PostResultPass:
          UiRenderColor (WS_COLOR_PASS);
          Print (L"*");
          break;
        case PostResultWarning:
          UiRenderColor (WS_COLOR_WARN);
          Print (L"*");
          break;
        case PostResultError:
          UiRenderColor (WS_COLOR_ERROR);
          Print (L"*");
          break;
        default:
          UiRenderColor (WS_COLOR_DIM);
          Print (L".");
          break;
      }
    }

    UiRenderResetColor ();
  }
}
STATIC
VOID
PostDisplayDrawSysInfo (
  VOID
  )
{
  CONST CHAR16 *Labels[] = {
    L"CPU",
    L"MEMORY",
    L"STORAGE",
    L"DISPLAY",
    L"NETWORK"
  };
  WS_POST_STAGE Stages[] = {
    PostStageCpu,
    PostStageMemory,
    PostStageStorage,
    PostStageDisplay,
    PostStageNetwork
  };
  WS_POST_MANAGER_CONTEXT Context;
  INT32 Row;
  UINTN I;

  ZeroMem (&Context, sizeof (Context));
  (VOID)WsPostManagerGetContext (&Context);

  for (I = 0; I < 5; I++) {
    UINTN StageIndex;
    BOOLEAN Found;

    Row = mSysInfoFirstRow + (INT32)I;
    UiRenderClearRowRegion (Row, mRightColStart + 1, mScreenCols - 1);
    UiRenderSetCursor (mRightColStart + 1, Row);
    UiRenderColor (WS_COLOR_DIM);
    Print (L"%-9s", Labels[I]);
    UiRenderResetColor ();

    Found = FALSE;
    for (StageIndex = 0; StageIndex < Context.StageCount; StageIndex++) {
      if (Context.Stages[StageIndex].Stage == Stages[I]) {
        Found = TRUE;
        break;
      }
    }

    if (Found) {
      UiRenderColor (PostDisplayResultColor (Context.Stages[StageIndex].Result));
      Print (L"%s", PostDisplayResultLabel (Context.Stages[StageIndex].Result));
      UiRenderResetColor ();
    } else {
      UiRenderColor (WS_COLOR_DIM);
      Print (L"N/A");
      UiRenderResetColor ();
    }
  }

  Row = mSysInfoFirstRow + 5;
  UiRenderClearRowRegion (Row, mRightColStart + 1, mScreenCols - 1);
  UiRenderSetCursor (mRightColStart + 1, Row);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"POST API  ");
  UiRenderResetColor ();
  Print (L"%d.%d.%d",
    WS_POST_MANAGER_VERSION_MAJOR,
    WS_POST_MANAGER_VERSION_MINOR,
    0);

  Row++;
  UiRenderClearRowRegion (Row, mRightColStart + 1, mScreenCols - 1);
  UiRenderSetCursor (mRightColStart + 1, Row);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"BUILD     N/A");
  UiRenderResetColor ();
}
STATIC
VOID
PostDisplayDrawMetricsFrame (
  VOID
  )
{
  UiRenderDrawBoxTitle (mMetricsTitleRow, mRightColStart, mScreenCols - 1, L"SYSTEM TELEMETRY");

  UiRenderClearRowRegion (mMetricsFirstRow, mRightColStart + 1, mScreenCols - 1);
  UiRenderSetCursor (mRightColStart + 1, mMetricsFirstRow);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"TEMP    ");
  UiRenderResetColor ();
  Print (L" N/A   ");

  UiRenderClearRowRegion (mMetricsFirstRow + 1, mRightColStart + 1, mScreenCols - 1);
  UiRenderSetCursor (mRightColStart + 1, mMetricsFirstRow + 1);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"VOLTAGE ");
  UiRenderResetColor ();
  Print (L"N/A   ");

  UiRenderClearRowRegion (mMetricsFirstRow + 2, mRightColStart + 1, mScreenCols - 1);
  UiRenderSetCursor (mRightColStart + 1, mMetricsFirstRow + 2);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"FAN     ");
  UiRenderResetColor ();
  Print (L"N/A   ");
}

STATIC
VOID
PostDisplayDrawModeFrame (
  VOID
  )
{
  INT32 I;
  CONST CHAR16 *Modes[] = { L"QUICK", L"NORMAL", L"EXTENDED", L"DIAGNOSTIC" };
  WS_POST_MODE ModeIds[] = { PostModeQuick, PostModeNormal, PostModeExtended, PostModeDiagnostic };
  INT32 Row;

  UiRenderDrawBoxTitle (mModeTitleRow, mRightColStart, mScreenCols - 1, L"MODE");

  for (I = 0; I < 4; I++) {
    Row = mModeFirstRow + I;
    if (Row >= mQuickInfoTitleRow) {
      break;
    }
    UiRenderClearRowRegion (Row, mRightColStart + 1, mScreenCols - 1);
    UiRenderSetCursor (mRightColStart + 1, Row);

    if (ModeIds[I] == mPostDisplayMode) {
      UiRenderColor (WS_COLOR_BADGE);
      {
        INT32 C;
        for (C = 0; C < mScreenCols - mRightColStart - 3; C++) {
          Print (L" ");
        }
      }
      UiRenderSetCursor (mRightColStart + 1, Row);
      UiRenderColor (WS_COLOR_BADGE);
      Print (L" %s ", Modes[I]);
    } else {
      UiRenderColor (WS_COLOR_DIM);
      Print (L"  %s", Modes[I]);
    }
    UiRenderResetColor ();
  }
}

STATIC
VOID
PostDisplayDrawQuickInfoFrame (
  VOID
  )
{
  INT32 Row;
  INT32 Col;

  UiRenderDrawBoxTitle (mQuickInfoTitleRow, mRightColStart, mScreenCols - 1, L"QUICK INFO");

  Col = mRightColStart + 1;

  Row = mQuickInfoFirstRow;
  UiRenderClearRowRegion (Row, Col, mScreenCols - 1);
  UiRenderSetCursor (Col, Row);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"BOOT DEV    N/A");

  Row++;
  UiRenderClearRowRegion (Row, Col, mScreenCols - 1);
  UiRenderSetCursor (Col, Row);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"BOOT ORDER  N/A");

  Row++;
  if (Row < mContentEndRow) {
    UiRenderClearRowRegion (Row, Col, mScreenCols - 1);
    UiRenderSetCursor (Col, Row);
    UiRenderColor (WS_COLOR_DIM);
    Print (L"CONSOLE     ");
    UiRenderResetColor ();
    Print (L"%dx%d", mScreenCols, mScreenRows);
  }
}

STATIC
VOID
PostDisplayDrawStatusBar (
  IN UINT8          PostCode,
  IN UINT8          StageNum,
  IN WS_POST_RESULT Result,
  IN UINT64         DurationUs
  )
{
  CHAR16 DurationStr[16];
  CHAR16 ModeStr[16];

  UiRenderClearRow (mStatusRow);
  PostDisplayFormatDuration (DurationUs, DurationStr, sizeof (DurationStr));
  PostDisplayModeString (mPostDisplayMode, ModeStr, sizeof (ModeStr));

  UiRenderSetCursor (0, mStatusRow);

  if (mScreenCols >= 80) {
    UiRenderColor (WS_COLOR_CYAN);
    Print (L" POST: 0x%02X  |  STAGE: %02u/%u  |  STATUS: ",
      PostCode, StageNum, mTotalStages);
    UiRenderColor (PostDisplayResultColor (Result));
    Print (L"%-8s", PostDisplayResultLabel (Result));
    UiRenderColor (WS_COLOR_DIM);
    Print (L"  |  MODE: ");
    UiRenderColor (WS_COLOR_CYAN);
    Print (L"%s", ModeStr);
    UiRenderColor (WS_COLOR_DIM);
    Print (L"  |  ");
    UiRenderColor (WS_COLOR_CYAN);
    Print (L"%s", DurationStr);
  } else if (mScreenCols >= 50) {
    UiRenderColor (WS_COLOR_CYAN);
    Print (L"POST %02X  STAGE %02u/%u  ", PostCode, StageNum, mTotalStages);
    UiRenderColor (PostDisplayResultColor (Result));
    Print (L"%s", PostDisplayResultLabel (Result));
    UiRenderColor (WS_COLOR_DIM);
    Print (L"  %s", ModeStr);
    if (mScreenCols >= 64) {
      Print (L"  %s", DurationStr);
    }
  } else if (mScreenCols >= 30) {
    UiRenderColor (WS_COLOR_CYAN);
    Print (L"POST %02X  %02u/%u  ", PostCode, StageNum, mTotalStages);
    UiRenderColor (PostDisplayResultColor (Result));
    Print (L"%s", PostDisplayResultLabel (Result));
    UiRenderColor (WS_COLOR_DIM);
    Print (L"  %s", ModeStr);
  } else {
    UiRenderColor (WS_COLOR_CYAN);
    Print (L"%02X %02u/%u ", PostCode, StageNum, mTotalStages);
    UiRenderColor (PostDisplayResultColor (Result));
    Print (L"%s", PostDisplayResultLabel (Result));
  }

  UiRenderResetColor ();
}
/* ===========================================================================
 *  FULL FRAME RENDERING
 * =========================================================================== */

STATIC
VOID
PostDisplayLiveFrame (
  VOID
  )
{
  INT32 Row;

  PostDisplayInitLayout ();

  UiRenderClearScreen ();

  mPostDisplayCurrentStageRow = -1;
  mPostDisplayLive = TRUE;
  mDetailWriteRow = mCurrentOpStartRow + 1;
  ZeroMem (&mNoiseBuffer, sizeof (mNoiseBuffer));
  ZeroMem (mPostDisplayStageResults, sizeof (mPostDisplayStageResults));
  ZeroMem (mPostDisplayStageKnown, sizeof (mPostDisplayStageKnown));

  PostDisplayDrawHeader ();
  PostDisplayDrawVerticalDividers ();

  PostDisplayDrawSequenceFrame ();
  PostDisplayDrawCurrentOpFrame ();

  {
    Row = mCurrentOpStartRow + 1;
    while (Row <= mCurrentOpEndRow) {
      UiRenderClearRowRegion (Row, 1, mLeftColEnd);
      Row++;
    }
  }

  PostDisplayDrawTraceFrame ();
  Row = mTraceFirstRow;
  while (Row <= mTraceEndRow) {
    UiRenderClearRowRegion (Row, 1, mLeftColEnd);
    Row++;
  }

  PostDisplayDrawHwStatusFrame ();
  PostDisplayDrawSysInfo ();
  PostDisplayDrawMetricsFrame ();
  PostDisplayDrawModeFrame ();
  PostDisplayDrawQuickInfoFrame ();

  PostDisplayDrawStatusBar (mCurrentPostCode, 0, PostResultPass, 0);
}

/* ===========================================================================
 *  PUBLIC API - BANNER
 * =========================================================================== */

VOID
PostDisplayBanner (
  VOID
  )
{
  mPostDisplayMode = PostModeNormal;
  mCurrentPostCode = 0x00;
  mCurrentStageNum = 0;
  PostDisplayLiveFrame ();
}

/* ===========================================================================
 *  PUBLIC API - STAGE HEADER
 * =========================================================================== */

VOID
PostDisplayStageHeader (
  IN UINT8        StageNumber,
  IN CONST CHAR16 *Name,
  IN UINT8        PostCode
  )
{
  INT32 Row;

  mCurrentPostCode = PostCode;
  mCurrentStageNum = StageNumber;

  if (StageNumber < PostStageCount) {
    mPostDisplayStageResults[StageNumber] = PostResultNotPerformed;
    mPostDisplayStageKnown[StageNumber] = TRUE;
  }

  if (!mPostDisplayLive) {
    UiRenderColor (WS_COLOR_CYAN);
    Print (L"  POST %02X", PostCode);
    UiRenderResetColor ();
    Print (L"  %-14s", Name != NULL ? Name : L"Unknown");
    UiRenderColor (WS_COLOR_DIM);
    Print (L"  STAGE %02u  ", StageNumber);
    UiRenderColor (WS_COLOR_CYAN);
    Print (L"[>> RUNNING]");
    UiRenderResetColor ();
    Print (L"\n");
    return;
  }

  if (mSeqTableRowCount <= 0) {
    return;
  }

  if (StageNumber == 0) {
    StageNumber = 1;
  }

  if (StageNumber > (UINT8)mSeqTableRowCount) {
    //
    // The sequence area is a rolling viewport. Overwrite only the current
    // slot so the previous visible stages remain on screen.
    //
    Row = mSeqTableFirstRow + ((StageNumber - 1) % (UINT8)mSeqTableRowCount);
  } else {
    Row = mSeqTableFirstRow + ((StageNumber > 0) ? StageNumber - 1 : 0);
  }

  PostDisplayDrawSequenceRow (Row, StageNumber - 1, PostCode,
    Name != NULL ? Name : L"Unknown", 0, PostResultPass, TRUE);

  mPostDisplayCurrentStageRow = Row;

  PostDisplayDrawCurrentOpContent (PostCode, Name, StageNumber);
  PostDisplayDrawCurrentOpFrame ();

  PostDisplayDrawHwStatusDots (NULL);

  PostDisplayDrawHeader ();

  PostDisplayDrawStatusBar (PostCode, StageNumber, PostResultPass, 0);

  if (mPostDisplayMode != PostModeQuick) {
    PostDisplayNoiseRender ();
  }

  mDetailWriteRow = mCurrentOpStartRow + 1;
}

/* ===========================================================================
 *  PUBLIC API - DETAIL DISPLAY
 * =========================================================================== */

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
    PostDisplayDrawCurrentOpDetails (Label, Value);
    return;
  }

  UiRenderColor (WS_COLOR_DIM);
  Print (L"    %-22s", Label);
  UiRenderResetColor ();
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

/* ===========================================================================
 *  PUBLIC API - STAGE RESULT
 * =========================================================================== */

VOID
PostDisplayStageResult (
  IN UINT8          PostCode,
  IN CONST CHAR16   *Name,
  IN WS_POST_RESULT Result,
  IN UINT64         DurationUs
  )
{
  CHAR16 DurationStr[32];

  PostDisplayFormatDuration (DurationUs, DurationStr, sizeof (DurationStr));

  if (mCurrentStageNum < PostStageCount) {
    mPostDisplayStageResults[mCurrentStageNum] = Result;
    mPostDisplayStageKnown[mCurrentStageNum] = TRUE;
  }

  if (mPostDisplayLive && mPostDisplayCurrentStageRow >= 0) {
    PostDisplayDrawSequenceRow (mPostDisplayCurrentStageRow, mCurrentStageNum,
      PostCode, Name != NULL ? Name : L"Unknown", DurationUs, Result, FALSE);

    PostDisplayDrawHwStatusDots (NULL);

    PostDisplayDrawStatusBar (PostCode, mCurrentStageNum, Result,
      DurationUs > 0 ? DurationUs : 0);

    PostDisplayNoiseRender ();
    return;
  }

  Print (L"    RESULT       ");
  UiRenderColor (PostDisplayResultColor (Result));
  Print (L"[%s]", PostDisplayResultLabel (Result));
  UiRenderResetColor ();
  UiRenderColor (WS_COLOR_DIM);
  Print (L"  POST 0x%02X  %-14s  %10s", PostCode,
    Name != NULL ? Name : L"Unknown", DurationStr);
  UiRenderResetColor ();
  Print (L"\n\n");
}

/* ===========================================================================
 *  PUBLIC API - LEGACY RESULT
 * =========================================================================== */

VOID
PostDisplayResult (
  IN WS_POST_RESULT Result,
  IN UINT64         DurationUs
  )
{
  CHAR16 DurationStr[32];

  PostDisplayFormatDuration (DurationUs, DurationStr, sizeof (DurationStr));

  Print (L"    RESULT       ");
  UiRenderColor (PostDisplayResultColor (Result));
  Print (L"[%s]", PostDisplayResultLabel (Result));
  UiRenderResetColor ();
  UiRenderColor (WS_COLOR_DIM);
  Print (L"  %10s", DurationStr);
  UiRenderResetColor ();
  Print (L"\n\n");
}

/* ===========================================================================
 *  PUBLIC API - SUMMARY
 * =========================================================================== */

STATIC
VOID
PostDisplaySummaryStats (
  IN WS_POST_MANAGER_CONTEXT *Context,
  IN INT32 StartRow
  )
{
  CHAR16 TotalStr[32];

  PostDisplayFormatDuration (Context->TotalDurationUs, TotalStr, sizeof (TotalStr));

  UiRenderDrawBoxTitle (StartRow, 1, mLeftColEnd - 1, L"RESULT");

  UiRenderClearRowRegion (StartRow + 1, 2, mLeftColEnd - 2);
  UiRenderSetCursor (2, StartRow + 1);
  Print (L"  %-16s", L"OVERALL");
  UiRenderColor (PostDisplayResultColor (Context->OverallResult));
  Print (L"[%s]", PostDisplayResultLabel (Context->OverallResult));
  UiRenderResetColor ();

  UiRenderClearRowRegion (StartRow + 2, 2, mLeftColEnd - 2);
  UiRenderSetCursor (2, StartRow + 2);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"  %-16s", L"Elapsed");
  UiRenderResetColor ();
  Print (L" %s", TotalStr);

  UiRenderClearRowRegion (StartRow + 3, 2, mLeftColEnd - 2);
  UiRenderSetCursor (2, StartRow + 3);
  UiRenderColor (WS_COLOR_PASS);
  Print (L"PASS %u", Context->Stats.PassCount);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"  ");
  UiRenderColor (WS_COLOR_WARN);
  Print (L"WARN %u", Context->Stats.WarningCount);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"  ");
  UiRenderColor (WS_COLOR_ERROR);
  Print (L"FAIL %u", Context->Stats.ErrorCount);
  UiRenderResetColor ();

  UiRenderDrawBoxEnd (StartRow + 4, 1, mLeftColEnd - 1);
}

VOID
PostDisplaySummary (
  IN WS_POST_MANAGER_CONTEXT *Context
  )
{
  UINTN Index;
  INT32 Row;
  CHAR16 SlowestStr[32];
  CHAR16 FastestStr[32];

  if (Context == NULL) {
    return;
  }

  PostDisplayInitLayout ();

  if (mPostDisplayLive) {
    UiRenderClearScreen ();
    mPostDisplayLive = FALSE;
  }

  UiRenderSetCursor (0, 0);
  UiRenderDrawHLine (0, 0, mScreenCols, L'+', L'=', L'+');

  UiRenderSetCursor (0, 1);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"| ");
  UiRenderColor (WS_COLOR_CYAN);
  Print (L"WS.FIRMWARE POST | POST SEQUENCE SUMMARY");
  UiRenderResetColor ();
  UiRenderPadTo (mScreenCols - 2);
  UiRenderSetCursor (mScreenCols - 2, 1);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"|");

  UiRenderDrawHLine (2, 0, mScreenCols, L'+', L'=', L'+');

  UiRenderSetCursor (0, 3);
  UiRenderColor (WS_COLOR_DIM);
  Print (L" #  STAGE           POST    TIME       STATUS");
  UiRenderResetColor ();

  Row = 4;
  for (Index = 0; Index < Context->StageCount; Index++) {
    if (Context->Stages[Index].Stage == PostStageEntry ||
        Context->Stages[Index].Stage == PostStageComplete) {
      continue;
    }

    if (Row >= mStatusRow) {
      break;
    }

    PostDisplayDrawSequenceRow (Row, (UINT8)Index,
      Context->Stages[Index].PostCode,
      PostGetStageName (Context->Stages[Index].Stage),
      Context->Stages[Index].DurationUs,
      Context->Stages[Index].Result,
      FALSE);
    Row++;
  }

  if (Row + 5 < mStatusRow) {
    PostDisplaySummaryStats (Context, Row + 1);
  }

  if (Context->Stats.SlowestStageUs > 0 && Row + 7 < mStatusRow) {
    PostDisplayFormatDuration (Context->Stats.SlowestStageUs, SlowestStr, sizeof (SlowestStr));
    UiRenderSetCursor (2, Row + 7);
    UiRenderColor (WS_COLOR_DIM);
    Print (L"Slowest: %s", SlowestStr);
    UiRenderResetColor ();
  }

  if (Context->Stats.FastestStageUs > 0 && Row + 8 < mStatusRow) {
    PostDisplayFormatDuration (Context->Stats.FastestStageUs, FastestStr, sizeof (FastestStr));
    UiRenderSetCursor (2, Row + 8);
    UiRenderColor (WS_COLOR_DIM);
    Print (L"Fastest: %s", FastestStr);
    UiRenderResetColor ();
  }

  PostDisplayDrawStatusBar (
    Context->Stages[Context->StageCount > 0 ? Context->StageCount - 1 : 0].PostCode,
    (UINT8)Context->StageCount,
    Context->OverallResult,
    Context->TotalDurationUs);
}

/* ===========================================================================
 *  PUBLIC API - COMPACT SUMMARY
 * =========================================================================== */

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

  PostDisplayInitLayout ();
  mPostDisplayLive = FALSE;
  UiRenderClearScreen ();
  UiRenderResetColor ();
  UiRenderDrawHLine (0, 0, mScreenCols, L'+', L'=', L'+');

  UiRenderSetCursor (0, 1);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"| ");
  UiRenderColor (WS_COLOR_CYAN);
  Print (L"WS.FIRMWARE POST | COMPACT DIAGNOSTICS");
  UiRenderResetColor ();
  UiRenderPadTo (mScreenCols - 2);
  UiRenderSetCursor (mScreenCols - 2, 1);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"|");

  UiRenderDrawHLine (2, 0, mScreenCols, L'+', L'=', L'+');

  for (Index = 0; Index < Context->StageCount; Index++) {
    if (Context->Stages[Index].Stage == PostStageEntry ||
        Context->Stages[Index].Stage == PostStageComplete) {
      continue;
    }

    PostDisplayFormatDuration (
      Context->Stages[Index].DurationUs,
      DurationStr,
      sizeof (DurationStr)
      );

    if (mScreenCols >= 60) {
      Print (L"  %02X  %-14s  ",
        Context->Stages[Index].PostCode,
        PostGetStageName (Context->Stages[Index].Stage));

      UiRenderColor (PostDisplayResultColor (Context->Stages[Index].Result));
      Print (L"[%s]", PostDisplayResultLabel (Context->Stages[Index].Result));
      UiRenderResetColor ();
      Print (L" %10s\n", DurationStr);
    } else {
      INT32 NameLimit;
      INT32 NameLen;
      INT32 NameIndex;

      NameLimit = mScreenCols - 16;
      if (NameLimit < 1) {
        NameLimit = 1;
      }
      NameLen = UiRenderStrLen (PostGetStageName (Context->Stages[Index].Stage));

      Print (L"  %02X ", Context->Stages[Index].PostCode);
      for (NameIndex = 0; NameIndex < NameLen && NameIndex < NameLimit; NameIndex++) {
        Print (L"%c", PostGetStageName (Context->Stages[Index].Stage)[NameIndex]);
      }
      Print (L" ");
      UiRenderColor (PostDisplayResultColor (Context->Stages[Index].Result));
      Print (L"%s", PostDisplayResultLabel (Context->Stages[Index].Result));
      UiRenderResetColor ();
      if (mScreenCols >= 40) {
        Print (L" %s", DurationStr);
      }
      Print (L"\n");
    }
  }

  Print (L"\n  RESULT  ");
  UiRenderColor (PostDisplayResultColor (Context->OverallResult));
  Print (L"[%s]", PostDisplayResultLabel (Context->OverallResult));
  UiRenderResetColor ();
  Print (L"\n\n");
}

/* ===========================================================================
 *  PUBLIC API - MODE SELECTION
 * =========================================================================== */

VOID
PostDisplayModeSelection (
  IN WS_POST_MODE CurrentMode
  )
{
  CONST CHAR16 *Names[] = {
    L"Diagnostic",
    L"Normal",
    L"Extended",
    L"Quick"
  };
  CONST CHAR16 *Keys[] = { L"D", L"N", L"E", L"Q" };
  WS_POST_MODE Modes[] = {
    PostModeDiagnostic,
    PostModeNormal,
    PostModeExtended,
    PostModeQuick
  };
  UINTN Index;

  UiRenderColor (WS_COLOR_DIM);
  Print (L"\n  POST mode: ");
  UiRenderResetColor ();

  for (Index = 0; Index < 4; Index++) {
    if (Modes[Index] == CurrentMode) {
      UiRenderColor (WS_COLOR_BADGE);
    } else {
      UiRenderColor (WS_COLOR_INFO);
    }

    Print (L"[%s]%s", Keys[Index], Names[Index]);
    UiRenderResetColor ();

    if (Index < 3) {
      UiRenderColor (WS_COLOR_DIM);
      Print (L"  ");
      UiRenderResetColor ();
    }
  }

  UiRenderColor (WS_COLOR_DIM);
  Print (L"  (default in 1.5s)");
  UiRenderResetColor ();
}
/* ===========================================================================
 *  PUBLIC API - DIAGNOSTIC CONSOLE HEADER
 * =========================================================================== */

VOID
PostDisplayDiagnosticHeader (
  IN CONST WS_POST_MANAGER_CONTEXT *Context
  )
{
  UiRenderDrawHLine (0, 0, mScreenCols, L'+', L'=', L'+');
  UiRenderSetCursor (0, 1);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"| ");
  UiRenderColor (WS_COLOR_CYAN);
  Print (L"WS.FIRMWARE POST | DIAGNOSTIC CONSOLE");
  UiRenderResetColor ();
  UiRenderPadTo (mScreenCols - 2);
  UiRenderSetCursor (mScreenCols - 2, 1);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"|");
  UiRenderDrawHLine (2, 0, mScreenCols, L'+', L'=', L'+');

  if (Context != NULL) {
    Print (L"\n  %-16s", L"Result");
    UiRenderColor (PostDisplayResultColor (Context->OverallResult));
    Print (L"[%s]", PostDisplayResultLabel (Context->OverallResult));
    UiRenderResetColor ();
    Print (L"\n  %-16s %lu us\n\n", L"Elapsed", Context->TotalDurationUs);
  }
}

/* ===========================================================================
 *  PUBLIC API - BURN-IN DISPLAY
 * =========================================================================== */

VOID
PostDisplayBurnInHeader (
  IN UINT8        CurrentRun,
  IN UINT8        TotalRuns,
  IN CONST CHAR16 *StageName
  )
{
  UiRenderDrawHLine (0, 0, mScreenCols, L'+', L'=', L'+');
  UiRenderSetCursor (0, 1);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"| ");
  UiRenderColor (WS_COLOR_ERROR);
  Print (L"WS.FIRMWARE POST | BURN-IN ENGINE");
  UiRenderResetColor ();
  UiRenderPadTo (mScreenCols - 2);
  UiRenderSetCursor (mScreenCols - 2, 1);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"|");
  UiRenderDrawHLine (2, 0, mScreenCols, L'+', L'=', L'+');

  UiRenderColor (WS_COLOR_BRIGHT);
  Print (L"\n  RUN       %02u / %02u\n", CurrentRun, TotalRuns);
  UiRenderResetColor ();
  UiRenderColor (WS_COLOR_DIM);
  Print (L"  STAGE     %s\n", StageName != NULL ? StageName : L"-");
  Print (L"  STATE     ");
  UiRenderColor (WS_COLOR_CYAN);
  Print (L"RUNNING");
  UiRenderResetColor ();
  Print (L"\n");
}

VOID
PostDisplayBurnInRunResult (
  IN UINT8          Run,
  IN UINT8          Total,
  IN WS_POST_RESULT Result,
  IN UINT64         DurationUs
  )
{
  CHAR16 DurationStr[32];

  PostDisplayFormatDuration (DurationUs, DurationStr, sizeof (DurationStr));

  UiRenderColor (WS_COLOR_DIM);
  Print (L"  RUN  %02u/%02u  ", Run, Total);
  UiRenderResetColor ();
  UiRenderColor (PostDisplayResultColor (Result));
  Print (L"RESULT=%-4s", PostDisplayResultLabel (Result));
  UiRenderResetColor ();
  UiRenderColor (WS_COLOR_DIM);
  Print (L"  TIME=%s\n", DurationStr);
  UiRenderResetColor ();
}

VOID
PostDisplayBurnInSummary (
  IN CONST WS_POST_BURNIN_RESULT *Result
  )
{
  CHAR16 MinStr[32];
  CHAR16 MaxStr[32];
  CHAR16 AvgStr[32];
  INT32 BoxRow;

  if (Result == NULL) {
    return;
  }

  PostDisplayFormatDuration (Result->MinDurationUs, MinStr, sizeof (MinStr));
  PostDisplayFormatDuration (Result->MaxDurationUs, MaxStr, sizeof (MaxStr));
  PostDisplayFormatDuration (Result->AverageDurationUs, AvgStr, sizeof (AvgStr));

  BoxRow = mScreenRows - 12;
  if (BoxRow < 2) {
    BoxRow = 2;
  }

  UiRenderDrawBoxTitle (BoxRow, 1, mScreenCols - 2, L"BURN-IN RESULT");

  UiRenderClearRowRegion (BoxRow + 1, 2, mScreenCols - 3);
  UiRenderSetCursor (2, BoxRow + 1);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"  %-18s", L"Requested");
  UiRenderResetColor ();
  Print (L" %u", Result->RequestedRuns);

  UiRenderClearRowRegion (BoxRow + 2, 2, mScreenCols - 3);
  UiRenderSetCursor (2, BoxRow + 2);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"  %-18s", L"Completed");
  UiRenderResetColor ();
  Print (L" %u", Result->CompletedRuns);

  UiRenderClearRowRegion (BoxRow + 3, 2, mScreenCols - 3);
  UiRenderSetCursor (2, BoxRow + 3);
  UiRenderColor (WS_COLOR_PASS);
  Print (L"  %-18s", L"Passed");
  UiRenderResetColor ();
  Print (L" %u", Result->PassedRuns);

  UiRenderClearRowRegion (BoxRow + 4, 2, mScreenCols - 3);
  UiRenderSetCursor (2, BoxRow + 4);
  UiRenderColor (WS_COLOR_ERROR);
  Print (L"  %-18s", L"Failed");
  UiRenderResetColor ();
  Print (L" %u", Result->FailedRuns);

  UiRenderClearRowRegion (BoxRow + 5, 2, mScreenCols - 3);
  UiRenderSetCursor (2, BoxRow + 5);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"  %-18s", L"Aborted");
  UiRenderResetColor ();
  Print (L" %s", Result->Aborted ? L"YES" : L"NO");

  UiRenderClearRowRegion (BoxRow + 6, 2, mScreenCols - 3);
  UiRenderSetCursor (2, BoxRow + 6);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"  %-18s", L"Min duration");
  UiRenderResetColor ();
  Print (L" %s", MinStr);

  UiRenderClearRowRegion (BoxRow + 7, 2, mScreenCols - 3);
  UiRenderSetCursor (2, BoxRow + 7);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"  %-18s", L"Max duration");
  UiRenderResetColor ();
  Print (L" %s", MaxStr);

  UiRenderClearRowRegion (BoxRow + 8, 2, mScreenCols - 3);
  UiRenderSetCursor (2, BoxRow + 8);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"  %-18s", L"Average duration");
  UiRenderResetColor ();
  Print (L" %s", AvgStr);

  if (Result->FirstFailureRun != 0) {
    UiRenderClearRowRegion (BoxRow + 9, 2, mScreenCols - 3);
    UiRenderSetCursor (2, BoxRow + 9);
    UiRenderColor (WS_COLOR_ERROR);
    Print (L"  %-18s", L"First failure");
    UiRenderResetColor ();
    Print (L" pass %u, stage %02X, POST %02X",
      Result->FirstFailureRun,
      Result->FirstFailureStage,
      Result->FirstFailurePostCode);
  }

  UiRenderDrawBoxEnd (BoxRow + 10, 1, mScreenCols - 2);
}

/* ===========================================================================
 *  PUBLIC API - ERROR SCREEN
 * =========================================================================== */

VOID
PostDisplayErrorScreen (
  IN UINT8          PostCode,
  IN CONST CHAR16   *DeviceName,
  IN WS_POST_RESULT Result,
  IN CONST CHAR16   *Message
  )
{
  INT32 Row;

  UiRenderClearScreen ();

  UiRenderSetCursor (0, 0);
  UiRenderColor (WS_COLOR_ERROR);
  UiRenderRepeatChar (L'!', mScreenCols);
  UiRenderResetColor ();

  UiRenderSetCursor (0, 1);
  UiRenderColor (WS_COLOR_ERROR);
  if (mScreenCols >= 30) {
    Print (L"!!");
    UiRenderResetColor ();
    UiRenderColor (WS_COLOR_BRIGHT);
    {
      INT32 Pad;
      Pad = (mScreenCols - 24) / 2;
      while (Pad > 0) {
        Print (L" ");
        Pad--;
      }
    }
    Print (L"POST FAILURE DETECTED");
    UiRenderResetColor ();
    UiRenderColor (WS_COLOR_ERROR);
    UiRenderPadTo (mScreenCols - 2);
    UiRenderSetCursor (mScreenCols - 2, 1);
    Print (L"!!");
  } else {
    UiRenderColor (WS_COLOR_BRIGHT);
    Print (L"POST ERROR");
  }
  UiRenderResetColor ();

  UiRenderSetCursor (0, 2);
  UiRenderColor (WS_COLOR_ERROR);
  UiRenderRepeatChar (L'!', mScreenCols);
  UiRenderResetColor ();

  Row = 4;
  UiRenderDrawBoxTitle (Row, 1, mScreenCols - 2, L"FAILURE DETAILS");
  Row++;

  UiRenderClearRowRegion (Row, 2, mScreenCols - 3);
  UiRenderSetCursor (2, Row);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"  %-16s", L"DEVICE");
  UiRenderResetColor ();
  Print (L" %s", DeviceName != NULL ? DeviceName : L"UNKNOWN");
  Row++;

  UiRenderClearRowRegion (Row, 2, mScreenCols - 3);
  UiRenderSetCursor (2, Row);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"  %-16s", L"POST CODE");
  UiRenderResetColor ();
  UiRenderColor (WS_COLOR_ERROR);
  Print (L" 0x%02X", PostCode);
  UiRenderResetColor ();
  Row++;

  UiRenderClearRowRegion (Row, 2, mScreenCols - 3);
  UiRenderSetCursor (2, Row);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"  %-16s", L"RESULT");
  UiRenderResetColor ();
  UiRenderColor (PostDisplayResultColor (Result));
  Print (L" [%s]", PostDisplayResultLabel (Result));
  UiRenderResetColor ();
  Row++;

  if (Message != NULL) {
    UiRenderClearRowRegion (Row, 2, mScreenCols - 3);
    UiRenderSetCursor (2, Row);
    UiRenderColor (WS_COLOR_DIM);
    Print (L"  %-16s", L"MESSAGE");
    UiRenderResetColor ();
    Print (L" %s", Message);
    Row++;
  }

  UiRenderDrawBoxEnd (Row, 1, mScreenCols - 2);
  Row += 2;

  UiRenderDrawBoxTitle (Row, 1, mScreenCols - 2, L"SYSTEM STATUS");
  Row++;

  UiRenderClearRowRegion (Row, 2, mScreenCols - 3);
  UiRenderSetCursor (2, Row);
  UiRenderColor (PostDisplayResultColor (Result));
  switch (Result) {
    case PostResultError:
      Print (L"  POST execution stopped due to a critical error.");
      break;
    case PostResultWarning:
      Print (L"  POST completed with a warning.");
      break;
    default:
      Print (L"  POST reported status: %s.", PostDisplayResultLabel (Result));
      break;
  }
  UiRenderResetColor ();
  Row++;

  UiRenderClearRowRegion (Row, 2, mScreenCols - 3);
  UiRenderSetCursor (2, Row);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"  Check device connections and firmware configuration.");
  UiRenderResetColor ();
  Row++;

  UiRenderDrawBoxEnd (Row, 1, mScreenCols - 2);

  UiRenderSetCursor (0, mScreenRows - 1);
  UiRenderColor (WS_COLOR_ERROR);
  UiRenderRepeatChar (L'!', mScreenCols);
  UiRenderResetColor ();
}

/* ===========================================================================
 *  PUBLIC API - MODE SETTER
 * =========================================================================== */

VOID
PostDisplaySetMode (
  IN WS_POST_MODE Mode
  )
{
  mPostDisplayMode = Mode;
}

/* ===========================================================================
 *  PUBLIC API - TIME
 * =========================================================================== */

UINT64
PostGetTimeUs (
  VOID
  )
{
  //
  // TimerLib already provides a calibrated nanosecond conversion. Avoid
  // multiplying the raw counter by 1,000,000 before division, which can
  // overflow a UINT64 counter value.
  //
  return GetTimeInNanoSecond (GetPerformanceCounter ()) / 1000;
}
