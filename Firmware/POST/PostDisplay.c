/** @file
 *  POST Display Implementation — WS.firmware Industrial Visual System
 *
 *  Complete visual redesign providing a professional, industrial firmware
 *  aesthetic with adaptive layout, watermark system, HUD borders, timeline,
 *  technical noise area, and mode-specific presentations.
 *
 *  Architecture:
 *    - Adaptive layout detects console dimensions via ConOut->QueryMode
 *    - All screen writes are bounds-checked against actual console size
 *    - Public API signatures preserved for backward compatibility
 *    - Static helpers handle individual visual components
 *    - Color palette communicates system state consistently
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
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

/* ===========================================================================
 *  ADAPTIVE LAYOUT
 *
 *  Row layout (for 25+ row consoles):
 *    Row  0-3  : Header frame
 *    Row  4    : HUD left | mode/status | HUD right
 *    Row  5    : Blank
 *    Row  6    : Column labels
 *    Row  7-18 : Stage rows (up to 12 stages)
 *    Row 19    : Separator
 *    Row 20-23 : Detail area
 *    Row 24    : Status bar
 * =========================================================================== */

#define WS_MIN_COLUMNS      60
#define WS_MIN_ROWS         20
#define WS_MAX_STAGES       12
#define WS_DETAIL_ROWS      4
#define WS_HEADER_ROWS      4
#define WS_FRAME_TOP        0

STATIC INT32  mScreenCols   = 80;
STATIC INT32  mScreenRows   = 25;
STATIC INT32  mStageFirstRow;
STATIC INT32  mDetailFirstRow;
STATIC INT32  mStatusRow;
STATIC INT32  mStageCount   = WS_MAX_STAGES;

STATIC INT32  mPostDisplayCurrentStageRow = -1;
STATIC INT32  mPostDisplayCurrentDetailRow;
STATIC BOOLEAN mPostDisplayLive = FALSE;
STATIC WS_POST_MODE mPostDisplayMode = PostModeNormal;

/* ===========================================================================
 *  TECHNICAL NOISE SYSTEM
 *
 *  Circular buffer of hardware telemetry lines displayed on row 5.
 *  Each stage pushes raw hex/addr data; the renderer rotates through them.
 * =========================================================================== */

#define WS_NOISE_MAX_LINES  8
#define WS_NOISE_ROW        5
#define WS_NOISE_LABEL      L"\x25B6 "
#define WS_NOISE_LABEL_LEN  1

typedef struct {
  CHAR16  Lines[WS_NOISE_MAX_LINES][80];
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
PostDisplayPadLine (
  IN INT32 StartCol,
  IN INT32 TotalWidth
  )
{
  INT32 Pad;
  INT32 Used;

  Used = StartCol;
  Pad = TotalWidth - StartCol;
  while (Pad > 0 && Used < mScreenCols) {
    Print (L" ");
    Used++;
    Pad--;
  }
}

VOID
PostDisplayNoiseUpdate (
  IN CONST CHAR16 *Line
  )
{
  UINTN Len;
  UINTN Src;

  if (Line == NULL) {
    return;
  }

  Len = 0;
  while (Line[Len] != L'\0' && Len < 77) {
    Len++;
  }

  for (Src = 0; Src < Len; Src++) {
    mNoiseBuffer.Lines[mNoiseBuffer.Index][Src] = Line[Src];
  }
  mNoiseBuffer.Lines[mNoiseBuffer.Index][Len] = L'\0';

  mNoiseBuffer.Index = (mNoiseBuffer.Index + 1) % WS_NOISE_MAX_LINES;
  if (mNoiseBuffer.Count < WS_NOISE_MAX_LINES) {
    mNoiseBuffer.Count++;
  }
}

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

  mStageFirstRow  = WS_HEADER_ROWS + 3;
  mStageCount     = mScreenRows - WS_HEADER_ROWS - WS_DETAIL_ROWS - 5;
  if (mStageCount > WS_MAX_STAGES) {
    mStageCount = WS_MAX_STAGES;
  }
  if (mStageCount < 4) {
    mStageCount = 4;
  }
  mDetailFirstRow = mStageFirstRow + mStageCount + 1;
  mStatusRow      = mScreenRows - 1;
}

/* ===========================================================================
 *  FRAME ELEMENTS
 * =========================================================================== */

STATIC
VOID
PostDisplayDrawSeparator (
  IN INT32 Row
  )
{
  if (!PostDisplaySetCursor (0, Row)) {
    return;
  }
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  ");
  PostDisplayRepeatChar (L'\x2500', mScreenCols - 4);
  Print (L"  ");
  PostDisplayResetColor ();
}

STATIC
VOID
PostDisplayDrawDoubleSeparator (
  IN INT32 Row
  )
{
  if (!PostDisplaySetCursor (0, Row)) {
    return;
  }
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  ");
  PostDisplayRepeatChar (L'\x2550', mScreenCols - 4);
  Print (L"  ");
  PostDisplayResetColor ();
}

