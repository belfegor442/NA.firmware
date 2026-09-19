/** @file Shared POST display formatting helpers. */
#ifndef WS_POST_DISPLAY_FORMAT_H_
#define WS_POST_DISPLAY_FORMAT_H_
#include <Uefi.h>
#include "PostStage.h"
#include "PostResult.h"
#define WS_COLOR_PASS     EFI_TEXT_ATTR (EFI_LIGHTGREEN, EFI_BLACK)
#define WS_COLOR_WARN     EFI_TEXT_ATTR (EFI_YELLOW, EFI_BLACK)
#define WS_COLOR_ERROR    EFI_TEXT_ATTR (EFI_LIGHTRED, EFI_BLACK)
#define WS_COLOR_MUTED    EFI_TEXT_ATTR (EFI_DARKGRAY, EFI_BLACK)
#define WS_COLOR_DIM      EFI_TEXT_ATTR (EFI_DARKGRAY, EFI_BLACK)
VOID PostDisplayFormatDuration(IN UINT64 DurationUs, OUT CHAR16 *Buf, IN UINTN BufSize);
VOID PostDisplayFormatElapsed(IN UINT64 ElapsedUs, OUT CHAR16 *Buf, IN UINTN BufSize);
VOID PostDisplayModeString(IN WS_POST_MODE Mode, OUT CHAR16 *Buf, IN UINTN BufSize);
UINTN PostDisplayResultColor(IN WS_POST_RESULT Result);
CONST CHAR16 *PostDisplayResultSymbol(IN WS_POST_RESULT Result);
CONST CHAR16 *PostDisplayResultLabel(IN WS_POST_RESULT Result);
CONST CHAR16 *PostDisplayResultBracket(IN WS_POST_RESULT Result);
VOID PostDisplayModeTag(IN WS_POST_MODE Mode);
#endif
