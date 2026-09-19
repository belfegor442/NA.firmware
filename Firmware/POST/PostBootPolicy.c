/** @file
 *  POST Boot Policy Implementation
 *
 *  Separates POST diagnostic results from boot decisions.
 *  Evaluates required stage failures, warnings, and unavailable stages
 *  to determine if boot should proceed, warn, or halt.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/UefiLib.h>

#include "WsPostManager.h"

/**
  Evaluate boot policy based on POST context.

  Policy mapping:
    PASS + no issues        -> EFI_SUCCESS,   ShouldHalt=FALSE, Action=CONTINUE
    NOT_PERFORMED           -> EFI_SUCCESS,   ShouldHalt=FALSE, Action=CONTINUE
    SKIPPED                 -> EFI_SUCCESS,   ShouldHalt=FALSE, Action=CONTINUE
    WARNING                 -> EFI_SUCCESS,   ShouldHalt=FALSE, Action=WARN
    UNAVAILABLE             -> EFI_SUCCESS,   ShouldHalt=FALSE, Action=CONTINUE
    ERROR + required stage  -> EFI_DEVICE_ERROR, ShouldHalt=TRUE, Action=HALT
    ERROR + optional stage  -> EFI_SUCCESS,   ShouldHalt=FALSE, Action=WARN

  @param[in]  Context  The POST manager context with all stage results.
  @param[out] Policy   The boot policy decision.
**/
VOID
PostBootPolicyEvaluate (
  IN  CONST WS_POST_MANAGER_CONTEXT *Context,
  OUT WS_POST_BOOT_POLICY           *Policy
  )
{
  if (Policy == NULL) {
    return;
  }

  Policy->PostResult          = PostResultPass;
  Policy->ShouldHalt          = FALSE;
  Policy->RequiredStageFailed = FALSE;
  Policy->HasWarnings         = FALSE;
  Policy->HasUnavailable      = FALSE;
  Policy->Action              = L"CONTINUE";
  Policy->RequiredPassed      = 0;
  Policy->RequiredTotal       = 0;

  if (Context == NULL) {
    Policy->OverallStatus = EFI_INVALID_PARAMETER;
    Policy->ShouldHalt   = TRUE;
    Policy->Action        = L"HALT";
    return;
  }

  Policy->PostResult          = Context->OverallResult;
  Policy->RequiredStageFailed = Context->RequiredStageFailed;

  //
  // Derive required-stage progress from the actual recorded stages.
  // A required stage is considered passed only when its result is PASS.
  //
  {
    UINT32 Index;
    Policy->RequiredPassed = 0;
    Policy->RequiredTotal  = 0;

    for (Index = 0; Index < Context->StageCount && Index < WS_POST_MAX_STAGES; Index++) {
      if (Context->Stages[Index].Required) {
        Policy->RequiredTotal++;
        if (Context->Stages[Index].Result == PostResultPass) {
          Policy->RequiredPassed++;
        }
      }
    }
  }
  Policy->HasWarnings         = Context->HasWarnings;
  Policy->HasUnavailable      = Context->HasUnavailable;

  //
  // Decision logic based on overall result and context flags.
  //
  switch (Context->OverallResult) {
    case PostResultPass:
      Policy->OverallStatus = EFI_SUCCESS;
      Policy->Action = L"CONTINUE";
      break;

    case PostResultNotPerformed:
      Policy->OverallStatus = EFI_SUCCESS;
      Policy->Action = L"CONTINUE";
      break;

    case PostResultSkipped:
      Policy->OverallStatus = EFI_SUCCESS;
      Policy->Action = L"CONTINUE";
      break;

    case PostResultWarning:
      Policy->OverallStatus = EFI_SUCCESS;
      Policy->Action = L"WARN";
      break;

    case PostResultUnavailable:
      Policy->OverallStatus = EFI_SUCCESS;
      Policy->Action = L"CONTINUE";
      break;

    case PostResultError:
      if (Context->RequiredStageFailed) {
        //
        // A required stage failed: critical error, halt boot.
        //
        Policy->OverallStatus = EFI_DEVICE_ERROR;
        Policy->ShouldHalt = TRUE;
        Policy->Action = L"HALT";
      } else {
        //
        // Only optional stages had errors: warn but allow boot.
        //
        Policy->OverallStatus = EFI_SUCCESS;
        Policy->Action = L"WARN";
      }
      break;

    default:
      Policy->OverallStatus = EFI_DEVICE_ERROR;
      Policy->ShouldHalt = TRUE;
      Policy->Action = L"HALT";
      break;
  }
}
