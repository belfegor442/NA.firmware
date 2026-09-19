/** @file WS firmware UI renderer primitives. */
#include <Uefi.h>
#include <Library/UefiLib.h>
#include <Library/PrintLib.h>
#include "UiRenderer.h"

#define WS_UI_COLOR_NORMAL EFI_TEXT_ATTR (EFI_LIGHTGRAY, EFI_BLACK)
#define WS_UI_COLOR_DIM EFI_TEXT_ATTR (EFI_DARKGRAY, EFI_BLACK)
#define WS_UI_COLOR_CYAN EFI_TEXT_ATTR (EFI_LIGHTCYAN, EFI_BLACK)
#define WS_UI_COLOR_PASS EFI_TEXT_ATTR (EFI_LIGHTGREEN, EFI_BLACK)

STATIC INT32 mColumns = 80;
STATIC INT32 mRows = 25;

VOID UiRendererSetSize(IN INT32 Columns, IN INT32 Rows) {
  if (Columns > 0) mColumns = Columns;
  if (Rows > 0) mRows = Rows;
}
INT32 UiRendererColumns(VOID) { return mColumns; }
INT32 UiRendererRows(VOID) { return mRows; }

STATIC
VOID
UiRenderColor (
  IN UINTN Attribute
  )
{
  if (gST != NULL && gST->ConOut != NULL) {
    gST->ConOut->SetAttribute (gST->ConOut, Attribute);
  }
}
STATIC
VOID
UiRenderResetColor (
  VOID
  )
{
  PostDisplayColor (WS_UI_COLOR_NORMAL);
}
STATIC
BOOLEAN
UiRenderSetCursor (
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
UiRenderClearRow (
  IN INT32 Row
  )
{
  INT32 Index;

  if (!PostDisplaySetCursor (0, Row)) {
    return;
  }

  PostDisplayColor (WS_UI_COLOR_NORMAL);
  for (Index = 0; Index < mColumns; Index++) {
    Print (L" ");
  }
  PostDisplaySetCursor (0, Row);
}
STATIC
VOID
UiRenderClearRowRegion (
  IN INT32 Row,
  IN INT32 StartCol,
  IN INT32 EndCol
  )
{
  INT32 Index;

  if (!PostDisplaySetCursor (StartCol, Row)) {
    return;
  }

  if (EndCol <= StartCol) return;
  EndCol = PostDisplayClampRange (EndCol, StartCol, mColumns);
  for (Index = StartCol; Index < EndCol && Index < mColumns; Index++) {
    Print (L" ");
  }
  PostDisplaySetCursor (StartCol, Row);
}
STATIC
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
STATIC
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
STATIC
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
STATIC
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
  if (!PostDisplaySetCursor (StartCol, Row)) {
    return;
  }
  PostDisplayColor (WS_UI_COLOR_DIM);
  Print (L"%c", LeftChar);
  PostDisplayRepeatChar (FillChar, EndCol - StartCol - 2);
  Print (L"%c", RightChar);
  PostDisplayResetColor ();
}
STATIC
VOID
UiRenderDrawBoxTitle (
  IN INT32 Row,
  IN INT32 StartCol,
  IN INT32 EndCol,
  IN CONST CHAR16 *Title
  )
{
  INT32 TitleLen;
  INT32 Pad;

  if (EndCol <= StartCol + 1 || Title == NULL || !PostDisplaySetCursor (StartCol, Row)) {
    return;
  }

  TitleLen = PostDisplayStrLen (Title);
  if (TitleLen > EndCol - StartCol - 4) {
    TitleLen = EndCol - StartCol - 4;
  }

  PostDisplayColor (WS_UI_COLOR_DIM);
  Print (L"+");
  if (TitleLen > 0) {
    Print (L" ");
    PostDisplayColor (WS_UI_COLOR_CYAN);
    Print (L"%s", Title);
    PostDisplayColor (WS_UI_COLOR_DIM);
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
UiRenderDrawBoxEnd (
  IN INT32 Row,
  IN INT32 StartCol,
  IN INT32 EndCol
  )
{
  PostDisplayDrawHLine (Row, StartCol, EndCol, L'+', L'-', L'+');
}
STATIC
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

  PostDisplayColor (WS_UI_COLOR_DIM);
  Print (L"[");
  PostDisplayColor (WS_UI_COLOR_CYAN);
  for (I = 0; I < FillWidth; I++) {
    Print (L"=");
  }
  if (Percent < 100 && FillWidth < BarWidth) {
    Print (L">");
    FillWidth++;
  }
  PostDisplayColor (WS_UI_COLOR_DIM);
  for (I = FillWidth; I < BarWidth; I++) {
    Print (L" ");
  }
  Print (L"]");
  PostDisplayColor (WS_UI_COLOR_CYAN);
  Print (L" %3u%%", Percent);
  PostDisplayResetColor ();
}
STATIC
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

  if (!PostDisplaySetCursor (Col, Row)) {
    return;
  }

  if (Width < 1) {
    Width = 1;
  }
  FillWidth = (Width * (UINT32)Percent) / 100;

  PostDisplayColor (WS_UI_COLOR_DIM);
  Print (L"[");
  PostDisplayColor (WS_UI_COLOR_CYAN);
  for (I = 0; I < FillWidth; I++) {
    Print (L"=");
  }
  PostDisplayColor (WS_UI_COLOR_DIM);
  for (I = FillWidth; I < Width; I++) {
    Print (L" ");
  }
  Print (L"]");
  PostDisplayResetColor ();
}
VOID UiRendererReset(VOID) { UiRenderResetColor(); }
