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
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/PrintLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/TimerLib.h>

#include "WsPostManager.h"
#include "PostDiagnosticEngine.h"

/* ===========================================================================
 *  COLOR PALETTE
 * =========================================================================== */

#define WS_COLOR_NORMAL   EFI_TEXT_ATTR (EFI_LIGHTGRAY,  EFI_BLACK)
#define WS_COLOR_HEADER   EFI_TEXT_ATTR (EFI_WHITE,      EFI_BLUE)
#define WS_COLOR_ACCENT   EFI_TEXT_ATTR (EFI_LIGHTCYAN,  EFI_BLACK)
#define WS_COLOR_INFO     EFI_TEXT_ATTR (EFI_LIGHTCYAN,  EFI_BLACK)
#define WS_COLOR_PASS     EFI_TEXT_ATTR (EFI_LIGHTGREEN, EFI_BLACK)
#define WS_COLOR_WARN     EFI_TEXT_ATTR (EFI_YELLOW,     EFI_BLACK)
#define WS_COLOR_ERROR    EFI_TEXT_ATTR (EFI_LIGHTRED,   EFI_BLACK)
#define WS_COLOR_MUTED    EFI_TEXT_ATTR (EFI_DARKGRAY,   EFI_BLACK)
#define WS_COLOR_DIM      EFI_TEXT_ATTR (EFI_DARKGRAY,   EFI_BLACK)
#define WS_COLOR_BRIGHT   EFI_TEXT_ATTR (EFI_WHITE,      EFI_BLACK)
#define WS_COLOR_CYAN     EFI_TEXT_ATTR (EFI_LIGHTCYAN,  EFI_BLACK)
#define WS_COLOR_HIGHLIGHT EFI_TEXT_ATTR (EFI_BLACK,     EFI_CYAN)
#define WS_COLOR_BADGE    EFI_TEXT_ATTR (EFI_BLACK,      EFI_CYAN)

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

  {
    UINTN Cols = 0;
    UINTN Rows = 0;
    gST->ConOut->QueryMode (gST->ConOut, gST->ConOut->Mode->Mode, &Cols, &Rows);
    if (Cols == 0 || Rows == 0) {
      return FALSE;
    }
    if ((UINTN)Row >= Rows || (UINTN)Column >= Cols) {
      return FALSE;
    }
  }

  return !EFI_ERROR (gST->ConOut->SetCursorPosition (
    gST->ConOut, (UINTN)Column, (UINTN)Row));
}

STATIC
VOID
PostDisplayClearRow (
  IN INT32 Row
  )
{
  INT32 Index;

  if (!PostDisplaySetCursor (0, Row)) {
    return;
  }

  PostDisplayColor (WS_COLOR_NORMAL);
  for (Index = 0; Index < mScreenCols; Index++) {
    Print (L" ");
  }
  PostDisplaySetCursor (0, Row);
}

STATIC
VOID
PostDisplayClearRowRegion (
  IN INT32 Row,
  IN INT32 StartCol,
  IN INT32 EndCol
  )
{
  INT32 Index;

  if (!PostDisplaySetCursor (StartCol, Row)) {
    return;
  }

  for (Index = StartCol; Index < EndCol && Index < mScreenCols; Index++) {
    Print (L" ");
  }
  PostDisplaySetCursor (StartCol, Row);
}

STATIC
VOID
PostDisplayRepeatChar (
  IN CHAR16  Char,
  IN INT32   Count
  )
{
  INT32 Index;

  for (Index = 0; Index < Count; Index++) {
    Print (L"%c", Char);
  }
}

STATIC
VOID
PostDisplayPadTo (
  IN INT32 Col
  )
{
  INT32 Current;
  Current = Col;
  while (Current < mScreenCols) {
    Print (L" ");
    Current++;
  }
}

STATIC
INT32
PostDisplayStrLen (
  IN CONST CHAR16 *Str
  )
{
  INT32 Len = 0;
  if (Str != NULL) {
    while (Str[Len] != L'\0') {
      Len++;
    }
  }
  return Len;
}

/* ===========================================================================
 *  FORMATTING HELPERS
 * =========================================================================== */

STATIC
VOID
PostDisplayFormatDuration (
  IN  UINT64 DurationUs,
  OUT CHAR16 *Buf,
  IN  UINTN   BufSize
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
VOID
PostDisplayFormatElapsed (
  IN  UINT64 ElapsedUs,
  OUT CHAR16 *Buf,
  IN  UINTN   BufSize
  )
{
  UINT32 TotalSec;
  UINT32 Hour;
  UINT32 Min;
  UINT32 Sec;

  if (Buf == NULL || BufSize == 0) {
    return;
  }

  TotalSec = (UINT32)(ElapsedUs / 1000000);
  Hour = TotalSec / 3600;
  Min = (TotalSec % 3600) / 60;
  Sec = TotalSec % 60;
  UnicodeSPrint (Buf, BufSize, L"%02u:%02u:%02u", Hour, Min, Sec);
}

STATIC
VOID
PostDisplayModeString (
  IN  WS_POST_MODE Mode,
  OUT CHAR16       *Buf,
  IN  UINTN         BufSize
  )
{
  switch (Mode) {
    case PostModeQuick:      UnicodeSPrint (Buf, BufSize, L"QUICK");      break;
    case PostModeNormal:     UnicodeSPrint (Buf, BufSize, L"NORMAL");     break;
    case PostModeExtended:   UnicodeSPrint (Buf, BufSize, L"EXTENDED");   break;
    case PostModeDiagnostic: UnicodeSPrint (Buf, BufSize, L"DIAGNOSTIC"); break;
    default:                 UnicodeSPrint (Buf, BufSize, L"UNKNOWN");    break;
  }
}

STATIC
UINTN
PostDisplayResultColor (
  IN WS_POST_RESULT Result
  )
{
  switch (Result) {
    case PostResultPass:        return WS_COLOR_PASS;
    case PostResultWarning:     return WS_COLOR_WARN;
    case PostResultError:       return WS_COLOR_ERROR;
    case PostResultSkipped:     return WS_COLOR_MUTED;
    case PostResultUnavailable: return WS_COLOR_DIM;
    default:                    return WS_COLOR_DIM;
  }
}

STATIC
CONST CHAR16 *
PostDisplayResultSymbol (
  IN WS_POST_RESULT Result
  )
{
  switch (Result) {
    case PostResultPass:         return L"+";
    case PostResultWarning:      return L"!";
    case PostResultError:        return L"x";
    case PostResultSkipped:      return L"-";
    case PostResultUnavailable:  return L"o";
    case PostResultNotPerformed: return L"-";
    default:                     return L"?";
  }
}

STATIC
CONST CHAR16 *
PostDisplayResultLabel (
  IN WS_POST_RESULT Result
  )
{
  switch (Result) {
    case PostResultPass:         return L"OK";
    case PostResultWarning:      return L"WARN";
    case PostResultError:        return L"FAIL";
    case PostResultSkipped:      return L"SKIP";
    case PostResultUnavailable:  return L" N/A";
    case PostResultNotPerformed: return L" -- ";
    default:                     return L" ?? ";
  }
}

STATIC
CONST CHAR16 *
PostDisplayResultBracket (
  IN WS_POST_RESULT Result
  )
{
  switch (Result) {
    case PostResultPass:         return L"[  OK  ]";
    case PostResultWarning:      return L"[ WARN ]";
    case PostResultError:        return L"[ FAIL ]";
    case PostResultSkipped:      return L"[ SKIP ]";
    case PostResultUnavailable:  return L"[  N/A ]";
    case PostResultNotPerformed: return L"[  --  ]";
    default:                     return L"[  ??  ]";
  }
}

STATIC
VOID
PostDisplayModeTag (
  IN WS_POST_MODE Mode
  )
{
  switch (Mode) {
    case PostModeQuick:      Print (L"Q"); break;
    case PostModeNormal:     Print (L"N"); break;
    case PostModeExtended:   Print (L"E"); break;
    case PostModeDiagnostic: Print (L"D"); break;
    default:                 Print (L"?"); break;
  }
}

/* ===========================================================================
 *  BOX DRAWING HELPERS
 * =========================================================================== */

STATIC
VOID
PostDisplayDrawHLine (
  IN INT32 Row,
  IN INT32 StartCol,
  IN INT32 EndCol,
  IN CHAR16 LeftChar,
  IN CHAR16 FillChar,
  IN CHAR16 RightChar
  )
{
  if (!PostDisplaySetCursor (StartCol, Row)) {
    return;
  }
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"%c", LeftChar);
  PostDisplayRepeatChar (FillChar, EndCol - StartCol - 2);
  Print (L"%c", RightChar);
  PostDisplayResetColor ();
}

