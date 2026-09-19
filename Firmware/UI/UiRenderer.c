/** @file WS firmware UI renderer primitives. */
#include <Uefi.h>
#include <Library/UefiLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/PrintLib.h>
#include "UiRenderer.h"
#include "UiTheme.h"


STATIC INT32 mColumns = 80;
STATIC INT32 mRows = 25;

STATIC INT32 UiRenderClamp(IN INT32 Value, IN INT32 Minimum, IN INT32 Maximum) {
  if (Value < Minimum) return Minimum;
  if (Value > Maximum) return Maximum;
  return Value;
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
      Column >= mColumns || Row >= mRows) {
    return FALSE;
  }

  return !EFI_ERROR (gST->ConOut->SetCursorPosition (
    gST->ConOut, (UINTN)Column, (UINTN)Row));
}
VOID
UiRenderClearRow (
  IN INT32 Row
  )
{
  INT32 Index;

  if (!UiRenderSetCursor (0, Row)) {
    return;
  }

  UiRenderColor (WS_COLOR_NORMAL);
  for (Index = 0; Index < mColumns; Index++) {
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

  if (!UiRenderSetCursor (StartCol, Row)) {
    return;
  }

  if (EndCol <= StartCol) return;
  EndCol = UiRenderClamp (EndCol, StartCol, mColumns);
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
  Current = Col;
  while (Current < mColumns) {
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
  if (EndCol > mColumns) {
    EndCol = mColumns;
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

  if (EndCol >= mColumns) {
    EndCol = mColumns - 1;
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
    UiRenderColor (WS_COLOR_CYAN);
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
  if (Col + Width > mColumns) {
    Width = mColumns - Col;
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
  if (Col + Width > mColumns) {
    Width = mColumns - Col;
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