STATIC
VOID
PostDisplayDrawBoxTop (
  IN INT32 Row,
  IN CONST CHAR16 *Title
  )
{
  INT32 TitleLen;
  INT32 Pad;

  if (!PostDisplaySetCursor (0, Row)) {
    return;
  }

  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  \x250C");
  TitleLen = 0;
  if (Title != NULL) {
    while (Title[TitleLen] != L'\0') {
      TitleLen++;
    }
  }

  if (TitleLen > 0) {
    Print (L"\x2500\x2500 ");
    PostDisplayColor (WS_COLOR_ACCENT);
    Print (L"%s", Title);
    PostDisplayColor (WS_COLOR_DIM);
    TitleLen += 4;
    Pad = mScreenCols - 4 - TitleLen - 1;
    if (Pad > 0) {
      PostDisplayRepeatChar (L'\x2500', Pad);
    }
  } else {
    Pad = mScreenCols - 4 - 1;
    if (Pad > 0) {
      PostDisplayRepeatChar (L'\x2500', Pad);
    }
  }
  Print (L"\x2510");
  PostDisplayResetColor ();
}

STATIC
VOID
PostDisplayDrawBoxBottom (
  IN INT32 Row
  )
{
  if (!PostDisplaySetCursor (0, Row)) {
    return;
  }
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  \x2514");
  PostDisplayRepeatChar (L'\x2500', mScreenCols - 4 - 1);
  Print (L"\x2518");
  PostDisplayResetColor ();
}

STATIC
VOID
PostDisplayWatermark (
  IN WS_POST_MODE Mode
  )
{
  INT32 Row;
  INT32 Col;
  INT32 Width;
  CONST CHAR16 *Text;

  switch (Mode) {
    case PostModeDiagnostic:
      Text = L"WS.FW // DIAGNOSTIC";
      break;
    case PostModeExtended:
      Text = L"WS.FW // EXTENDED";
      break;
    case PostModeQuick:
      Text = L"WS.FW // QUICK";
      break;
    case PostModeNormal:
    default:
      Text = L"WS.FIRMWARE";
      break;
  }

  Width = 0;
  while (Text[Width] != L'\0') {
    Width++;
  }

  PostDisplayColor (WS_COLOR_DIM);
  for (Row = WS_HEADER_ROWS + 1; Row < mStageFirstRow - 1; Row++) {
    if (Row % 3 == 0) {
      Col = (mScreenCols - Width) / 2;
      if (Col >= 0 && Row >= 0 && Row < mScreenRows) {
        PostDisplaySetCursor (Col, Row);
        Print (L"%s", Text);
      }
    }
  }
  PostDisplayResetColor ();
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
  INT32 Col;
  INT32 Width;
  INT32 LabelWidth;

  if (mNoiseBuffer.Count == 0) {
    return;
  }

  switch (mPostDisplayMode) {
    case PostModeQuick:      return;
    case PostModeNormal:     LinesToShow = 1; break;
    case PostModeExtended:   LinesToShow = 2; break;
    case PostModeDiagnostic: LinesToShow = 3; break;
    default:                 LinesToShow = 1; break;
  }

  if (LinesToShow > mNoiseBuffer.Count) {
    LinesToShow = mNoiseBuffer.Count;
  }

  LabelWidth = 2;
  BufIdx = (mNoiseBuffer.Index + WS_NOISE_MAX_LINES - LinesToShow) %
           WS_NOISE_MAX_LINES;

  for (I = 0; I < LinesToShow; I++) {
    if (BufIdx >= WS_NOISE_MAX_LINES) {
      BufIdx = 0;
    }
    Width = 0;
    while (mNoiseBuffer.Lines[BufIdx][Width] != L'\0' && Width < 77) {
      Width++;
    }

    Col = 2;
    if (Col + LabelWidth + Width > mScreenCols - 2) {
      Width = mScreenCols - 2 - Col - LabelWidth;
    }

    if (Col >= 0 && WS_NOISE_ROW >= 0 && WS_NOISE_ROW < mScreenRows) {
      PostDisplaySetCursor (Col, WS_NOISE_ROW);
      PostDisplayColor (WS_COLOR_ACCENT);
      Print (L"%s", WS_NOISE_LABEL);
      PostDisplayColor (WS_COLOR_DIM);
      Print (L"%s", mNoiseBuffer.Lines[BufIdx]);
    }

    BufIdx++;
  }

  PostDisplayResetColor ();
}

STATIC
VOID
PostDisplayHudLeft (
  IN UINT8  PostCode
  )
{
  if (!PostDisplaySetCursor (0, WS_HEADER_ROWS)) {
    return;
  }
  PostDisplayColor (WS_COLOR_DIM);
  Print (L" \x2502 ");
  PostDisplayColor (WS_COLOR_ACCENT);
  Print (L"WS.FW");
  PostDisplayColor (WS_COLOR_DIM);
  Print (L" \x2502 ");
  PostDisplayResetColor ();
}