STATIC
VOID
PostDisplayDrawBoxTitle (
  IN INT32 Row,
  IN INT32 StartCol,
  IN INT32 EndCol,
  IN CONST CHAR16 *Title
  )
{
  INT32 TitleLen;
  INT32 Pad;

  if (!PostDisplaySetCursor (StartCol, Row)) {
    return;
  }

  TitleLen = PostDisplayStrLen (Title);

  PostDisplayColor (WS_COLOR_DIM);
  Print (L"+");
  if (TitleLen > 0) {
    Print (L" ");
    PostDisplayColor (WS_COLOR_CYAN);
    Print (L"%s", Title);
    PostDisplayColor (WS_COLOR_DIM);
    Print (L" ");
    TitleLen += 4;
  }
  Pad = EndCol - StartCol - TitleLen - 2;
  if (Pad > 0) {
    PostDisplayRepeatChar (L'-', Pad);
  }
  Print (L"+");
  PostDisplayResetColor ();
}

STATIC
VOID
PostDisplayDrawBoxEnd (
  IN INT32 Row,
  IN INT32 StartCol,
  IN INT32 EndCol
  )
{
  PostDisplayDrawHLine (Row, StartCol, EndCol, L'+', L'-', L'+');
}

STATIC
VOID
PostDisplayDrawVLine (
  IN INT32 Row
  )
{
  if (Row >= 0 && Row < mScreenRows) {
    PostDisplaySetCursor (mLeftColEnd + 1, Row);
    PostDisplayColor (WS_COLOR_DIM);
    Print (L"|");
    PostDisplayResetColor ();
  }
}

STATIC
VOID
PostDisplayDrawVLineRange (
  IN INT32 StartRow,
  IN INT32 EndRow
  )
{
  INT32 Row;
  for (Row = StartRow; Row <= EndRow; Row++) {
    PostDisplayDrawVLine (Row);
  }
}

STATIC
VOID
PostDisplayDrawProgressBar (
  IN INT32 Row,
  IN INT32 Col,
  IN INT32 Width,
  IN UINT8 Percent
  )
{
  INT32 FillWidth;
  INT32 I;
  INT32 BarWidth;

  if (!PostDisplaySetCursor (Col, Row)) {
    return;
  }

  if (Width < 8) {
    Width = 8;
  }
  BarWidth = Width - 6;
  if (BarWidth < 4) {
    BarWidth = 4;
  }

  FillWidth = (BarWidth * (UINT32)Percent) / 100;

  PostDisplayColor (WS_COLOR_DIM);
  Print (L"[");
  PostDisplayColor (WS_COLOR_CYAN);
  for (I = 0; I < FillWidth; I++) {
    Print (L"=");
  }
  if (Percent < 100 && FillWidth < BarWidth) {
    Print (L">");
    FillWidth++;
  }
  PostDisplayColor (WS_COLOR_DIM);
  for (I = FillWidth; I < BarWidth; I++) {
    Print (L" ");
  }
  Print (L"]");
  PostDisplayColor (WS_COLOR_CYAN);
  Print (L" %3u%%", Percent);
  PostDisplayResetColor ();
}

