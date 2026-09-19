/** @file Shared POST display formatting helpers. */
#include <Uefi.h>
#include <Library/UefiLib.h>
#include <Library/PrintLib.h>
#include "PostDisplayFormat.h"

#define WS_COLOR_PASS     EFI_TEXT_ATTR (EFI_LIGHTGREEN, EFI_BLACK)
#define WS_COLOR_WARN     EFI_TEXT_ATTR (EFI_YELLOW, EFI_BLACK)
#define WS_COLOR_ERROR    EFI_TEXT_ATTR (EFI_LIGHTRED, EFI_BLACK)
#define WS_COLOR_MUTED    EFI_TEXT_ATTR (EFI_DARKGRAY, EFI_BLACK)
#define WS_COLOR_DIM      EFI_TEXT_ATTR (EFI_DARKGRAY, EFI_BLACK)
/* ===========================================================================
 *  FORMATTING HELPERS
 * =========================================================================== */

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
    UnicodeSPrint (Buf, BufSize, L"%lu.%03lu s",
      (UINT64)(DurationUs / 1000000),
      (UINT64)((DurationUs % 1000000) / 1000));
  } else if (DurationUs >= 1000) {
    UnicodeSPrint (Buf, BufSize, L"%lu.%02lu ms",
      (UINT64)(DurationUs / 1000),
      (UINT64)((DurationUs % 1000) / 10));
  } else {
    UnicodeSPrint (Buf, BufSize, L"%lu us", DurationUs);
  }
}

VOID
PostDisplayFormatElapsed (
  IN  UINT64 ElapsedUs,
  OUT CHAR16 *Buf,
  IN  UINTN   BufSize
  )
{
  UINT64 TotalSec;
  UINT64 Hour;
  UINT64 Min;
  UINT64 Sec;

  if (Buf == NULL || BufSize == 0) {
    return;
  }

  TotalSec = ElapsedUs / 1000000;
  Hour = TotalSec / 3600;
  Min = (TotalSec % 3600) / 60;
  Sec = TotalSec % 60;
  UnicodeSPrint (Buf, BufSize, L"%02lu:%02lu:%02lu", Hour, Min, Sec);
}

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


VOID
PostDisplayFormatPercent (
  IN UINT64 Current,
  IN UINT64 Total,
  OUT CHAR16 *Buf,
  IN UINTN BufSize
  )
{
  UINT64 Percent;

  if (Buf == NULL || BufSize == 0) {
    return;
  }

  if (Total == 0) {
    UnicodeSPrint (Buf, BufSize, L"--");
    return;
  }

  if (Current >= Total) {
    Percent = 100;
  } else if (Current > MAX_UINT64 / 100) {
    Percent = 99;
  } else {
    Percent = (Current * 100) / Total;
  }
  UnicodeSPrint (Buf, BufSize, L"%lu%%", Percent);
}