STATIC
VOID
PostDisplayHudRight (
  IN UINT8  PostCode
  )
{
  INT32 Pos;

  Pos = mScreenCols - 16;
  if (Pos < 0) {
    return;
  }
  if (!PostDisplaySetCursor (Pos, WS_HEADER_ROWS)) {
    return;
  }
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"\x2502 ");
  PostDisplayColor (WS_COLOR_BRIGHT);
  Print (L"POST %02X", PostCode);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L" \x2502");
  PostDisplayResetColor ();
}

STATIC
VOID
PostDisplaySystemIndicator (
  IN INT32   Col,
  IN INT32   Row,
  IN CONST CHAR16 *Label,
  IN UINTN   State
  )
{
  if (!PostDisplaySetCursor (Col, Row)) {
    return;
  }
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"%s ", Label);
  switch (State) {
    case 0:
      PostDisplayColor (WS_COLOR_DIM);
      Print (L"\x25CF");
      break;
    case 1:
      PostDisplayColor (WS_COLOR_PASS);
      Print (L"\x25CF");
      break;
    case 2:
      PostDisplayColor (WS_COLOR_WARN);
      Print (L"\x25CB");
      break;
    case 3:
      PostDisplayColor (WS_COLOR_ERROR);
      Print (L"\x25CB");
      break;
    default:
      PostDisplayColor (WS_COLOR_DIM);
      Print (L"\x25CB");
      break;
  }
  PostDisplayResetColor ();
}

STATIC
VOID
PostDisplayProgressTimeline (
  IN INT32 Row
  )
{
  INT32 Index;
  INT32 Width;
  INT32 SlotWidth;
  INT32 Col;
  CONST CHAR16 *Names[] = {
    L"FW", L"CPU", L"MEM", L"PLT", L"PCI",
    L"STO", L"DSP", L"INP", L"USB", L"NET", L"BOOT"
  };
  INT32 NameCount;

  NameCount = 11;
  Width = mScreenCols - 4;
  SlotWidth = Width / NameCount;
  if (SlotWidth < 4) {
    SlotWidth = 4;
  }

  if (!PostDisplaySetCursor (2, Row)) {
    return;
  }

  PostDisplayColor (WS_COLOR_DIM);
  for (Index = 0; Index < NameCount && Index < mStageCount; Index++) {
    Col = 2 + Index * SlotWidth;
    if (Col + 4 > mScreenCols) {
      break;
    }
    PostDisplaySetCursor (Col, Row);
    PostDisplayColor (WS_COLOR_DIM);
    Print (L"%s", Names[Index]);
    if (Index < NameCount - 1 && Index < mStageCount - 1) {
      Col += 3;
      if (Col < mScreenCols) {
        PostDisplaySetCursor (Col, Row);
        Print (L"\x2500\x2500");
      }
    }
  }
  PostDisplayResetColor ();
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
    case PostResultPass:        return L"\x221A";
    case PostResultWarning:     return L"!";
    case PostResultError:       return L"\x2717";
    case PostResultSkipped:     return L"\x2500";
    case PostResultUnavailable: return L"\x25CB";
    case PostResultNotPerformed: return L"\x2500";
    default:                    return L"?";
  }
}

STATIC
CONST CHAR16 *
PostDisplayResultLabel (
  IN WS_POST_RESULT Result
  )
{
  switch (Result) {
    case PostResultPass:         return L"PASS";
    case PostResultWarning:      return L"WARN";
    case PostResultError:        return L"FAIL";
    case PostResultSkipped:      return L"SKIP";
    case PostResultUnavailable:  return L"N/A";
    case PostResultNotPerformed: return L"----";
    default:                     return L"????";
  }
}

STATIC
CONST CHAR16 *
PostDisplayModeTag (
  IN WS_POST_MODE Mode
  )
{
  switch (Mode) {
    case PostModeQuick:      return L"Q";
    case PostModeNormal:     return L"N";
    case PostModeExtended:   return L"E";
    case PostModeDiagnostic: return L"D";
    default:                 return L"?";
  }
}

/* ===========================================================================
 *  POST CODE DISPLAY
 * =========================================================================== */

STATIC
VOID
PostDisplayPostCode (
  IN INT32   Col,
  IN INT32   Row,
  IN UINT8   PostCode
  )
{
  if (!PostDisplaySetCursor (Col, Row)) {
    return;
  }
  PostDisplayColor (WS_COLOR_BRIGHT);
  Print (L" %02X ", PostCode);
  PostDisplayResetColor ();
}

/* ===========================================================================
 *  FRAME RENDERING
 * =========================================================================== */