STATIC
VOID
PostDisplayDrawBarGraph (
  IN INT32 Row,
  IN INT32 Col,
  IN INT32 Width,
  IN UINT8 Percent
  )
{
  INT32 FillWidth;
  INT32 I;

  if (!PostDisplaySetCursor (Col, Row)) {
    return;
  }

  if (Width < 1) {
    Width = 1;
  }
  FillWidth = (Width * (UINT32)Percent) / 100;

  PostDisplayColor (WS_COLOR_DIM);
  Print (L"[");
  PostDisplayColor (WS_COLOR_CYAN);
  for (I = 0; I < FillWidth; I++) {
    Print (L"=");
  }
  PostDisplayColor (WS_COLOR_DIM);
  for (I = FillWidth; I < Width; I++) {
    Print (L" ");
  }
  Print (L"]");
  PostDisplayResetColor ();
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

  if (Line == NULL) {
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
PostDisplayInitLayout (
  VOID
  )
{
  if (gST != NULL && gST->ConOut != NULL && gST->ConOut->Mode != NULL) {
    UINTN Cols = 0;
    UINTN Rows = 0;
    gST->ConOut->QueryMode (gST->ConOut, gST->ConOut->Mode->Mode, &Cols, &Rows);
    if (Cols >= WS_MIN_COLUMNS && Rows >= WS_MIN_ROWS) {
      mScreenCols = (INT32)Cols;
      mScreenRows = (INT32)Rows;
    } else if (Cols > 0 && Rows > 0) {
      mScreenCols = (INT32)Cols;
      mScreenRows = (INT32)Rows;
    }
  }

  mLeftColEnd     = (mScreenCols * 60) / 100;
  mRightColStart  = mLeftColEnd + WS_COL_DIV_GAP + 1;
  mContentStartRow = WS_HEADER_ROWS + 1;
  mContentEndRow   = mScreenRows - WS_STATUS_ROWS - 1;
  mStatusRow       = mScreenRows - 1;

  mTotalStages = (UINT8)PostStageCount;

  {
    INT32 AvailRows;
    INT32 LeftAvail;
    INT32 RightAvail;

    AvailRows = mContentEndRow - mContentStartRow + 1;

    mSeqTableTitleRow   = mContentStartRow;
    mSeqTableHeaderRow  = mSeqTableTitleRow + 1;
    mSeqTableFirstRow   = mSeqTableHeaderRow + 1;
    mSeqTableRowCount   = mTotalStages;
    if (mSeqTableRowCount > 10) {
      mSeqTableRowCount = 10;
    }

    mCurrentOpTitleRow  = mSeqTableFirstRow + mSeqTableRowCount + 1;
    mCurrentOpStartRow  = mCurrentOpTitleRow + 1;
    mCurrentOpEndRow    = mCurrentOpStartRow + 3;

    mTraceTitleRow      = mCurrentOpEndRow + 2;
    mTraceFirstRow      = mTraceTitleRow + 1;
    LeftAvail           = mContentEndRow - mTraceFirstRow + 1;
    if (LeftAvail < 2) {
      LeftAvail = 2;
    }
    mTraceEndRow        = mTraceFirstRow + LeftAvail - 1;
    mTraceRowCount      = LeftAvail;

    RightAvail = AvailRows;

    mHwStatusTitleRow  = mContentStartRow;
    mHwStatusFirstRow  = mHwStatusTitleRow + 1;
    mSysInfoFirstRow   = mHwStatusFirstRow + 8;

    mMetricsTitleRow   = mSysInfoFirstRow + 8;
    mMetricsFirstRow   = mMetricsTitleRow + 1;

    mModeTitleRow      = mMetricsFirstRow + 4;
    mModeFirstRow      = mModeTitleRow + 1;

    mQuickInfoTitleRow = mModeFirstRow + 5;
    mQuickInfoFirstRow = mQuickInfoTitleRow + 1;
  }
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
  CHAR16 BadgeStr[16];

  PostDisplayModeString (mPostDisplayMode, ModeStr, sizeof (ModeStr));
  UnicodeSPrint (BadgeStr, sizeof (BadgeStr), L"POST 0x%02X", mCurrentPostCode);

  PostDisplaySetCursor (0, 0);
  PostDisplayColor (WS_COLOR_CYAN);
  Print (L" w ");
  PostDisplayColor (WS_COLOR_BRIGHT);
  Print (L"WS.firmware");
  PostDisplayResetColor ();

  PostDisplaySetCursor (20, 0);
  PostDisplayColor (WS_COLOR_CYAN);
  Print (L"WS.FIRMWARE POST ENVIRONMENT");
  PostDisplayResetColor ();

  PostDisplaySetCursor (mScreenCols - 45, 0);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"v%d.%d.%d | %a",
    WS_POST_MANAGER_VERSION_MAJOR,
    WS_POST_MANAGER_VERSION_MINOR,
    0,
    WS_FIRMWARE_PLATFORM);
  PostDisplayResetColor ();

  PostDisplaySetCursor (mScreenCols - 14, 0);
  PostDisplayColor (WS_COLOR_BADGE);
  Print (L" %s ", BadgeStr);
  PostDisplayResetColor ();

  PostDisplaySetCursor (0, 1);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"BOOT MODE: ");
  PostDisplayColor (WS_COLOR_CYAN);
  PostDisplayModeTag (mPostDisplayMode);
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"   |   BUILD: %d.%d.%d   |   PLATFORM: %a",
    WS_POST_MANAGER_VERSION_MAJOR,
    WS_POST_MANAGER_VERSION_MINOR,
    0,
    WS_FIRMWARE_PLATFORM);

  {
    CHAR16 ElapsedStr[16];
    PostDisplayFormatElapsed (PostGetTimeUs (), ElapsedStr, sizeof (ElapsedStr));
    PostDisplaySetCursor (mScreenCols - 16, 1);
    PostDisplayColor (WS_COLOR_CYAN);
    Print (L"%s", ElapsedStr);
    PostDisplayResetColor ();
  }

  PostDisplayDrawHLine (2, 0, mScreenCols, L'+', L'=', L'+');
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
  PostDisplayDrawBoxTitle (mSeqTableTitleRow, 0, mLeftColEnd, L"POST SEQUENCE");

  if (mSeqTableHeaderRow < mCurrentOpTitleRow) {
    PostDisplayClearRowRegion (mSeqTableHeaderRow, 1, mLeftColEnd);
    PostDisplaySetCursor (1, mSeqTableHeaderRow);
    PostDisplayColor (WS_COLOR_DIM);
    Print (L" #  STAGE               POST    TIME       STATUS");
    PostDisplayResetColor ();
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

  if (Row < mSeqTableFirstRow || Row >= mSeqTableFirstRow + mSeqTableRowCount) {
    return;
  }

  PostDisplayClearRowRegion (Row, 1, mLeftColEnd);
  Col = 1;

  PostDisplaySetCursor (Col, Row);
  if (IsRunning) {
    PostDisplayColor (WS_COLOR_BADGE);
    Print (L" ");
    PostDisplayResetColor ();
    PostDisplaySetCursor (Col, Row);
    PostDisplayColor (WS_COLOR_HIGHLIGHT);
    {
      INT32 C;
      for (C = 0; C < mLeftColEnd - 1; C++) {
        Print (L" ");
      }
    }
    PostDisplayResetColor ();
    PostDisplaySetCursor (Col, Row);
    PostDisplayColor (WS_COLOR_BRIGHT);
    Print (L">%02X ", Index + 1);
  } else {
    PostDisplayColor (WS_COLOR_DIM);
    Print (L" %02X ", Index + 1);
  }

  PostDisplaySetCursor (6, Row);
  if (IsRunning) {
    PostDisplayColor (WS_COLOR_BADGE);
  } else {
    PostDisplayColor (WS_COLOR_CYAN);
  }
  {
    INT32 NameLen;
    INT32 Pad;
    NameLen = PostDisplayStrLen (Name);
    Print (L"%s", Name);
    Pad = 20 - NameLen;
    while (Pad > 0) {
      Print (L" ");
      Pad--;
    }
  }

  PostDisplaySetCursor (27, Row);
  if (IsRunning) {
    PostDisplayColor (WS_COLOR_BADGE);
  } else {
    PostDisplayColor (WS_COLOR_DIM);
  }
  Print (L"  0x%02X  ", PostCode);

  PostDisplaySetCursor (37, Row);
  if (DurationUs > 0) {
    PostDisplayFormatDuration (DurationUs, DurationStr, sizeof (DurationStr));
    if (IsRunning) {
      PostDisplayColor (WS_COLOR_BADGE);
    } else {
      PostDisplayColor (WS_COLOR_DIM);
    }
    Print (L"%-10s", DurationStr);
  } else {
    PostDisplayColor (WS_COLOR_DIM);
    Print (L"  --:--   ");
  }

  PostDisplaySetCursor (48, Row);
  if (IsRunning) {
    PostDisplayColor (WS_COLOR_BADGE);
    Print (L"[ RUNNING ]");
  } else {
    PostDisplayColor (PostDisplayResultColor (Result));
    Print (L"%s", PostDisplayResultBracket (Result));
  }

  PostDisplayResetColor ();
}

