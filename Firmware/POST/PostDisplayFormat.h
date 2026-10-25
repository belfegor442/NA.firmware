/** @file Shared POST display formatting helpers. */

#ifndef WS_POST_DISPLAY_FORMAT_H_
#define WS_POST_DISPLAY_FORMAT_H_

#include <Uefi.h>

#include "PostStage.h"
#include "PostResult.h"
#include "WsPostManager.h"

VOID
PostDisplayFormatDuration (
  IN  UINT64 DurationUs,
  OUT CHAR16 *Buf,
  IN  UINTN   BufSize
  );

VOID
PostDisplayFormatElapsed (
  IN  UINT64 ElapsedUs,
  OUT CHAR16 *Buf,
  IN  UINTN   BufSize
  );

VOID
PostDisplayModeString (
  IN  WS_POST_MODE Mode,
  OUT CHAR16       *Buf,
  IN  UINTN         BufSize
  );

UINTN
PostDisplayResultColor (
  IN WS_POST_RESULT Result
  );

CONST CHAR16 *
PostDisplayResultSymbol (
  IN WS_POST_RESULT Result
  );

CONST CHAR16 *
PostDisplayResultLabel (
  IN WS_POST_RESULT Result
  );

CONST CHAR16 *
PostDisplayResultBracket (
  IN WS_POST_RESULT Result
  );

CONST CHAR16 *
PostDisplayModeTag (
  IN WS_POST_MODE Mode
  );

#endif