STATIC
VOID
PostDisplayLiveFrame (
  VOID
  )
{
  INT32 Row;
  CHAR16 ModeStr[16];

  PostDisplayInitLayout ();

  if (gST != NULL && gST->ConOut != NULL) {
    gST->ConOut->ClearScreen (gST->ConOut);
  }

  mPostDisplayCurrentStageRow = -1;
  mPostDisplayCurrentDetailRow = mDetailFirstRow;
  mPostDisplayLive = TRUE;
  ZeroMem (&mNoiseBuffer, sizeof (mNoiseBuffer));

  /* --- Row 0: Top border --- */
  PostDisplaySetCursor (0, 0);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  \x2554");
  PostDisplayRepeatChar (L'\x2550', mScreenCols - 4);
  Print (L"\x2557");
  PostDisplayResetColor ();

  /* --- Row 1: Title --- */
  PostDisplaySetCursor (0, 1);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  \x2502");
  PostDisplayColor (WS_COLOR_HEADER);
  Print (L" WS.FIRMWARE \x2502 ");
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_HEADER);
  Print (L"POST DIAGNOSTIC ENVIRONMENT");
  PostDisplayResetColor ();
  PostDisplayModeString (mPostDisplayMode, ModeStr, sizeof (ModeStr));
  PostDisplayColor (WS_COLOR_DIM);
  {
    INT32 Pad;
    Pad = mScreenCols - 4 - 30 - 3 - 6 - 1;
    if (Pad > 0) {
      PostDisplayRepeatChar (L'\x2500', Pad);
    }
  }
  Print (L"\x2502");
  PostDisplayResetColor ();

  /* --- Row 2: Firmware version and platform --- */
  PostDisplaySetCursor (0, 2);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  \x2502  v%d.%d.%d \x2502 %a \x2502 ",
    WS_POST_MANAGER_VERSION_MAJOR,
    WS_POST_MANAGER_VERSION_MINOR,
    0,
    WS_FIRMWARE_PLATFORM);
  PostDisplayResetColor ();
  {
    INT32 Pad;
    Pad = mScreenCols - 4 - 14;
    {
      INT32 Used;
      Used = 14;
      PostDisplayColor (WS_COLOR_DIM);
      while (Used < mScreenCols - 4) {
        Print (L"\x2500");
        Used++;
      }
    }
  }
  Print (L"\x2502");
  PostDisplayResetColor ();

  /* --- Row 3: Bottom border of header --- */
  PostDisplaySetCursor (0, 3);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  \x255A");
  PostDisplayRepeatChar (L'\x2550', mScreenCols - 4);
  Print (L"\x255D");
  PostDisplayResetColor ();

  /* --- Row 4: System indicators (compact) --- */
  {
    INT32 IndCol;
    IndCol = 2;
    PostDisplaySystemIndicator (IndCol, WS_HEADER_ROWS, L"SYS", 1);
    PostDisplaySystemIndicator (IndCol + 6, WS_HEADER_ROWS, L"CPU", 0);
    PostDisplaySystemIndicator (IndCol + 12, WS_HEADER_ROWS, L"MEM", 0);
    PostDisplaySystemIndicator (IndCol + 18, WS_HEADER_ROWS, L"PCI", 0);
    PostDisplaySystemIndicator (IndCol + 24, WS_HEADER_ROWS, L"I/O", 0);
  }

  /* --- Row 5: Technical noise --- */
  PostDisplayClearRow (WS_NOISE_ROW);
  PostDisplayNoiseRender ();

  /* --- Row 6: Mode + Progress timeline --- */
  PostDisplaySetCursor (0, 6);
  PostDisplayColor (WS_COLOR_ACCENT);
  Print (L"  MODE: %-12s", ModeStr);
  PostDisplayResetColor ();

  PostDisplayProgressTimeline (7);

  /* --- Rows 8+: Stage rows --- */
  for (Row = mStageFirstRow; Row < mStageFirstRow + mStageCount; Row++) {
    PostDisplayClearRow (Row);
  }

  /* --- Separator before details --- */
  PostDisplayDrawSeparator (mStageFirstRow + mStageCount);

  /* --- Detail rows --- */
  for (Row = 0; Row < WS_DETAIL_ROWS; Row++) {
    PostDisplayClearRow (mDetailFirstRow + Row);
  }

  /* --- Status bar --- */
  PostDisplayClearRow (mStatusRow);
  PostDisplaySetCursor (0, mStatusRow);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  \x2500\x2500\x2500 ");
  PostDisplayColor (WS_COLOR_MUTED);
  Print (L"INITIALIZING");
  PostDisplayResetColor ();
}

/* ===========================================================================
 *  PUBLIC API — BANNER
 * =========================================================================== */

VOID
PostDisplayBanner (
  VOID
  )
{
  mPostDisplayMode = PostModeNormal;
  PostDisplayLiveFrame ();
}

/* ===========================================================================
 *  PUBLIC API — STAGE HEADER
 * =========================================================================== */

