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

/**
  Offer a short pre-POST mode selector. If no key is pressed before timeout,
  DefaultMode is returned.
**/
EFI_STATUS
EFIAPI
PostDiagnosticSelectMode (
  IN  WS_POST_MODE DefaultMode,
  OUT WS_POST_MODE *SelectedMode
  );

/**
  Run the interactive diagnostic console against a completed POST context.
  Returns when the operator selects Continue/Exit.
**/
EFI_STATUS
EFIAPI
PostDiagnosticConsole (
  IN CONST WS_POST_MANAGER_CONTEXT *Context
  );

#endif /* WS_POST_DIAGNOSTIC_H_ */
