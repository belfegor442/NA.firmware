/** @file Shared WS.firmware POST stage helpers. */
#ifndef WS_POST_STAGES_COMMON_H_
#define WS_POST_STAGES_COMMON_H_
#include <Uefi.h>
BOOLEAN PostSmbiosGetString(IN UINT8 *StringArea, IN UINT8 StringNum, OUT CHAR16 *Buffer, IN UINTN BufSize, IN UINTN StringAreaSize);
VOID PostAsciiToUnicode(IN CONST CHAR8 *Source, OUT CHAR16 *Dest, IN UINTN MaxLen);

/**
  Scan SMBIOS for the system manufacturer/product and cache the result.

  Called once before the POST banner is drawn so the header can show the
  real platform instead of a build-time constant.
**/
VOID PostPlatformDetectName(VOID);

/**
  @return The detected platform name, or L"Unknown Platform" when SMBIOS is
          unavailable.
**/
CONST CHAR16 *PostPlatformGetName(VOID);

#endif