VOID
PostDisplayStageHeader (
  IN UINT8        StageNumber,
  IN CONST CHAR16 *Name,
  IN UINT8        PostCode
  )
{
  INT32 Row;

  if (!mPostDisplayLive) {
    PostDisplayColor (WS_COLOR_ACCENT);
    Print (L"  POST %02X", PostCode);
    PostDisplayResetColor ();
    Print (L"  %-14s", Name != NULL ? Name : L"Unknown");
    PostDisplayColor (WS_COLOR_DIM);
    Print (L"  STAGE %02u  ", StageNumber);
    PostDisplayColor (WS_COLOR_ACCENT);
    Print (L"[>> RUNNING]");
    PostDisplayResetColor ();
    Print (L"\n");
    return;
  }

  Row = mStageFirstRow + ((StageNumber > 0) ? StageNumber - 1 : 0);
  if (Row >= mStageFirstRow + mStageCount) {
    return;
  }
  if (!PostDisplaySetCursor (0, Row)) {
    return;
  }

  PostDisplayClearRow (Row);
  PostDisplaySetCursor (0, Row);

  PostDisplayPostCode (2, Row, PostCode);
  if (!PostDisplaySetCursor (9, Row)) {
    return;
  }
  PostDisplayColor (WS_COLOR_BRIGHT);
  Print (L"%02u", StageNumber);
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  ");
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_INFO);
  {
    INT32 NameLen = 0;
    if (Name != NULL) {
      while (Name[NameLen] != L'\0' && NameLen < 14) {
        NameLen++;
      }
    }
    Print (L"%-14s", Name != NULL ? Name : L"Unknown");
  }
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  ");
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_ACCENT);
  Print (L"\x25B6 RUNNING");
  PostDisplayResetColor ();

  /* Update system indicators for active stage */
  {
    INT32 IndCol = 16;
    INT32 Off = (StageNumber - 1) * 7;
    if (Off >= 0 && Off < 35) {
      PostDisplaySystemIndicator (IndCol + Off, WS_HEADER_ROWS, L"", 2);
    }
  }

  mPostDisplayCurrentStageRow = Row;
  mPostDisplayCurrentDetailRow = mDetailFirstRow;

  {
    INT32 DRow;
    for (DRow = 0; DRow < WS_DETAIL_ROWS; DRow++) {
      PostDisplayClearRow (mDetailFirstRow + DRow);
    }
  }

  PostDisplaySetCursor (0, mStatusRow);
  PostDisplayClearRow (mStatusRow);
  PostDisplaySetCursor (0, mStatusRow);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  \x2500\x2500\x2500 ");
  PostDisplayColor (WS_COLOR_ACCENT);
  Print (L"POST %02X  /  STAGE %02u  /  %s", PostCode, StageNumber,
    Name != NULL ? Name : L"???");
  PostDisplayResetColor ();

  /* Update technical noise display */
  if (mPostDisplayMode != PostModeQuick) {
    PostDisplayClearRow (WS_NOISE_ROW);
    PostDisplayNoiseRender ();
  }
}

