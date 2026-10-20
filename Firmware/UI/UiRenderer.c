/** @file WS firmware UI renderer primitives. */
#include <Uefi.h>
#include <Uefi/UefiInternalFormRepresentation.h>
#include <Library/UefiLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/PrintLib.h>
#include <Protocol/GraphicsOutput.h>
#include "UiRenderer.h"
#include "UiTheme.h"


STATIC INT32 mColumns = 80;
STATIC INT32 mRows = 25;
STATIC INT32 mCurColumn = 0;
STATIC INT32 mCurRow = 0;

STATIC INT32 UiRenderClamp(IN INT32 Value, IN INT32 Minimum, IN INT32 Maximum) {
  if (Value < Minimum) return Minimum;
  if (Value > Maximum) return Maximum;
  return Value;
}

//
// Writing the very last cell of the display ((Columns-1, Rows-1)) makes
// SimpleTextOutput wrap the cursor and scroll the whole screen.  Row limits
// are therefore exclusive ends: the full width on normal rows, one cell
// short on the final row.
//
STATIC
INT32
UiRenderRowLimit (
  IN INT32 Row
  )
{
  if (Row == mRows - 1) {
    return (mColumns > 1) ? (mColumns - 1) : mColumns;
  }
  return mColumns;
}

//
// Text grid the GOP framebuffer can actually show: same math the
// GraphicsConsole driver uses to build its modes (glyph 8x19).
//
STATIC
BOOLEAN
UiRendererGetGopTextSize (
  OUT UINTN *Columns,
  OUT UINTN *Rows
  )
{
  EFI_STATUS Status;
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop;
  UINTN Cols;
  UINTN Rws;

  *Columns = 0;
  *Rows = 0;

  if (gBS == NULL) {
    return FALSE;
  }

  Status = gBS->LocateProtocol (
                  &gEfiGraphicsOutputProtocolGuid,
                  NULL,
                  (VOID **)&Gop
                  );
  if (EFI_ERROR (Status) || Gop == NULL ||
      Gop->Mode == NULL || Gop->Mode->Info == NULL) {
    return FALSE;
  }

  if (Gop->Mode->Info->HorizontalResolution == 0 ||
      Gop->Mode->Info->VerticalResolution == 0) {
    return FALSE;
  }

  Cols = Gop->Mode->Info->HorizontalResolution / EFI_GLYPH_WIDTH;
  Rws  = Gop->Mode->Info->VerticalResolution / EFI_GLYPH_HEIGHT;
  if (Cols == 0 || Rws == 0) {
    return FALSE;
  }

  *Columns = Cols;
  *Rows = Rws;
  return TRUE;
}

/**
  Align SimpleTextOutput with the GOP framebuffer.

  The console splitter may advertise a mode (e.g. 240x56 from the serial
  terminal) that the graphics console cannot render.  While the splitter
  mode disagrees with the GOP, QueryMode reports the oversized grid and
  every write outside the real display is dropped.  Select the splitter
  mode whose size matches the GOP so every console device agrees.
**/
EFI_STATUS
UiRendererSyncGraphicsMode (
  VOID
  )
{
  UINTN GopCols;
  UINTN GopRows;
  UINTN MaxMode;
  UINTN Mode;
  UINTN Cols;
  UINTN Rows;

  if (gST == NULL || gST->ConOut == NULL || gST->ConOut->Mode == NULL) {
    return EFI_NOT_READY;
  }

  if (!UiRendererGetGopTextSize (&GopCols, &GopRows)) {
    return EFI_NOT_FOUND;
  }

  Mode = (UINTN)gST->ConOut->Mode->Mode;
  if (!EFI_ERROR (gST->ConOut->QueryMode (
                    gST->ConOut, Mode, &Cols, &Rows)) &&
      Cols == GopCols && Rows == GopRows) {
    return EFI_SUCCESS;
  }

  MaxMode = (UINTN)gST->ConOut->Mode->MaxMode;
  for (Mode = 0; Mode < MaxMode; Mode++) {
    if (EFI_ERROR (gST->ConOut->QueryMode (
                      gST->ConOut, Mode, &Cols, &Rows))) {
      continue;
    }
    if (Cols == GopCols && Rows == GopRows) {
      return gST->ConOut->SetMode (gST->ConOut, Mode);
    }
  }

  return EFI_NOT_FOUND;
}

