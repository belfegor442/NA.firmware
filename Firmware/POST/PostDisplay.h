/** @file WS.firmware POST display interface. */
#ifndef WS_POST_DISPLAY_H_
#define WS_POST_DISPLAY_H_

#include <Uefi.h>
#include "WsPostManager.h"
#include "PostDiagnosticTypes.h"

VOID PostDisplayBanner(VOID);
VOID PostDisplayStageHeader(IN UINT8 StageNumber, IN CONST CHAR16 *Name, IN UINT8 PostCode);
VOID PostDisplayDetail(IN CONST CHAR16 *Label, IN CONST CHAR16 *Value);
VOID PostDisplayDetailInt(IN CONST CHAR16 *Label, IN UINT64 Value);
VOID PostDisplayStageResult(IN UINT8 StageNumber, IN UINT8 PostCode, IN CONST CHAR16 *Name, IN WS_POST_RESULT Result, IN UINT64 DurationUs);
VOID PostDisplayResult(IN WS_POST_RESULT Result, IN UINT64 DurationUs);
VOID PostDisplaySummary(IN WS_POST_MANAGER_CONTEXT *Context);
VOID PostDisplayCompactSummary(IN WS_POST_MANAGER_CONTEXT *Context);
UINT64 PostGetTimeUs(VOID);
VOID PostDisplaySetMode(IN WS_POST_MODE Mode);
VOID PostDisplayModeSelection(IN WS_POST_MODE CurrentMode);
VOID PostDisplayDiagnosticHeader(IN CONST WS_POST_MANAGER_CONTEXT *Context);
VOID PostDisplayBurnInHeader(IN UINT8 CurrentRun, IN UINT8 TotalRuns, IN CONST CHAR16 *StageName);
VOID PostDisplayBurnInRunResult(IN UINT8 Run, IN UINT8 Total, IN WS_POST_RESULT Result, IN UINT64 DurationUs);
VOID PostDisplayBurnInSummary(IN CONST WS_POST_BURNIN_RESULT *Result);
VOID PostDisplayErrorScreen(IN UINT8 PostCode, IN CONST CHAR16 *DeviceName, IN WS_POST_RESULT Result, IN CONST CHAR16 *Message);
VOID PostDisplayNoiseUpdate(IN CONST CHAR16 *Line);

#endif