STATIC
VOID
PostDisplayDrawCurrentOpFrame (
  VOID
  )
{
  PostDisplayDrawBoxTitle (mCurrentOpTitleRow, 0, mLeftColEnd, L"CURRENT OPERATION");

  PostDisplaySetCursor (mLeftColEnd - 14, mCurrentOpTitleRow);
  PostDisplayColor (WS_COLOR_BADGE);
  Print (L" RUNNING ");
  PostDisplayResetColor ();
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
  PostDisplayClearRowRegion (Row, 1, mLeftColEnd);
  PostDisplaySetCursor (1, Row);
  PostDisplayColor (WS_COLOR_BRIGHT);
  Print (L"%s", Name != NULL ? Name : L"Unknown");
  PostDisplayResetColor ();

  PostDisplaySetCursor (RightBadgeCol, Row);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"+----------+");
  PostDisplaySetCursor (RightBadgeCol, Row + 1);
  Print (L"| POST CODE|");
  PostDisplaySetCursor (RightBadgeCol, Row + 2);
  PostDisplayColor (WS_COLOR_CYAN);
  Print (L"|  0x%02X    |", PostCode);
  PostDisplayResetColor ();
  PostDisplaySetCursor (RightBadgeCol, Row + 3);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"+----------+");

  {
    INT32 PRow;
    PRow = mCurrentOpEndRow;
    if (PRow < mTraceTitleRow - 1) {
      PostDisplayClearRowRegion (PRow, 1, mLeftColEnd);
      {
        UINT8 Percent;
        Percent = (StageNum * 100) / mTotalStages;
        PostDisplayDrawProgressBar (PRow, 2, RightBadgeCol - 3, Percent);
      }
    }
  }

  PostDisplayResetColor ();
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

  PostDisplayClearRowRegion (mDetailWriteRow, 1, RightBadgeCol - 1);
  PostDisplaySetCursor (1, mDetailWriteRow);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"%s: ", Label);
  PostDisplayResetColor ();
  Print (L"%s", Value != NULL ? Value : L"-");
  PostDisplayResetColor ();

  mDetailWriteRow++;
}

STATIC
VOID
PostDisplayDrawTraceFrame (
  VOID
  )
{
  PostDisplayDrawBoxTitle (mTraceTitleRow, 0, mLeftColEnd, L"SYSTEM TRACE");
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
    PostDisplayClearRowRegion (Row, 1, mLeftColEnd);
    PostDisplaySetCursor (1, Row);
    PostDisplayFormatElapsed (mNoiseBuffer.Timestamps[BufIdx], TimeStr, sizeof (TimeStr));
    PostDisplayColor (WS_COLOR_DIM);
    Print (L"[%s]  ", TimeStr);
    PostDisplayResetColor ();
    Print (L"%s", mNoiseBuffer.Lines[BufIdx]);
    Row++;
    BufIdx++;
  }

  PostDisplayResetColor ();
}

/* Right column panel renderers */

STATIC
VOID
PostDisplayDrawHwStatusFrame (
  VOID
  )
{
  PostDisplayDrawBoxTitle (mHwStatusTitleRow, mRightColStart, mScreenCols - 1, L"HARDWARE STATUS");
}

STATIC
VOID
PostDisplayDrawHwStatusDots (
  IN WS_POST_MANAGER_CONTEXT *Context
  )
{
  CONST CHAR16 *Names[] = { L"SYS", L"CPU", L"MEM", L"PCI", L"IO", L"STORAGE", L"NET" };
  INT32 I;
  INT32 Row;
  INT32 DotCol;
  UINT8 StageIndices[] = { 0, 2, 3, 5, 8, 6, 10 };

  DotCol = mRightColStart + 14;

  for (I = 0; I < 7; I++) {
    Row = mHwStatusFirstRow + I;
    if (Row >= mSysInfoFirstRow) {
      break;
    }
    PostDisplayClearRowRegion (Row, mRightColStart + 1, mScreenCols - 1);
    PostDisplaySetCursor (mRightColStart + 1, Row);
    PostDisplayColor (WS_COLOR_DIM);
    Print (L"[*] ");
    PostDisplayResetColor ();
    Print (L"%-8s", Names[I]);

    if (Context != NULL && StageIndices[I] < Context->StageCount) {
      PostDisplaySetCursor (DotCol, Row);
      switch (Context->Stages[StageIndices[I]].Result) {
        case PostResultPass:
          PostDisplayColor (WS_COLOR_PASS);
          Print (L"*");
          break;
        case PostResultWarning:
          PostDisplayColor (WS_COLOR_WARN);
          Print (L"*");
          break;
        case PostResultError:
          PostDisplayColor (WS_COLOR_ERROR);
          Print (L"*");
          break;
        default:
          if (StageIndices[I] == mCurrentStageNum && mPostDisplayLive) {
            PostDisplayColor (WS_COLOR_CYAN);
            Print (L"*");
          } else {
            PostDisplayColor (WS_COLOR_DIM);
            Print (L".");
          }
          break;
      }
    } else {
      PostDisplaySetCursor (DotCol, Row);
      PostDisplayColor (WS_COLOR_DIM);
      Print (L".");
    }
    PostDisplayResetColor ();
  }
}

