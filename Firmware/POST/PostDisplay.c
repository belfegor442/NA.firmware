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
#include <Library/UefiBootServicesTableLib.h>

#include "WsPostManager.h"
#include "PostDiagnosticTypes.h"
#include "PostDisplayFormat.h"
#include "PostDisplayEvents.h"
#include "../UI/UiRenderer.h"
#include "../UI/UiTheme.h"
#include "../UI/UiLayout.h"

UINT64
PostGetTimeUs (
  VOID
  );

///
/// Wrap extension for small free-running performance counters. The ACPI PM
/// timer used on this platform is 24 bits and wraps every ~4.7 seconds, so a
/// naive "end - start" subtraction underflows to ~2^64 microseconds whenever
/// the wrap happens to fall inside a POST run. Every POST timestamp (stage
/// durations, the header clock, log entries) goes through PostGetTimeUs(),
/// which reconstructs a monotonic tick count here first.
///
STATIC BOOLEAN  mPerfExtended   = FALSE;
STATIC UINT64   mPerfLastTicks  = 0;
STATIC UINT64   mPerfExtension  = 0;

///
/// Resolved at runtime from SMBIOS by the PLATFORM stage (PostStagePlatform.c).
///
CONST CHAR16 *
PostPlatformGetName (
  VOID
  );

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
STATIC INT32  mSysInfoTitleRow;
STATIC INT32  mSysInfoFirstRow;
STATIC INT32  mMetricsTitleRow;
STATIC INT32  mMetricsFirstRow;
STATIC INT32  mModeTitleRow;
STATIC INT32  mModeFirstRow;
STATIC INT32  mQuickInfoTitleRow;
STATIC INT32  mQuickInfoFirstRow;