/**
  Report the active GOP framebuffer resolution in pixels.

  The POST UI uses this to show a real RESOLUTION line instead of leaving
  the graphics mode unknown.
**/
EFI_STATUS
UiRendererGetGopResolution (
  OUT UINTN *Width,
  OUT UINTN *Height
  )
{
  EFI_STATUS Status;
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop;

  if (Width == NULL || Height == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *Width = 0;
  *Height = 0;

  if (gBS == NULL) {
    return EFI_NOT_READY;
  }

  Status = gBS->LocateProtocol (
                  &gEfiGraphicsOutputProtocolGuid,
                  NULL,
                  (VOID **)&Gop
                  );
  if (EFI_ERROR (Status) || Gop == NULL ||
      Gop->Mode == NULL || Gop->Mode->Info == NULL) {
    return EFI_NOT_FOUND;
  }

  if (Gop->Mode->Info->HorizontalResolution == 0 ||
      Gop->Mode->Info->VerticalResolution == 0) {
    return EFI_NOT_READY;
  }

  *Width = Gop->Mode->Info->HorizontalResolution;
  *Height = Gop->Mode->Info->VerticalResolution;
  return EFI_SUCCESS;
}

VOID UiRendererSetSize(IN INT32 Columns, IN INT32 Rows) {
  if (Columns > 0) mColumns = Columns;
  if (Rows > 0) mRows = Rows;
}
INT32 UiRendererColumns(VOID) { return mColumns; }
INT32 UiRendererRows(VOID) { return mRows; }

EFI_STATUS
UiRendererGetSize (
  OUT UINTN *Columns,
  OUT UINTN *Rows
  )
{
  UINTN Cols;
  UINTN Rws;
  UINTN GopCols;
  UINTN GopRows;

  if (Columns == NULL || Rows == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *Columns = (mColumns > 0) ? (UINTN)mColumns : 80;
  *Rows = (mRows > 0) ? (UINTN)mRows : 25;

  if (gST == NULL || gST->ConOut == NULL || gST->ConOut->Mode == NULL) {
    return EFI_NOT_READY;
  }

  Cols = 0;
  Rws = 0;
  if (EFI_ERROR (gST->ConOut->QueryMode (
                    gST->ConOut,
                    gST->ConOut->Mode->Mode,
                    &Cols,
                    &Rws)) ||
      Cols == 0 || Rws == 0) {
    return EFI_DEVICE_ERROR;
  }

  //
  // Never report a grid larger than the framebuffer can show, even if the
  // splitter still advertises a stale oversized mode.
  //
  if (UiRendererGetGopTextSize (&GopCols, &GopRows)) {
    if (Cols > GopCols) {
      Cols = GopCols;
    }
    if (Rws > GopRows) {
      Rws = GopRows;
    }
  }

  *Columns = Cols;
  *Rows = Rws;
  return EFI_SUCCESS;
}

EFI_STATUS
UiRenderClearScreen (
  VOID
  )
{
  if (gST == NULL || gST->ConOut == NULL) {
    return EFI_NOT_READY;
  }

  return gST->ConOut->ClearScreen (gST->ConOut);
}

VOID
UiRenderColor (
  IN UINTN Attribute
  )
{
  if (gST != NULL && gST->ConOut != NULL) {
    gST->ConOut->SetAttribute (gST->ConOut, Attribute);
  }
}
VOID
UiRenderResetColor (
  VOID
  )
{
  UiRenderColor (WS_COLOR_NORMAL);
}
BOOLEAN
UiRenderSetCursor (
  IN INT32 Column,
  IN INT32 Row
  )
{
  if (gST == NULL || gST->ConOut == NULL ||
      Row < 0 || Column < 0 ||
      Column >= mColumns || Row >= mRows ||
      Column >= UiRenderRowLimit (Row)) {
    return FALSE;
  }

  if (EFI_ERROR (gST->ConOut->SetCursorPosition (
                    gST->ConOut, (UINTN)Column, (UINTN)Row))) {
    return FALSE;
  }

  mCurColumn = Column;
  mCurRow = Row;
  return TRUE;
}
VOID
UiRenderClearRow (
  IN INT32 Row
  )
{
  INT32 Index;
  INT32 Limit;

  if (!UiRenderSetCursor (0, Row)) {
    return;
  }

  Limit = UiRenderRowLimit (Row);
  UiRenderColor (WS_COLOR_NORMAL);
  for (Index = 0; Index < Limit; Index++) {
    Print (L" ");
  }
  UiRenderSetCursor (0, Row);
}
VOID
UiRenderClearRowRegion (
  IN INT32 Row,
  IN INT32 StartCol,
  IN INT32 EndCol
  )
{
  INT32 Index;
  INT32 Limit;

  if (!UiRenderSetCursor (StartCol, Row)) {
    return;
  }

  if (EndCol <= StartCol) return;
  Limit = UiRenderRowLimit (Row);
  EndCol = UiRenderClamp (EndCol, StartCol, Limit);
  for (Index = StartCol; Index < EndCol && Index < mColumns; Index++) {
    Print (L" ");
  }
  UiRenderSetCursor (StartCol, Row);
}
VOID
UiRenderRepeatChar (
  IN CHAR16  Char,
  IN INT32   Count
  )
{
  INT32 Index;
  INT32 Limit;

  //
  // Clip to the cells left on the current row so a full-width run can
  // never write the final cell of the screen and scroll it.
  //
  Limit = UiRenderRowLimit (mCurRow) - mCurColumn;
  if (Limit < 0) {
    Limit = 0;
  }
  if (Count > Limit) {
    Count = Limit;
  }

  for (Index = 0; Index < Count; Index++) {
    Print (L"%c", Char);
  }
}
VOID
UiRenderPadTo (
  IN INT32 Col
  )
{
  INT32 Current;
  INT32 Limit;
  Current = Col;
  Limit = UiRenderRowLimit (mCurRow);
  while (Current < Limit) {
    Print (L" ");
    Current++;
  }
}
INT32
UiRenderStrLen (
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
VOID
UiRenderDrawHLine (
  IN INT32 Row,
  IN INT32 StartCol,
  IN INT32 EndCol,
  IN CHAR16 LeftChar,
  IN CHAR16 FillChar,
  IN CHAR16 RightChar
  )
{
  if (EndCol > UiRenderRowLimit (Row)) {
    EndCol = UiRenderRowLimit (Row);
  }
  if (EndCol <= StartCol + 1 || !UiRenderSetCursor (StartCol, Row)) {
    return;
  }
  UiRenderColor (WS_COLOR_DIM);
  Print (L"%c", LeftChar);
  UiRenderRepeatChar (FillChar, EndCol - StartCol - 2);
  Print (L"%c", RightChar);
  UiRenderResetColor ();
}
VOID
UiRenderDrawBoxTitle (
  IN INT32 Row,
  IN INT32 StartCol,
  IN INT32 EndCol,
  IN CONST CHAR16 *Title
  )
{
  INT32 Width;
  INT32 TitleLen;
  INT32 Pad;

  //
  // EndCol is inclusive here; stop one cell earlier on the final row.
  //
  if (EndCol >= UiRenderRowLimit (Row)) {
    EndCol = UiRenderRowLimit (Row) - 1;
  }

  if (EndCol <= StartCol + 1 || Title == NULL ||
      !UiRenderSetCursor (StartCol, Row)) {
    return;
  }

  Width = EndCol - StartCol + 1;
  TitleLen = UiRenderStrLen (Title);

  if (TitleLen > Width - 4) {
    TitleLen = Width - 4;
  }
  if (TitleLen < 0) {
    TitleLen = 0;
  }

  UiRenderColor (WS_COLOR_DIM);
  Print (L"+");

  if (TitleLen > 0) {
    Print (L" ");
    UiRenderColor (WS_COLOR_HEADER);
    for (Pad = 0; Pad < TitleLen; Pad++) {
      Print (L"%c", Title[Pad]);
    }
    UiRenderColor (WS_COLOR_DIM);
    Print (L" ");
  }

  Pad = Width - (TitleLen + 4);
  if (TitleLen == 0) {
    Pad = Width - 2;
  }

  if (Pad > 0) {
    UiRenderRepeatChar (L'-', Pad);
  }

  Print (L"+");
  UiRenderResetColor ();
}
VOID
UiRenderDrawBoxEnd (
  IN INT32 Row,
  IN INT32 StartCol,
  IN INT32 EndCol
  )
{
  UiRenderDrawHLine (Row, StartCol, EndCol + 1, L'+', L'-', L'+');
}
VOID
UiRenderDrawProgressBar (
  IN INT32 Row,
  IN INT32 Col,
  IN INT32 Width,
  IN UINT8 Percent
  )
{
  INT32 FillWidth;
  INT32 I;
  INT32 BarWidth;

  if (!UiRenderSetCursor (Col, Row)) {
    return;
  }

  if (Width < 8) {
    Width = 8;
  }
  if (Col + Width > UiRenderRowLimit (Row)) {
    Width = UiRenderRowLimit (Row) - Col;
  }
  if (Width < 8) {
    return;
  }
  BarWidth = Width - 7;
  if (BarWidth < 1) {
    BarWidth = 1;
  }

  if (BarWidth > 0 && Percent >= 100) {
    FillWidth = BarWidth;
  } else {
    FillWidth = (BarWidth * (UINT32)Percent) / 100;
  }

  UiRenderColor (WS_COLOR_DIM);
  Print (L"[");
  UiRenderColor (WS_COLOR_CYAN);
  for (I = 0; I < FillWidth; I++) {
    Print (L"=");
  }
  if (Percent < 100 && FillWidth < BarWidth) {
    Print (L">");
    FillWidth++;
  }
  UiRenderColor (WS_COLOR_DIM);
  for (I = FillWidth; I < BarWidth; I++) {
    Print (L" ");
  }
  Print (L"]");
  UiRenderColor (WS_COLOR_CYAN);
  Print (L" %3u%%", Percent);
  UiRenderResetColor ();
}
VOID
UiRenderDrawBarGraph (
  IN INT32 Row,
  IN INT32 Col,
  IN INT32 Width,
  IN UINT8 Percent
  )
{
  INT32 FillWidth;
  INT32 I;

  if (!UiRenderSetCursor (Col, Row)) {
    return;
  }

  if (Width < 1) {
    Width = 1;
  }
  //
  // "[", "]", and the fill all take space after Col.
  //
  if (Col + Width + 2 > UiRenderRowLimit (Row)) {
    Width = UiRenderRowLimit (Row) - Col - 2;
  }
  if (Width < 1) {
    return;
  }
  if (Width > 0 && Percent >= 100) {
    FillWidth = Width;
  } else {
    FillWidth = (Width * (UINT32)Percent) / 100;
  }

  UiRenderColor (WS_COLOR_DIM);
  Print (L"[");
  UiRenderColor (WS_COLOR_CYAN);
  for (I = 0; I < FillWidth; I++) {
    Print (L"=");
  }
  UiRenderColor (WS_COLOR_DIM);
  for (I = FillWidth; I < Width; I++) {
    Print (L" ");
  }
  Print (L"]");
  UiRenderResetColor ();
}
