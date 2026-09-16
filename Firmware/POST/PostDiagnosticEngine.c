/** @file
 *  POST diagnostic execution helpers.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/BaseMemoryLib.h>

#include "PostDiagnosticEngine.h"

EFI_STATUS
EFIAPI
PostDiagnosticBurnIn (
  IN  WS_POST_MODE Mode,
  IN  UINTN        RunCount,
  OUT UINTN        *PassedRuns,
  OUT UINTN        *FailedRuns
  )
{
  EFI_STATUS Status;
  UINTN Run;
  UINTN Passed;
  UINTN Failed;
  WS_POST_MANAGER_CONTEXT Context;

  if (PassedRuns == NULL || FailedRuns == NULL ||
      RunCount == 0 || RunCount > WS_POST_DIAGNOSTIC_BURNIN_MAX_RUNS) {
    return EFI_INVALID_PARAMETER;
  }

  Passed = 0;
  Failed = 0;
  ZeroMem (&Context, sizeof (Context));

  for (Run = 0; Run < RunCount; Run++) {
    WsPostManagerReset ();

    Status = WsPostManagerInitializeMode (Mode);
    if (EFI_ERROR (Status)) {
      *PassedRuns = Passed;
      *FailedRuns = Failed;
      return EFI_ABORTED;
    }

    Status = WsPostManagerGetContext (&Context);
    if (EFI_ERROR (Status)) {
      *PassedRuns = Passed;
      *FailedRuns = Failed;
      return Status;
    }

    if (Context.OverallResult == PostResultError) {
      Failed++;
    } else {
      Passed++;
    }
  }

  *PassedRuns = Passed;
  *FailedRuns = Failed;
  return EFI_SUCCESS;
}