STATIC
VOID
PostDisplayDrawSysInfo (
  VOID
  )
{
  INT32 Row;

  Row = mSysInfoFirstRow;
  PostDisplayClearRowRegion (Row, mRightColStart + 1, mScreenCols - 1);
  PostDisplaySetCursor (mRightColStart + 1, Row);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"CPU        ");
  PostDisplayResetColor ();
  Print (L"N/A (see CPU POST)");

  Row++;
  PostDisplayClearRowRegion (Row, mRightColStart + 1, mScreenCols - 1);
  PostDisplaySetCursor (mRightColStart + 1, Row);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"MEMORY     ");
  PostDisplayResetColor ();
  Print (L"N/A (see MEMORY POST)");

  Row++;
  PostDisplayClearRowRegion (Row, mRightColStart + 1, mScreenCols - 1);
  PostDisplaySetCursor (mRightColStart + 1, Row);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"STORAGE    ");
  PostDisplayResetColor ();
  Print (L"N/A (see STORAGE POST)");

  Row++;
  PostDisplayClearRowRegion (Row, mRightColStart + 1, mScreenCols - 1);
  PostDisplaySetCursor (mRightColStart + 1, Row);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"DISPLAY    ");
  PostDisplayResetColor ();
  Print (L"N/A (see DISPLAY POST)");

  Row++;
  PostDisplayClearRowRegion (Row, mRightColStart + 1, mScreenCols - 1);
  PostDisplaySetCursor (mRightColStart + 1, Row);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"NETWORK    ");
  PostDisplayResetColor ();
  Print (L"N/A (see NETWORK POST)");

  Row++;
  PostDisplayClearRowRegion (Row, mRightColStart + 1, mScreenCols - 1);
  PostDisplaySetCursor (mRightColStart + 1, Row);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"POST API   ");
  PostDisplayResetColor ();
  Print (L"%d.%d.%d",
    WS_POST_MANAGER_VERSION_MAJOR,
    WS_POST_MANAGER_VERSION_MINOR,
    0);

  Row++;
  PostDisplayClearRowRegion (Row, mRightColStart + 1, mScreenCols - 1);
  PostDisplaySetCursor (mRightColStart + 1, Row);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"BUILD      ");
  PostDisplayResetColor ();
  Print (L"N/A");
}

STATIC
VOID
PostDisplayDrawMetricsFrame (
  VOID
  )
{
  PostDisplayDrawBoxTitle (mMetricsTitleRow, mRightColStart, mScreenCols - 1, L"SYSTEM TELEMETRY");

  PostDisplayClearRowRegion (mMetricsFirstRow, mRightColStart + 1, mScreenCols - 1);
  PostDisplaySetCursor (mRightColStart + 1, mMetricsFirstRow);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"TEMP    ");
  PostDisplayResetColor ();
  Print (L" N/A   ");

  PostDisplayClearRowRegion (mMetricsFirstRow + 1, mRightColStart + 1, mScreenCols - 1);
  PostDisplaySetCursor (mRightColStart + 1, mMetricsFirstRow + 1);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"VOLTAGE ");
  PostDisplayResetColor ();
  Print (L"N/A   ");

  PostDisplayClearRowRegion (mMetricsFirstRow + 2, mRightColStart + 1, mScreenCols - 1);
  PostDisplaySetCursor (mRightColStart + 1, mMetricsFirstRow + 2);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"FAN     ");
  PostDisplayResetColor ();
  Print (L"N/A   ");
}