/* ===========================================================================
 *  PUBLIC API — DETAIL DISPLAY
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
    if (mPostDisplayCurrentDetailRow >= mDetailFirstRow + WS_DETAIL_ROWS) {
      mPostDisplayCurrentDetailRow = mDetailFirstRow;
    }

    PostDisplayClearRow (mPostDisplayCurrentDetailRow);
    PostDisplaySetCursor (2, mPostDisplayCurrentDetailRow);
    PostDisplayColor (WS_COLOR_DIM);
    Print (L"%-22s", Label);
    PostDisplayResetColor ();
    Print (L" %s", Value != NULL ? Value : L"-");
    mPostDisplayCurrentDetailRow++;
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
 *  PUBLIC API — STAGE RESULT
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
    PostDisplayClearRow (mPostDisplayCurrentStageRow);
    PostDisplaySetCursor (0, mPostDisplayCurrentStageRow);

    PostDisplayPostCode (2, mPostDisplayCurrentStageRow, PostCode);
    if (!PostDisplaySetCursor (9, mPostDisplayCurrentStageRow)) {
      return;
    }
    PostDisplayColor (WS_COLOR_INFO);
    Print (L"%-14s", Name != NULL ? Name : L"Unknown");
    PostDisplayResetColor ();
    PostDisplayColor (WS_COLOR_DIM);
    Print (L"  ");
    PostDisplayResetColor ();
    PostDisplayColor (PostDisplayResultColor (Result));
    Print (L"%s %-4s", PostDisplayResultSymbol (Result),
      PostDisplayResultLabel (Result));
    PostDisplayResetColor ();
    PostDisplayColor (WS_COLOR_DIM);
    Print (L"  %10s", DurationStr);
    PostDisplayResetColor ();

    PostDisplayClearRow (mStatusRow);
    PostDisplaySetCursor (0, mStatusRow);
    PostDisplayColor (PostDisplayResultColor (Result));
    Print (L"  \x2500\x2500\x2500 ");
    Print (L"POST %02X  /  %-14s  /  [%s]  %s", PostCode,
      Name != NULL ? Name : L"Unknown",
      PostDisplayResultLabel (Result), DurationStr);
    PostDisplayResetColor ();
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
 *  PUBLIC API — LEGACY RESULT (non-live mode)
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
 *  PUBLIC API — SUMMARY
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

  PostDisplayDrawBoxTop (StartRow, L"RESULT");

  PostDisplayClearRow (StartRow + 1);
  PostDisplaySetCursor (2, StartRow + 1);
  Print (L"  %-16s", L"OVERALL");
  PostDisplayColor (PostDisplayResultColor (Context->OverallResult));
  Print (L"[%s]", PostDisplayResultLabel (Context->OverallResult));
  PostDisplayResetColor ();

  PostDisplayClearRow (StartRow + 2);
  PostDisplaySetCursor (2, StartRow + 2);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  %-16s", L"Elapsed");
  PostDisplayResetColor ();
  Print (L" %s", TotalStr);

  PostDisplayClearRow (StartRow + 3);
  PostDisplaySetCursor (2, StartRow + 3);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  %-16s", L"Stages");
  PostDisplayResetColor ();
  Print (L" %u", Context->Stats.PassCount +
    Context->Stats.WarningCount + Context->Stats.ErrorCount +
    Context->Stats.UnavailableCount);

  PostDisplayClearRow (StartRow + 4);
  PostDisplaySetCursor (2, StartRow + 4);
  PostDisplayColor (WS_COLOR_PASS);
  Print (L"PASS %u", Context->Stats.PassCount);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"    ");
  PostDisplayColor (WS_COLOR_WARN);
  Print (L"WARN %u", Context->Stats.WarningCount);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"    ");
  PostDisplayColor (WS_COLOR_ERROR);
  Print (L"FAIL %u", Context->Stats.ErrorCount);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"    N/A %u", Context->Stats.UnavailableCount);
  PostDisplayResetColor ();

  PostDisplayDrawBoxBottom (StartRow + 5);
}

VOID
PostDisplaySummary (
  IN WS_POST_MANAGER_CONTEXT *Context
  )
{
  UINTN Index;
  CHAR16 SlowestStr[32];
  CHAR16 FastestStr[32];
  INT32 Row;
  INT32 SummaryRows;

  if (Context == NULL) {
    return;
  }

  if (mPostDisplayLive && gST != NULL && gST->ConOut != NULL) {
    gST->ConOut->ClearScreen (gST->ConOut);
    mPostDisplayLive = FALSE;
  }

  /* Calculate available rows for summary */
  SummaryRows = mScreenRows - 10;
  if (SummaryRows < 8) {
    SummaryRows = 8;
  }

  PostDisplaySetCursor (0, 0);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  \x2554");
  PostDisplayRepeatChar (L'\x2550', mScreenCols - 4);
  Print (L"\x2557\n");

  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  \x2502");
  PostDisplayColor (WS_COLOR_HEADER);
  Print (L" WS.FIRMWARE POST \x2502 POST SEQUENCE SUMMARY");
  PostDisplayResetColor ();
  {
    INT32 Pad;
    Pad = mScreenCols - 4 - 35;
    while (Pad > 0) {
      Print (L" ");
      Pad--;
    }
  }
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"\x2502\n");
  Print (L"  \x255A");
  PostDisplayRepeatChar (L'\x2550', mScreenCols - 4);
  Print (L"\x255D\n");
  PostDisplayResetColor ();

  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  CODE  STAGE           STATUS       DURATION\n");
  PostDisplayResetColor ();

  Row = 5;
  for (Index = 0; Index < Context->StageCount && Row < SummaryRows; Index++) {
    if (Context->Stages[Index].Stage == PostStageEntry ||
        Context->Stages[Index].Stage == PostStageComplete) {
      continue;
    }

    PostDisplayStageResult (
      Context->Stages[Index].PostCode,
      PostGetStageName (Context->Stages[Index].Stage),
      Context->Stages[Index].Result,
      Context->Stages[Index].DurationUs);
    Row++;
  }

  PostDisplaySummaryStats (Context, Row + 1);

  if (Context->Stats.SlowestStageUs > 0) {
    PostDisplayFormatDuration (Context->Stats.SlowestStageUs, SlowestStr, sizeof (SlowestStr));
    PostDisplayDetail (L"Slowest stage", SlowestStr);
  }

  if (Context->Stats.FastestStageUs > 0) {
    PostDisplayFormatDuration (Context->Stats.FastestStageUs, FastestStr, sizeof (FastestStr));
    PostDisplayDetail (L"Fastest stage", FastestStr);
  }

  /* Footer */
  PostDisplaySetCursor (0, mScreenRows - 2);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  \x2500\x2500\x2500 WS.FIRMWARE v%d.%d.%d  //  %a",
    WS_POST_MANAGER_VERSION_MAJOR,
    WS_POST_MANAGER_VERSION_MINOR,
    0,
    WS_FIRMWARE_PLATFORM);
  PostDisplayResetColor ();

  PostDisplaySetCursor (0, mScreenRows - 1);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  \x2500\x2500\x2500 END OF POST SEQUENCE");
  PostDisplayResetColor ();
  Print (L"\n");
}

