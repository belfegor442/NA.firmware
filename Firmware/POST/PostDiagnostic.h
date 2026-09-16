/** @file
 *  Interactive POST diagnostic console.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#ifndef WS_POST_DIAGNOSTIC_H_
#define WS_POST_DIAGNOSTIC_H_

#include <Uefi.h>
#include "PostStage.h"
#include "PostResult.h"
#include "PostLogger.h"
#include "WsPostManager.h"

CONST CHAR16 *
PostDiagnosticModeName (
  IN WS_POST_MODE Mode
  );

EFI_STATUS
EFIAPI
PostDiagnosticSelectMode (
  IN  WS_POST_MODE DefaultMode,
  OUT WS_POST_MODE *SelectedMode
  );

EFI_STATUS
EFIAPI
PostDiagnosticConsole (
  IN CONST WS_POST_MANAGER_CONTEXT *Context
  );

#endif /* WS_POST_DIAGNOSTIC_H_ */