///
/// GOP framebuffer pixels, cached while sizing the grid. Shown as the
/// RESOLUTION line of the QUICK INFO panel.
///
STATIC UINTN  mGopWidth  = 0;
STATIC UINTN  mGopHeight = 0;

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

  //
  // Make every console device agree with the GOP before sizing the grid;
  // otherwise the splitter can report an oversized serial mode (e.g. 240x56)
  // that the graphics console cannot render.
  //
  UiRendererSyncGraphicsMode ();
  (VOID)UiRendererGetGopResolution (&mGopWidth, &mGopHeight);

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
  mSysInfoTitleRow = Layout.SysInfoTitleRow;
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
      Print (L"   |   BUILD: %d.%d.%d   |   PLATFORM: %s",
        WS_POST_MANAGER_VERSION_MAJOR,
        WS_POST_MANAGER_VERSION_MINOR,
        0,
        PostPlatformGetName ());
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
      Print (L" | %d.%d.%d | %s",
        WS_POST_MANAGER_VERSION_MAJOR,
        WS_POST_MANAGER_VERSION_MINOR,
        0,
        PostPlatformGetName ());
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

  //
  // The running stage gets a full-width accent fill painted with the
  // HEADER attribute so no black-background text punches holes in it.
  //
  if (IsRunning) {
    UiRenderSetCursor (Col, Row);
    UiRenderColor (WS_COLOR_HEADER);
    {
      INT32 C;
      for (C = 0; C < mLeftColEnd - 1; C++) {
        Print (L" ");
      }
    }
    UiRenderSetCursor (Col, Row);
    Print (L">%02X ", Index + 1);
  } else {
    UiRenderColor (WS_COLOR_DIM);
    Print (L" %02X ", Index + 1);
  }

  UiRenderSetCursor (6, Row);
  if (IsRunning) {
    UiRenderColor (WS_COLOR_HEADER);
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
    UiRenderColor (WS_COLOR_HEADER);
  } else {
    UiRenderColor (WS_COLOR_DIM);
  }
  Print (L"  0x%02X  ", PostCode);

  UiRenderSetCursor (37, Row);
  if (DurationUs > 0) {
    PostDisplayFormatDuration (DurationUs, DurationStr, sizeof (DurationStr));
    if (IsRunning) {
      UiRenderColor (WS_COLOR_HEADER);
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
    UiRenderColor (WS_COLOR_HEADER);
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
    case PostModeNormal:     LinesToShow = 4; break;
    case PostModeExtended:   LinesToShow = 6; break;
    case PostModeDiagnostic: LinesToShow = WS_NOISE_MAX_LINES; break;
    default:                 LinesToShow = 4; break;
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
    if (Row >= mSysInfoTitleRow) {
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
PostDisplayDrawSysInfoFrame (
  VOID
  )
{
  UiRenderDrawBoxTitle (mSysInfoTitleRow, mRightColStart, mScreenCols - 1, L"SYSTEM INFO");
}

STATIC
VOID
PostDisplayDrawSysInfo (
  VOID
  )
{
  CONST CHAR16 *Labels[5] = {
    L"CPU",
    L"MEMORY",
    L"STORAGE",
    L"DISPLAY",
    L"NETWORK"
  };
  WS_POST_STAGE Stages[5] = {
    PostStageCpu,
    PostStageMemory,
    PostStageStorage,
    PostStageDisplay,
    PostStageNetwork
  };
  WS_POST_MANAGER_CONTEXT Context;
  INT32 Row;
  UINTN I;
  CHAR16 Buf[48];

  ZeroMem (&Context, sizeof (Context));
  if (EFI_ERROR (WsPostManagerGetContext (&Context))) {
    ZeroMem (&Context, sizeof (Context));
  }

  for (I = 0; I < 5; I++) {
    WS_POST_RESULT StageResult;
    BOOLEAN Found;

    Row = mSysInfoFirstRow + (INT32)I;
    if (Row >= mMetricsTitleRow) {
      break;
    }

    UiRenderClearRowRegion (Row, mRightColStart + 1, mScreenCols - 1);
    UiRenderSetCursor (mRightColStart + 1, Row);
    UiRenderColor (WS_COLOR_DIM);
    Print (L"%-9s", Labels[I]);
    UiRenderResetColor ();

    Found = PostDisplayGetStageResult (&Context, Stages[I], &StageResult);

    if (Found) {
      UiRenderColor (PostDisplayResultColor (StageResult));
      Print (L"%s", PostDisplayResultLabel (StageResult));
      UiRenderResetColor ();
    } else {
      UiRenderColor (WS_COLOR_DIM);
      Print (L"N/A");
      UiRenderResetColor ();
    }
  }

  //
  // Static identity rows. The layout grants up to 10 SYSTEM INFO rows;
  // anything beyond the granted height is clipped by the guard above.
  //
  for (I = 5; I < 10; I++) {
    CONST CHAR16 *Label;
    CONST CHAR16 *Value;

    Row = mSysInfoFirstRow + (INT32)I;
    if (Row >= mMetricsTitleRow) {
      break;
    }

    switch (I) {
      case 5:
        Label = L"POST API";
        UnicodeSPrint (Buf, sizeof (Buf), L"%d.%d.%d",
          WS_POST_MANAGER_VERSION_MAJOR,
          WS_POST_MANAGER_VERSION_MINOR,
          0);
        Value = Buf;
        break;
      case 6:
        Label = L"BUILD";
        Value = L"N/A";
        break;
      case 7:
        Label = L"PLATFORM";
        UnicodeSPrint (Buf, sizeof (Buf), L"%s",
          (PostPlatformGetName () != NULL) ? PostPlatformGetName () : L"N/A");
        Value = Buf;
        break;
      case 8:
        Label = L"UEFI REV";
        UnicodeSPrint (Buf, sizeof (Buf), L"%u.%02u",
          (UINT32)(gST->Hdr.Revision >> 16),
          (UINT32)((gST->Hdr.Revision >> 8) & 0xFF));
        Value = Buf;
        break;
      default:
        Label = L"FIRMWARE";
        Value = L"WS.firmware";
        break;
    }

    UiRenderClearRowRegion (Row, mRightColStart + 1, mScreenCols - 1);
    UiRenderSetCursor (mRightColStart + 1, Row);
    UiRenderColor (WS_COLOR_DIM);
    Print (L"%-9s", Label);
    UiRenderResetColor ();
    UiRenderColor (WS_COLOR_CYAN);
    Print (L"%s", Value);
    UiRenderResetColor ();
  }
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
      UiRenderColor (WS_COLOR_HEADER);
      UiRenderRepeatChar (L' ', mScreenCols - mRightColStart - 1);
      UiRenderSetCursor (mRightColStart + 1, Row);
      UiRenderColor (WS_COLOR_HEADER);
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
PostDisplayQuickInfoRow (
  IN INT32 Row,
  IN CONST CHAR16 *Label,
  IN CONST CHAR16 *Value
  )
{
  INT32 Col;

  if (Row < mQuickInfoFirstRow || Row > mContentEndRow) {
    return;
  }

  Col = mRightColStart + 1;
  UiRenderClearRowRegion (Row, Col, mScreenCols - 1);
  UiRenderSetCursor (Col, Row);
  UiRenderColor (WS_COLOR_DIM);
  Print (L"%-12s", Label);
  UiRenderColor (WS_COLOR_CYAN);
  Print (L"%s", Value != NULL ? Value : L"-");
  UiRenderResetColor ();
}

STATIC
VOID
PostDisplayDrawQuickInfoFrame (
  VOID
  )
{
  INT32 Row;
  UINTN I;
  INT32 Done;
  INT32 Errors;
  INT32 Warnings;
  CHAR16 Val[32];

  UiRenderDrawBoxTitle (mQuickInfoTitleRow, mRightColStart, mScreenCols - 1, L"QUICK INFO");

  //
  // Completed-stage counters are recomputed on every redraw so the panel
  // stays truthful while the sequence runs.
  //
  Done = 0;
  Errors = 0;
  Warnings = 0;
  for (I = 0; I < PostStageCount; I++) {
    if (!mPostDisplayStageKnown[I]) {
      continue;
    }
    if (mPostDisplayStageResults[I] == PostResultNotPerformed) {
      continue;
    }
    Done++;
    if (mPostDisplayStageResults[I] == PostResultError) {
      Errors++;
    } else if (mPostDisplayStageResults[I] == PostResultWarning) {
      Warnings++;
    }
  }

  Row = mQuickInfoFirstRow;

  PostDisplayQuickInfoRow (Row++, L"BOOT DEV", L"N/A");
  PostDisplayQuickInfoRow (Row++, L"BOOT ORDER", L"N/A");

  UnicodeSPrint (Val, sizeof (Val), L"0x%02X", mCurrentPostCode);
  PostDisplayQuickInfoRow (Row++, L"POST CODE", Val);

  PostDisplayModeString (mPostDisplayMode, Val, sizeof (Val));
  PostDisplayQuickInfoRow (Row++, L"MODE", Val);

  UnicodeSPrint (Val, sizeof (Val), L"%u/%u",
    (UINT32)Done, (UINT32)mTotalStages);
  PostDisplayQuickInfoRow (Row++, L"STAGES", Val);

  UnicodeSPrint (Val, sizeof (Val), L"%uE %uW",
    (UINT32)Errors, (UINT32)Warnings);
  PostDisplayQuickInfoRow (Row++, L"ISSUES", Val);

  PostDisplayFormatElapsed (PostGetTimeUs (), Val, sizeof (Val));
  PostDisplayQuickInfoRow (Row++, L"UPTIME", Val);

  UnicodeSPrint (Val, sizeof (Val), L"%dx%d", mScreenCols, mScreenRows);
  PostDisplayQuickInfoRow (Row++, L"CONSOLE", Val);

  if (mGopWidth > 0 && mGopHeight > 0) {
    UnicodeSPrint (Val, sizeof (Val), L"%ux%u",
      (UINT32)mGopWidth, (UINT32)mGopHeight);
  } else {
    UnicodeSPrint (Val, sizeof (Val), L"N/A");
  }
  PostDisplayQuickInfoRow (Row++, L"RESOLUTION", Val);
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

  PostDisplayFormatDuration (DurationUs, DurationStr, sizeof (DurationStr));
  PostDisplayModeString (mPostDisplayMode, ModeStr, sizeof (ModeStr));

  //
  // Full-width accent strip. Every cell (including the text) carries the
  // HEADER attribute: mixing black-background colours here would punch
  // visible holes into the blue bar. RepeatChar clips the fill so the
  // forbidden last cell of the screen is never written.
  //
  UiRenderSetCursor (0, mStatusRow);
  UiRenderColor (WS_COLOR_HEADER);
  UiRenderRepeatChar (L' ', mScreenCols);
  UiRenderSetCursor (0, mStatusRow);

  if (mScreenCols >= 80) {
    Print (L" POST: 0x%02X  |  STAGE: %02u/%u  |  STATUS: %-8s  |  MODE: %s  |  %s",
      PostCode, (UINT32)StageNum, (UINT32)mTotalStages,
      PostDisplayResultLabel (Result), ModeStr, DurationStr);
  } else if (mScreenCols >= 50) {
    Print (L"POST %02X  STAGE %02u/%u  %s  %s",
      PostCode, (UINT32)StageNum, (UINT32)mTotalStages,
      PostDisplayResultLabel (Result), ModeStr);
    if (mScreenCols >= 64) {
      Print (L"  %s", DurationStr);
    }
  } else if (mScreenCols >= 30) {
    Print (L"POST %02X  %02u/%u  %s  %s",
      PostCode, (UINT32)StageNum, (UINT32)mTotalStages,
      PostDisplayResultLabel (Result), ModeStr);
  } else {
    Print (L"%02X %02u/%u %s",
      PostCode, (UINT32)StageNum, (UINT32)mTotalStages,
      PostDisplayResultLabel (Result));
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
  PostDisplayDrawSysInfoFrame ();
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

  //
  // Drop the previous stage's detail lines (the badge and progress bar
  // live outside this region) and refresh the live QUICK INFO values that
  // change per stage: POST CODE, STAGES, ISSUES and UPTIME.
  //
  {
    INT32 DetailRow;
    INT32 BadgeCol;

    BadgeCol = mLeftColEnd - 14;
    DetailRow = mCurrentOpStartRow + 1;
    while (DetailRow < mCurrentOpEndRow) {
      UiRenderClearRowRegion (DetailRow, 1, BadgeCol - 1);
      DetailRow++;
    }
  }

  mDetailWriteRow = mCurrentOpStartRow + 1;

  PostDisplayDrawQuickInfoFrame ();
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
  IN UINT8          StageNumber,
  IN UINT8          PostCode,
  IN CONST CHAR16   *Name,
  IN WS_POST_RESULT Result,
  IN UINT64         DurationUs
  )
{
  CHAR16 DurationStr[32];

  PostDisplayFormatDuration (DurationUs, DurationStr, sizeof (DurationStr));

  if (StageNumber < PostStageCount) {
    mPostDisplayStageResults[StageNumber] = Result;
    mPostDisplayStageKnown[StageNumber] = TRUE;
  }

  if (mPostDisplayLive) {
    //
    // Entry/Complete are bookend stages without a sequence row. Repaint the
    // row and status bar only when this stage owns one; every completion
    // still refreshes the hardware dots, the QUICK INFO counters and the
    // trace view so nothing on the live frame goes stale.
    //
    if (mPostDisplayCurrentStageRow >= 0 && StageNumber == mCurrentStageNum) {
      PostDisplayDrawSequenceRow (mPostDisplayCurrentStageRow, StageNumber - 1,
        PostCode, Name != NULL ? Name : L"Unknown", DurationUs, Result, FALSE);
      PostDisplayDrawStatusBar (PostCode, StageNumber, Result, DurationUs);
    }

    PostDisplayDrawHwStatusDots (NULL);
    PostDisplayDrawQuickInfoFrame ();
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
  UINT64  Counter;
  UINT64  Start;
  UINT64  End;

  //
  // TimerLib contract: GetPerformanceCounter() counts between Start and End
  // and may wrap. Extend a small free-running counter (the 24-bit ACPI PM
  // timer) into a monotonic 64-bit tick count before converting to time.
  // Code that never stops calling this for longer than one wrap period may
  // under-count wraps, which is far less harmful than an underflowed elapsed
  // time or a clock that runs backwards.
  //
  Counter = GetPerformanceCounter ();
  GetPerformanceCounterProperties (&Start, &End);

  if ((End > Start) && (End <= 0x00FFFFFF)) {
    if (!mPerfExtended) {
      mPerfExtended = TRUE;
    } else if (Counter < mPerfLastTicks) {
      mPerfExtension += (End - Start + 1);
    }

    mPerfLastTicks = Counter;
    Counter        = mPerfExtension + Counter;
  }

  //
  // TimerLib already provides a calibrated nanosecond conversion. Avoid
  // multiplying the raw counter by 1,000,000 before division, which can
  // overflow a UINT64 counter value.
  //
  return GetTimeInNanoSecond (Counter) / 1000;
}