/* ===========================================================================
 *  PUBLIC API — COMPACT SUMMARY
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
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  \x2554");
  PostDisplayRepeatChar (L'\x2550', mScreenCols - 4);
  Print (L"\x2557\n");
  PostDisplayColor (WS_COLOR_HEADER);
  Print (L"  \x2502 WS.FIRMWARE POST \x2502 COMPACT DIAGNOSTICS");
  {
    INT32 Pad;
    Pad = mScreenCols - 4 - 35;
    while (Pad > 0) {
      Print (L" ");
      Pad--;
    }
  }
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"\x2502\n");
  Print (L"  \x255A");
  PostDisplayRepeatChar (L'\x2550', mScreenCols - 4);
  Print (L"\x255D\n");
  PostDisplayResetColor ();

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
 *  PUBLIC API — MODE SELECTION
 * =========================================================================== */

VOID
PostDisplayModeSelection (
  IN WS_POST_MODE CurrentMode
  )
{
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"\n  POST mode: ");
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_ACCENT);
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
 *  PUBLIC API — DIAGNOSTIC CONSOLE HEADER
 * =========================================================================== */

VOID
PostDisplayDiagnosticHeader (
  IN CONST WS_POST_MANAGER_CONTEXT *Context
  )
{
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  \x2554");
  PostDisplayRepeatChar (L'\x2550', mScreenCols - 4);
  Print (L"\x2557\n");
  PostDisplayColor (WS_COLOR_HEADER);
  Print (L"  \x2502 WS.FIRMWARE POST \x2502 DIAGNOSTIC CONSOLE");
  {
    INT32 Pad;
    Pad = mScreenCols - 4 - 36;
    while (Pad > 0) {
      Print (L" ");
      Pad--;
    }
  }
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"\x2502\n");
  Print (L"  \x255A");
  PostDisplayRepeatChar (L'\x2550', mScreenCols - 4);
  Print (L"\x255D\n");
  PostDisplayResetColor ();

  if (Context != NULL) {
    Print (L"\n  %-16s", L"Result");
    PostDisplayColor (PostDisplayResultColor (Context->OverallResult));
    Print (L"[%s]", PostDisplayResultLabel (Context->OverallResult));
    PostDisplayResetColor ();
    Print (L"\n  %-16s %lu us\n\n", L"Elapsed", Context->TotalDurationUs);
  }
}

/* ===========================================================================
 *  PUBLIC API — BURN-IN DISPLAY
 * =========================================================================== */

VOID
PostDisplayBurnInHeader (
  IN UINT8  CurrentRun,
  IN UINT8  TotalRuns,
  IN CONST CHAR16 *StageName
  )
{
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  \x2554");
  PostDisplayRepeatChar (L'\x2550', mScreenCols - 4);
  Print (L"\x2557\n");
  PostDisplayColor (WS_COLOR_ERROR);
  Print (L"  \x2502 WS.FIRMWARE POST \x2502 BURN-IN ENGINE");
  {
    INT32 Pad;
    Pad = mScreenCols - 4 - 33;
    while (Pad > 0) {
      Print (L" ");
      Pad--;
    }
  }
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"\x2502\n");
  Print (L"  \x255A");
  PostDisplayRepeatChar (L'\x2550', mScreenCols - 4);
  Print (L"\x255D\n");
  PostDisplayResetColor ();

  PostDisplayColor (WS_COLOR_BRIGHT);
  Print (L"\n  RUN       %02u / %02u\n", CurrentRun, TotalRuns);
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  STAGE     %s\n", StageName != NULL ? StageName : L"-");
  Print (L"  CYCLE     ");
  PostDisplayColor (WS_COLOR_ACCENT);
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

  /* Determine box position - use a safe row after burn-in output */
  BoxRow = 2;
  if (gST != NULL && gST->ConOut != NULL && gST->ConOut->Mode != NULL) {
    /* Position near bottom of screen, leaving room for the 7-row box */
    BoxRow = mScreenRows - 9;
    if (BoxRow < 2) {
      BoxRow = 2;
    }
  }

  PostDisplayDrawBoxTop (BoxRow, L"BURN-IN RESULT");

  PostDisplayClearRow (BoxRow + 1);
  PostDisplaySetCursor (2, BoxRow + 1);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  %-18s", L"Requested");
  PostDisplayResetColor ();
  Print (L" %u", Result->RequestedRuns);

  PostDisplayClearRow (BoxRow + 2);
  PostDisplaySetCursor (2, BoxRow + 2);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  %-18s", L"Completed");
  PostDisplayResetColor ();
  Print (L" %u", Result->CompletedRuns);

  PostDisplayClearRow (BoxRow + 3);
  PostDisplaySetCursor (2, BoxRow + 3);
  PostDisplayColor (WS_COLOR_PASS);
  Print (L"  %-18s", L"Passed");
  PostDisplayResetColor ();
  Print (L" %u", Result->PassedRuns);

  PostDisplayClearRow (BoxRow + 4);
  PostDisplaySetCursor (2, BoxRow + 4);
  PostDisplayColor (WS_COLOR_ERROR);
  Print (L"  %-18s", L"Failed");
  PostDisplayResetColor ();
  Print (L" %u", Result->FailedRuns);

  PostDisplayClearRow (BoxRow + 5);
  PostDisplaySetCursor (2, BoxRow + 5);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  %-18s", L"Aborted");
  PostDisplayResetColor ();
  Print (L" %s", Result->Aborted ? L"YES" : L"NO");

  PostDisplayClearRow (BoxRow + 6);
  PostDisplaySetCursor (2, BoxRow + 6);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  %-18s", L"Min duration");
  PostDisplayResetColor ();
  Print (L" %s", MinStr);

  PostDisplayClearRow (BoxRow + 7);
  PostDisplaySetCursor (2, BoxRow + 7);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  %-18s", L"Max duration");
  PostDisplayResetColor ();
  Print (L" %s", MaxStr);

  PostDisplayClearRow (BoxRow + 8);
  PostDisplaySetCursor (2, BoxRow + 8);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  %-18s", L"Average duration");
  PostDisplayResetColor ();
  Print (L" %s", AvgStr);

  if (Result->FirstFailureRun != 0) {
    PostDisplayClearRow (BoxRow + 9);
    PostDisplaySetCursor (2, BoxRow + 9);
    PostDisplayColor (WS_COLOR_ERROR);
    Print (L"  %-18s", L"First failure");
    PostDisplayResetColor ();
    Print (L" pass %u, stage %02X, POST %02X",
      Result->FirstFailureRun,
      Result->FirstFailureStage,
      Result->FirstFailurePostCode);
  }

  PostDisplayDrawBoxBottom (BoxRow + 10);
}

