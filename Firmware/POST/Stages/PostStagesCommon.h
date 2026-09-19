/** @file Shared WS.firmware POST stage helpers. */
#ifndef WS_POST_STAGES_COMMON_H_
#define WS_POST_STAGES_COMMON_H_
#include <Uefi.h>
BOOLEAN PostSmbiosGetString(IN UINT8 *StringArea, IN UINT8 StringNum, OUT CHAR16 *Buffer, IN UINTN BufSize, IN UINTN StringAreaSize);
VOID PostAsciiToUnicode(IN CONST CHAR8 *Source, OUT CHAR16 *Dest, IN UINTN MaxLen);
#endif