STATIC
VOID
PostDisplayDrawModeFrame (
  VOID
  )
{
  INT32 I;
  CONST CHAR16 *Modes[] = { L"NORMAL", L"DIAGNOSTIC", L"BURN-IN", L"RECOVERY" };
  WS_POST_MODE ModeIds[] = { PostModeNormal, PostModeDiagnostic, PostModeQuick, PostModeExtended };
  INT32 Row;

  PostDisplayDrawBoxTitle (mModeTitleRow, mRightColStart, mScreenCols - 1, L"MODE");

  for (I = 0; I < 4; I++) {
    Row = mModeFirstRow + I;
    if (Row >= mQuickInfoTitleRow) {
      break;
    }
    PostDisplayClearRowRegion (Row, mRightColStart + 1, mScreenCols - 1);
    PostDisplaySetCursor (mRightColStart + 1, Row);

    if (ModeIds[I] == mPostDisplayMode) {
      PostDisplayColor (WS_COLOR_BADGE);
      {
        INT32 C;
        for (C = 0; C < mScreenCols - mRightColStart - 3; C++) {
          Print (L" ");
        }
      }
      PostDisplaySetCursor (mRightColStart + 1, Row);
      PostDisplayColor (WS_COLOR_BADGE);
      Print (L" %s ", Modes[I]);
    } else {
      PostDisplayColor (WS_COLOR_DIM);
      Print (L"  %s", Modes[I]);
    }
    PostDisplayResetColor ();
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

  PostDisplayDrawBoxTitle (mQuickInfoTitleRow, mRightColStart, mScreenCols - 1, L"QUICK INFO");

  Col = mRightColStart + 1;

  Row = mQuickInfoFirstRow;
  PostDisplayClearRowRegion (Row, Col, mScreenCols - 1);
  PostDisplaySetCursor (Col, Row);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"BOOT DEV    ");
  PostDisplayResetColor ();
  Print (L"--");

  Row++;
  PostDisplayClearRowRegion (Row, Col, mScreenCols - 1);
  PostDisplaySetCursor (Col, Row);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"BOOT ORDER  ");
  PostDisplayResetColor ();
  Print (L"0000");

  Row++;
  PostDisplayClearRowRegion (Row, Col, mScreenCols - 1);
  PostDisplaySetCursor (Col, Row);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"SPEED       ");
  PostDisplayResetColor ();
  Print (L"100 MHz");

  Row++;
  if (Row < mContentEndRow) {
    PostDisplayClearRowRegion (Row, Col, mScreenCols - 1);
    PostDisplaySetCursor (Col, Row);
    PostDisplayColor (WS_COLOR_DIM);
    Print (L"REVISION    ");
    PostDisplayResetColor ();
    Print (L"03");
  }

  Row++;
  if (Row < mContentEndRow) {
    PostDisplayClearRowRegion (Row, Col, mScreenCols - 1);
    PostDisplaySetCursor (Col, Row);
    PostDisplayColor (WS_COLOR_DIM);
    Print (L"UEFI        ");
    PostDisplayResetColor ();
    Print (L"2.10");
  }

  Row++;
  if (Row < mContentEndRow) {
    PostDisplayClearRowRegion (Row, Col, mScreenCols - 1);
    PostDisplaySetCursor (Col, Row);
    PostDisplayColor (WS_COLOR_DIM);
    Print (L"CONSOLE     ");
    PostDisplayResetColor ();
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

  PostDisplayClearRow (mStatusRow);
  PostDisplaySetCursor (0, mStatusRow);
  PostDisplayColor (WS_COLOR_DIM);
  PostDisplayRepeatChar (L'=', mScreenCols);
  PostDisplayResetColor ();

  PostDisplaySetCursor (0, mStatusRow);
  PostDisplayColor (WS_COLOR_CYAN);
  Print (L" POST: 0x%02X  |  STAGE: %02u/%u  |  STATUS: ", PostCode, StageNum, mTotalStages);
  PostDisplayResetColor ();

  PostDisplayColor (PostDisplayResultColor (Result));
  Print (L"%-8s", PostDisplayResultLabel (Result));
  PostDisplayResetColor ();

  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  |  MODE: ");
  PostDisplayResetColor ();
  {
    CHAR16 ModeStr[16];
    PostDisplayModeString (mPostDisplayMode, ModeStr, sizeof (ModeStr));
    PostDisplayColor (WS_COLOR_CYAN);
    Print (L"%s", ModeStr);
    PostDisplayResetColor ();
  }

  PostDisplayFormatDuration (DurationUs, DurationStr, sizeof (DurationStr));
  PostDisplaySetCursor (mScreenCols - 40, mStatusRow);
  PostDisplayColor (WS_COLOR_CYAN);
  Print (L"%-12s", DurationStr);
  PostDisplayResetColor ();

  PostDisplaySetCursor (mScreenCols - 24, mStatusRow);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"WS.FIRMWARE");
  PostDisplayResetColor ();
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

  if (gST != NULL && gST->ConOut != NULL) {
    gST->ConOut->ClearScreen (gST->ConOut);
  }

  mPostDisplayCurrentStageRow = -1;
  mPostDisplayLive = TRUE;
  mDetailWriteRow = mCurrentOpStartRow + 1;
  ZeroMem (&mNoiseBuffer, sizeof (mNoiseBuffer));

  PostDisplayDrawHeader ();
  PostDisplayDrawVerticalDividers ();

  PostDisplayDrawSequenceFrame ();
  PostDisplayDrawCurrentOpFrame ();

  {
    Row = mCurrentOpStartRow + 1;
    while (Row <= mCurrentOpEndRow) {
      PostDisplayClearRowRegion (Row, 1, mLeftColEnd);
      Row++;
    }
  }

  PostDisplayDrawTraceFrame ();
  Row = mTraceFirstRow;
  while (Row <= mTraceEndRow) {
    PostDisplayClearRowRegion (Row, 1, mLeftColEnd);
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

  if (!mPostDisplayLive) {
    PostDisplayColor (WS_COLOR_CYAN);
    Print (L"  POST %02X", PostCode);
    PostDisplayResetColor ();
    Print (L"  %-14s", Name != NULL ? Name : L"Unknown");
    PostDisplayColor (WS_COLOR_DIM);
    Print (L"  STAGE %02u  ", StageNumber);
    PostDisplayColor (WS_COLOR_CYAN);
    Print (L"[>> RUNNING]");
    PostDisplayResetColor ();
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
    if (StageNumber == (UINT8)mSeqTableRowCount + 1) {
      INT32 ClearRow;
      for (ClearRow = mSeqTableFirstRow; ClearRow < mSeqTableFirstRow + mSeqTableRowCount; ClearRow++) {
        PostDisplayClearRowRegion (ClearRow, 1, mLeftColEnd);
      }
    }
    Row = mSeqTableFirstRow + ((StageNumber - 1) % (UINT8)mSeqTableRowCount);
  } else {
    Row = mSeqTableFirstRow + ((StageNumber > 0) ? StageNumber - 1 : 0);
  }

  PostDisplayDrawSequenceRow (Row, StageNumber - 1, PostCode,
    Name != NULL ? Name : L"Unknown", 0, PostResultPass, TRUE);

  mPostDisplayCurrentStageRow = Row;

  PostDisplayDrawCurrentOpContent (PostCode, Name, StageNumber);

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

  PostDisplayColor (WS_COLOR_DIM);
  Print (L"    %-22s", Label);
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
  PostDisplayColor (PostDisplayResultColor (Result));
  Print (L"[%s]", PostDisplayResultLabel (Result));
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  POST 0x%02X  %-14s  %10s", PostCode,
    Name != NULL ? Name : L"Unknown", DurationStr);
  PostDisplayResetColor ();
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
  PostDisplayColor (PostDisplayResultColor (Result));
  Print (L"[%s]", PostDisplayResultLabel (Result));
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  %10s", DurationStr);
  PostDisplayResetColor ();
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

  PostDisplayDrawBoxTitle (StartRow, 1, mLeftColEnd - 1, L"RESULT");

  PostDisplayClearRowRegion (StartRow + 1, 2, mLeftColEnd - 2);
  PostDisplaySetCursor (2, StartRow + 1);
  Print (L"  %-16s", L"OVERALL");
  PostDisplayColor (PostDisplayResultColor (Context->OverallResult));
  Print (L"[%s]", PostDisplayResultLabel (Context->OverallResult));
  PostDisplayResetColor ();

  PostDisplayClearRowRegion (StartRow + 2, 2, mLeftColEnd - 2);
  PostDisplaySetCursor (2, StartRow + 2);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  %-16s", L"Elapsed");
  PostDisplayResetColor ();
  Print (L" %s", TotalStr);

  PostDisplayClearRowRegion (StartRow + 3, 2, mLeftColEnd - 2);
  PostDisplaySetCursor (2, StartRow + 3);
  PostDisplayColor (WS_COLOR_PASS);
  Print (L"PASS %u", Context->Stats.PassCount);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  ");
  PostDisplayColor (WS_COLOR_WARN);
  Print (L"WARN %u", Context->Stats.WarningCount);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  ");
  PostDisplayColor (WS_COLOR_ERROR);
  Print (L"FAIL %u", Context->Stats.ErrorCount);
  PostDisplayResetColor ();

  PostDisplayDrawBoxEnd (StartRow + 4, 1, mLeftColEnd - 1);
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

  if (mPostDisplayLive && gST != NULL && gST->ConOut != NULL) {
    gST->ConOut->ClearScreen (gST->ConOut);
    mPostDisplayLive = FALSE;
  }

  PostDisplaySetCursor (0, 0);
  PostDisplayDrawHLine (0, 0, mScreenCols, L'+', L'=', L'+');

  PostDisplaySetCursor (0, 1);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"| ");
  PostDisplayColor (WS_COLOR_CYAN);
  Print (L"WS.FIRMWARE POST | POST SEQUENCE SUMMARY");
  PostDisplayResetColor ();
  PostDisplayPadTo (mScreenCols - 2);
  PostDisplaySetCursor (mScreenCols - 2, 1);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"|");

  PostDisplayDrawHLine (2, 0, mScreenCols, L'+', L'=', L'+');

  PostDisplaySetCursor (0, 3);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L" #  STAGE           POST    TIME       STATUS");
  PostDisplayResetColor ();

  Row = 4;
  for (Index = 0; Index < Context->StageCount; Index++) {
    if (Context->Stages[Index].Stage == PostStageEntry ||
        Context->Stages[Index].Stage == PostStageComplete) {
      continue;
    }

    PostDisplayDrawSequenceRow (Row, (UINT8)Index,
      Context->Stages[Index].PostCode,
      PostGetStageName (Context->Stages[Index].Stage),
      Context->Stages[Index].DurationUs,
      Context->Stages[Index].Result,
      FALSE);
    Row++;
  }

  PostDisplaySummaryStats (Context, Row + 1);

  if (Context->Stats.SlowestStageUs > 0) {
    PostDisplayFormatDuration (Context->Stats.SlowestStageUs, SlowestStr, sizeof (SlowestStr));
    PostDisplaySetCursor (2, Row + 7);
    PostDisplayColor (WS_COLOR_DIM);
    Print (L"Slowest: %s", SlowestStr);
    PostDisplayResetColor ();
  }

  if (Context->Stats.FastestStageUs > 0) {
    PostDisplayFormatDuration (Context->Stats.FastestStageUs, FastestStr, sizeof (FastestStr));
    PostDisplaySetCursor (2, Row + 8);
    PostDisplayColor (WS_COLOR_DIM);
    Print (L"Fastest: %s", FastestStr);
    PostDisplayResetColor ();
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

  mPostDisplayLive = FALSE;
  PostDisplayResetColor ();
  Print (L"\n");
  PostDisplayDrawHLine (0, 0, mScreenCols, L'+', L'=', L'+');

  PostDisplaySetCursor (0, 1);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"| ");
  PostDisplayColor (WS_COLOR_CYAN);
  Print (L"WS.FIRMWARE POST | COMPACT DIAGNOSTICS");
  PostDisplayResetColor ();
  PostDisplayPadTo (mScreenCols - 2);
  PostDisplaySetCursor (mScreenCols - 2, 1);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"|");

  PostDisplayDrawHLine (2, 0, mScreenCols, L'+', L'=', L'+');

  for (Index = 0; Index < Context->StageCount; Index++) {
    if (Context->Stages[Index].Stage == PostStageEntry ||
        Context->Stages[Index].Stage == PostStageComplete) {
      continue;
    }

    PostDisplayFormatDuration (Context->Stages[Index].DurationUs, DurationStr, sizeof (DurationStr));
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

/* ===========================================================================
 *  PUBLIC API - MODE SELECTION
 * =========================================================================== */

VOID
PostDisplayModeSelection (
  IN WS_POST_MODE CurrentMode
  )
{
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"\n  POST mode: ");
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_CYAN);
  Print (L"[D]iagnostic");
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  ");
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_INFO);
  Print (L"[N]ormal");
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  ");
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_INFO);
  Print (L"[E]xtended");
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  ");
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_INFO);
  Print (L"[Q]uick");
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  (default in 1.5s) ");
  PostDisplayResetColor ();
}

