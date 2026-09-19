/** @file Shared WS.firmware POST stage helpers. */
#include <Uefi.h>
#include "PostStagesCommon.h"

/**
  Extract the Nth SMBIOS string from the string area.

  @param[in]  StringArea  Pointer to the start of the string area.
  @param[in]  StringNum   1-based string number to extract.
  @param[out] Buffer      Buffer to receive the converted string.
  @param[in]  BufSize     Size of Buffer in CHAR16.

  @retval TRUE   String extracted successfully.
  @retval FALSE  String not found or out of range.
**/
BOOLEAN
PostSmbiosGetString (
  IN  UINT8   *StringArea,
  IN  UINT8   StringNum,
  OUT CHAR16  *Buffer,
  IN  UINTN   BufSize,
  IN  UINTN   StringAreaSize
  )
{
  UINT8  *Current;
  UINTN  Num;
  UINTN  Len;

  if (StringArea == NULL || StringNum == 0 || Buffer == NULL || BufSize == 0 || StringAreaSize == 0) {
    return FALSE;
  }

  Current = StringArea;
  Num = 1;

  while (Num < StringNum) {
    if ((UINTN)(Current - StringArea) >= StringAreaSize ||
        StringAreaSize - (UINTN)(Current - StringArea) < 2) {
      return FALSE;
    }
    while ((UINTN)(Current - StringArea) < StringAreaSize && *Current != 0) {
      Current++;
    }
    if ((UINTN)(Current - StringArea) >= StringAreaSize) {
      return FALSE;
    }
    Current++;
    Num++;
  }

  if ((UINTN)(Current - StringArea) >= StringAreaSize || *Current == 0) {
    return FALSE;
  }

  // Bounded ASCII to Unicode conversion.
  Len = 0;
  while (Len < StringAreaSize - (UINTN)(Current - StringArea) &&
         Current[Len] != 0) {
    Len++;
  }
  if (Len == StringAreaSize - (UINTN)(Current - StringArea)) {
    return FALSE;
  }
  if (Len >= BufSize) {
    Len = BufSize - 1;
  }
  for (Num = 0; Num < Len; Num++) {
    Buffer[Num] = (CHAR16)Current[Num];
  }
  Buffer[Num] = L'\0';
  return TRUE;
}

/**
  Convert a CHAR8 vendor string to CHAR16.

  @param[in]  Source  ASCII source string.
  @param[out] Dest    Unicode destination buffer.
  @param[in]  MaxLen  Maximum characters to convert.
**/
VOID
PostAsciiToUnicode (
  IN  CONST CHAR8 *Source,
  OUT CHAR16      *Dest,
  IN  UINTN       MaxLen
  )
{
  UINTN  Index;

  if (Source == NULL || Dest == NULL || MaxLen == 0) {
    return;
  }

  //
  // MaxLen is the destination capacity, including the terminating NUL.
  //
  for (Index = 0; Index + 1 < MaxLen && Source[Index] != '\0'; Index++) {
    Dest[Index] = (CHAR16)Source[Index];
  }
  Dest[Index] = L'\0';
}
