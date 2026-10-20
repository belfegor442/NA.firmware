#ifndef WS_UI_RENDERER_H_
#define WS_UI_RENDERER_H_
#include <Uefi.h>
VOID UiRendererSetSize(IN INT32 Columns, IN INT32 Rows);
INT32 UiRendererColumns(VOID);
INT32 UiRendererRows(VOID);
EFI_STATUS UiRendererGetSize(OUT UINTN *Columns, OUT UINTN *Rows);
EFI_STATUS UiRendererSyncGraphicsMode(VOID);
EFI_STATUS UiRendererGetGopResolution(OUT UINTN *Width, OUT UINTN *Height);
EFI_STATUS UiRenderClearScreen(VOID);
VOID UiRenderColor(IN UINTN Attribute);
VOID UiRenderResetColor(VOID);
BOOLEAN UiRenderSetCursor(IN INT32 Column, IN INT32 Row);
VOID UiRenderClearRow(IN INT32 Row);
VOID UiRenderClearRowRegion(IN INT32 Row, IN INT32 StartCol, IN INT32 EndCol);
VOID UiRenderRepeatChar(IN CHAR16 Char, IN INT32 Count);
VOID UiRenderPadTo(IN INT32 Col);
INT32 UiRenderStrLen(IN CONST CHAR16 *Str);
VOID UiRenderDrawHLine(IN INT32 Row, IN INT32 StartCol, IN INT32 EndCol, IN CHAR16 LeftChar, IN CHAR16 FillChar, IN CHAR16 RightChar);
VOID UiRenderDrawBoxTitle(IN INT32 Row, IN INT32 StartCol, IN INT32 EndCol, IN CONST CHAR16 *Title);
VOID UiRenderDrawBoxEnd(IN INT32 Row, IN INT32 StartCol, IN INT32 EndCol);
VOID UiRenderDrawProgressBar(IN INT32 Row, IN INT32 Col, IN INT32 Width, IN UINT8 Percent);
VOID UiRenderDrawBarGraph(IN INT32 Row, IN INT32 Col, IN INT32 Width, IN UINT8 Percent);
#endif