/* ===========================================================================
 *  PUBLIC API — ERROR SCREEN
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

  /* === Alarm border === */
  PostDisplaySetCursor (0, 0);
  PostDisplayColor (WS_COLOR_ERROR);
  PostDisplayRepeatChar (L'!', mScreenCols);
  PostDisplayResetColor ();

  PostDisplaySetCursor (0, 1);
  PostDisplayColor (WS_COLOR_ERROR);
  Print (L"!!");
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_HEADER);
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
  {
    INT32 Pad;
    Pad = mScreenCols - 24 - (mScreenCols - 24) / 2;
    while (Pad > 0) {
      Print (L" ");
      Pad--;
    }
  }
  Print (L"!!");
  PostDisplayResetColor ();

  PostDisplaySetCursor (0, 2);
  PostDisplayColor (WS_COLOR_ERROR);
  PostDisplayRepeatChar (L'!', mScreenCols);
  PostDisplayResetColor ();

  /* === Error details === */
  Row = 4;
  PostDisplayDrawBoxTop (Row, L"FAILURE DETAILS");
  Row++;

  PostDisplayClearRow (Row);
  PostDisplaySetCursor (2, Row);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  %-16s", L"DEVICE");
  PostDisplayResetColor ();
  Print (L" %s", DeviceName != NULL ? DeviceName : L"UNKNOWN");
  Row++;

  PostDisplayClearRow (Row);
  PostDisplaySetCursor (2, Row);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  %-16s", L"POST CODE");
  PostDisplayResetColor ();
  PostDisplayColor (WS_COLOR_ERROR);
  Print (L" 0x%02X", PostCode);
  PostDisplayResetColor ();
  Row++;

  PostDisplayClearRow (Row);
  PostDisplaySetCursor (2, Row);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  %-16s", L"RESULT");
  PostDisplayResetColor ();
  PostDisplayColor (PostDisplayResultColor (Result));
  Print (L" [%s]", PostDisplayResultLabel (Result));
  PostDisplayResetColor ();
  Row++;

  if (Message != NULL) {
    PostDisplayClearRow (Row);
    PostDisplaySetCursor (2, Row);
    PostDisplayColor (WS_COLOR_DIM);
    Print (L"  %-16s", L"MESSAGE");
    PostDisplayResetColor ();
    Print (L" %s", Message);
    Row++;
  }

  PostDisplayDrawBoxBottom (Row);
  Row += 2;

  /* === Error trace area === */
  PostDisplayDrawBoxTop (Row, L"SYSTEM STATUS");
  Row++;

  PostDisplayClearRow (Row);
  PostDisplaySetCursor (2, Row);
  PostDisplayColor (WS_COLOR_ERROR);
  Print (L"  HALT — Critical POST error.");
  PostDisplayResetColor ();
  Row++;

  PostDisplayClearRow (Row);
  PostDisplaySetCursor (2, Row);
  PostDisplayColor (WS_COLOR_DIM);
  Print (L"  Check device connections and firmware configuration.");
  PostDisplayResetColor ();
  Row++;

  PostDisplayDrawBoxBottom (Row);
  Row += 2;

  /* === Alarm border bottom === */
  PostDisplaySetCursor (0, mScreenRows - 1);
  PostDisplayColor (WS_COLOR_ERROR);
  PostDisplayRepeatChar (L'!', mScreenCols);
  PostDisplayResetColor ();
}

/* ===========================================================================
 *  PUBLIC API — MODE SETTER
 * =========================================================================== */

VOID
PostDisplaySetMode (
  IN WS_POST_MODE Mode
  )
{
  mPostDisplayMode = Mode;
}

/* ===========================================================================
 *  PUBLIC API — TIME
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