/* ===========================================================================
 *  PUBLIC API - DIAGNOSTIC CONSOLE HEADER
 * =========================================================================== */

VOID
PostDisplayDiagnosticHeader (
  IN CONST WS_POST_MANAGER_CONTEXT *Context
  )
{
  PostDisplayDrawHLine (0, 0, mScreenCols, L'+', L'=', L'+');
  PostDisplaySetCursor (0, 1);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"| ");
  PostDisplayColor (WS_COLOR_CYAN);
  Print (L"WS.FIRMWARE POST | DIAGNOSTIC CONSOLE");
  PostDisplayResetColor ();
  PostDisplayPadTo (mScreenCols - 2);
  PostDisplaySetCursor (mScreenCols - 2, 1);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"|");
  PostDisplayDrawHLine (2, 0, mScreenCols, L'+', L'=', L'+');

  if (Context != NULL) {
    Print (L"\n  %-16s", L"Result");
    PostDisplayColor (PostDisplayResultColor (Context->OverallResult));
    Print (L"[%s]", PostDisplayResultLabel (Context->OverallResult));
    PostDisplayResetColor ();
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
  PostDisplayDrawHLine (0, 0, mScreenCols, L'+', L'=', L'+');
  PostDisplaySetCursor (0, 1);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"| ");
  PostDisplayColor (WS_COLOR_ERROR);
  Print (L"WS.FIRMWARE POST | BURN-IN ENGINE");
  PostDisplayResetColor ();
  PostDisplayPadTo (mScreenCols - 2);
  PostDisplaySetCursor (mScreenCols - 2, 1);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"|");
  PostDisplayDrawHLine (2, 0, mScreenCols, L'+', L'=', L'+');

  PostDisplayColor (WS_COLOR_BRIGHT);
  Print (L"\n  RUN       %02u / %02u\n", CurrentRun, TotalRuns);
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  STAGE     %s\n", StageName != NULL ? StageName : L"-");
  Print (L"  CYCLE     ");
  PostDisplayColor (WS_COLOR_CYAN);
  Print (L"...");
  PostDisplayResetColor ();
  Print (L"\n  ERRORS    ");
  PostDisplayResetColor ();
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

  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  PASS %02u/%02u  ", Run, Total);
  PostDisplayResetColor ();
  PostDisplayColor (PostDisplayResultColor (Result));
  Print (L"RESULT=%-4s", PostDisplayResultLabel (Result));
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  TIME=%s\n", DurationStr);
  PostDisplayResetColor ();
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

  BoxRow = 2;
  if (gST != NULL && gST->ConOut != NULL && gST->ConOut->Mode != NULL) {
    BoxRow = mScreenRows - 9;
    if (BoxRow < 2) {
      BoxRow = 2;
    }
  }

  PostDisplayDrawBoxTitle (BoxRow, 1, mScreenCols - 2, L"BURN-IN RESULT");

  PostDisplayClearRowRegion (BoxRow + 1, 2, mScreenCols - 3);
  PostDisplaySetCursor (2, BoxRow + 1);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  %-18s", L"Requested");
  PostDisplayResetColor ();
  Print (L" %u", Result->RequestedRuns);

  PostDisplayClearRowRegion (BoxRow + 2, 2, mScreenCols - 3);
  PostDisplaySetCursor (2, BoxRow + 2);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  %-18s", L"Completed");
  PostDisplayResetColor ();
  Print (L" %u", Result->CompletedRuns);

  PostDisplayClearRowRegion (BoxRow + 3, 2, mScreenCols - 3);
  PostDisplaySetCursor (2, BoxRow + 3);
  PostDisplayColor (WS_COLOR_PASS);
  Print (L"  %-18s", L"Passed");
  PostDisplayResetColor ();
  Print (L" %u", Result->PassedRuns);

  PostDisplayClearRowRegion (BoxRow + 4, 2, mScreenCols - 3);
  PostDisplaySetCursor (2, BoxRow + 4);
  PostDisplayColor (WS_COLOR_ERROR);
  Print (L"  %-18s", L"Failed");
  PostDisplayResetColor ();
  Print (L" %u", Result->FailedRuns);

  PostDisplayClearRowRegion (BoxRow + 5, 2, mScreenCols - 3);
  PostDisplaySetCursor (2, BoxRow + 5);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  %-18s", L"Aborted");
  PostDisplayResetColor ();
  Print (L" %s", Result->Aborted ? L"YES" : L"NO");

  PostDisplayClearRowRegion (BoxRow + 6, 2, mScreenCols - 3);
  PostDisplaySetCursor (2, BoxRow + 6);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  %-18s", L"Min duration");
  PostDisplayResetColor ();
  Print (L" %s", MinStr);

  PostDisplayClearRowRegion (BoxRow + 7, 2, mScreenCols - 3);
  PostDisplaySetCursor (2, BoxRow + 7);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  %-18s", L"Max duration");
  PostDisplayResetColor ();
  Print (L" %s", MaxStr);

  PostDisplayClearRowRegion (BoxRow + 8, 2, mScreenCols - 3);
  PostDisplaySetCursor (2, BoxRow + 8);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  %-18s", L"Average duration");
  PostDisplayResetColor ();
  Print (L" %s", AvgStr);

  if (Result->FirstFailureRun != 0) {
    PostDisplayClearRowRegion (BoxRow + 9, 2, mScreenCols - 3);
    PostDisplaySetCursor (2, BoxRow + 9);
    PostDisplayColor (WS_COLOR_ERROR);
    Print (L"  %-18s", L"First failure");
    PostDisplayResetColor ();
    Print (L" pass %u, stage %02X, POST %02X",
      Result->FirstFailureRun,
      Result->FirstFailureStage,
      Result->FirstFailurePostCode);
  }

  PostDisplayDrawBoxEnd (BoxRow + 10, 1, mScreenCols - 2);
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

  if (gST != NULL && gST->ConOut != NULL) {
    gST->ConOut->ClearScreen (gST->ConOut);
  }

  PostDisplaySetCursor (0, 0);
  PostDisplayColor (WS_COLOR_ERROR);
  PostDisplayRepeatChar (L'!', mScreenCols);
  PostDisplayResetColor ();

  PostDisplaySetCursor (0, 1);
  PostDisplayColor (WS_COLOR_ERROR);
  Print (L"!!");
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_BRIGHT);
  {
    INT32 Pad;
    Pad = (mScreenCols - 24) / 2;
    while (Pad > 0) {
      Print (L" ");
      Pad--;
    }
  }
  Print (L"POST FAILURE DETECTED");
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_ERROR);
  PostDisplayPadTo (mScreenCols - 2);
  PostDisplaySetCursor (mScreenCols - 2, 1);
  Print (L"!!");
  PostDisplayResetColor ();

  PostDisplaySetCursor (0, 2);
  PostDisplayColor (WS_COLOR_ERROR);
  PostDisplayRepeatChar (L'!', mScreenCols);
  PostDisplayResetColor ();

  Row = 4;
  PostDisplayDrawBoxTitle (Row, 1, mScreenCols - 2, L"FAILURE DETAILS");
  Row++;

  PostDisplayClearRowRegion (Row, 2, mScreenCols - 3);
  PostDisplaySetCursor (2, Row);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  %-16s", L"DEVICE");
  PostDisplayResetColor ();
  Print (L" %s", DeviceName != NULL ? DeviceName : L"UNKNOWN");
  Row++;

  PostDisplayClearRowRegion (Row, 2, mScreenCols - 3);
  PostDisplaySetCursor (2, Row);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  %-16s", L"POST CODE");
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_ERROR);
  Print (L" 0x%02X", PostCode);
  PostDisplayResetColor ();
  Row++;

  PostDisplayClearRowRegion (Row, 2, mScreenCols - 3);
  PostDisplaySetCursor (2, Row);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  %-16s", L"RESULT");
  PostDisplayResetColor ();
  PostDisplayColor (PostDisplayResultColor (Result));
  Print (L" [%s]", PostDisplayResultLabel (Result));
  PostDisplayResetColor ();
  Row++;

  if (Message != NULL) {
    PostDisplayClearRowRegion (Row, 2, mScreenCols - 3);
    PostDisplaySetCursor (2, Row);
    PostDisplayColor (WS_COLOR_DIM);
    Print (L"  %-16s", L"MESSAGE");
    PostDisplayResetColor ();
    Print (L" %s", Message);
    Row++;
  }

  PostDisplayDrawBoxEnd (Row, 1, mScreenCols - 2);
  Row += 2;

  PostDisplayDrawBoxTitle (Row, 1, mScreenCols - 2, L"SYSTEM STATUS");
  Row++;

  PostDisplayClearRowRegion (Row, 2, mScreenCols - 3);
  PostDisplaySetCursor (2, Row);
  PostDisplayColor (WS_COLOR_ERROR);
  Print (L"  HALT -- Critical POST error.");
  PostDisplayResetColor ();
  Row++;

  PostDisplayClearRowRegion (Row, 2, mScreenCols - 3);
  PostDisplaySetCursor (2, Row);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  Check device connections and firmware configuration.");
  PostDisplayResetColor ();
  Row++;

  PostDisplayDrawBoxEnd (Row, 1, mScreenCols - 2);

  PostDisplaySetCursor (0, mScreenRows - 1);
  PostDisplayColor (WS_COLOR_ERROR);
  PostDisplayRepeatChar (L'!', mScreenCols);
  PostDisplayResetColor ();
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
