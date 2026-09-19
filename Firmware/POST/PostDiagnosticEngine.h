/** @file
 *  POST diagnostic execution helpers.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#ifndef WS_POST_DIAGNOSTIC_ENGINE_H_
#define WS_POST_DIAGNOSTIC_ENGINE_H_

#include <Uefi.h>
#include "WsPostManager.h"
#include "PostDiagnosticTypes.h"

EFI_STATUS
EFIAPI
PostDiagnosticBurnInDetailed (
  IN  WS_POST_MODE Mode,
  IN  UINTN RunCount,
  OUT WS_POST_BURNIN_RESULT *Result
  );

EFI_STATUS
EFIAPI
PostDiagnosticBurnIn (
  IN  WS_POST_MODE Mode,
  IN  UINTN RunCount,
  OUT UINTN *PassedRuns,
  OUT UINTN *FailedRuns
  );


#endif /* WS_POST_DIAGNOSTIC_ENGINE_H_ */
