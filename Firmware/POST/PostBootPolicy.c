/** @file
 *  POST Boot Policy Implementation
 *
 *  Separates POST diagnostic results from boot decisions.
 *  Validates the POST context and evaluates stage results to determine
 *  whether boot should proceed, warn, or halt.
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
    PASS                  -> EFI_SUCCESS,        CONTINUE unless required
                            stage failures are recorded.
    NOT_PERFORMED         -> EFI_SUCCESS,        CONTINUE unless required
                            stages remain unsatisfied.
    SKIPPED               -> EFI_SUCCESS,        CONTINUE unless required
                            stages remain unsatisfied.
    WARNING               -> EFI_SUCCESS,        WARN.
    UNAVAILABLE           -> EFI_SUCCESS,        CONTINUE unless required
                            stages remain unsatisfied.
    ERROR + required fail -> EFI_DEVICE_ERROR,   HALT.
    ERROR + optional fail -> EFI_SUCCESS,        WARN.
    Invalid context       -> EFI_INVALID_PARAMETER or EFI_DEVICE_ERROR,
                            HALT.

  A required stage is considered passed only when its recorded result
  is PostResultPass. Required stages that are not passed prevent boot
  from continuing, regardless of the aggregate result.

  @param[in]  Context  The POST manager context with all stage results.
  @param[out] Policy   The boot policy decision.

  @retval None
**/
VOID
PostBootPolicyEvaluate (
  IN  CONST WS_POST_MANAGER_CONTEXT *Context,
  OUT WS_POST_BOOT_POLICY           *Policy
  )
{
  UINT32 Index;
  BOOLEAN RequiredStageNotPassed;
  BOOLEAN RequiredStageFailed;
  BOOLEAN InvalidContext;

  if (Policy == NULL) {
    return;
  }

  Policy->PostResult          = PostResultPass;
  Policy->OverallStatus       = EFI_SUCCESS;
  Policy->ShouldHalt          = FALSE;
  Policy->RequiredStageFailed = FALSE;
  Policy->HasWarnings         = FALSE;
  Policy->HasUnavailable      = FALSE;
  Policy->Action              = L"CONTINUE";
  Policy->RequiredPassed      = 0;
  Policy->RequiredTotal       = 0;

  if (Context == NULL) {
    Policy->OverallStatus = EFI_INVALID_PARAMETER;
    Policy->ShouldHalt    = TRUE;
    Policy->Action        = L"HALT";
    return;
  }

  Policy->PostResult     = Context->OverallResult;
  Policy->HasWarnings    = Context->HasWarnings;
  Policy->HasUnavailable = Context->HasUnavailable;

  InvalidContext         = FALSE;
  RequiredStageFailed    = Context->RequiredStageFailed;
  RequiredStageNotPassed = FALSE;

  //
  // Validate the stage count before accessing the stage array.
  //
  if (Context->StageCount > WS_POST_MAX_STAGES) {
    InvalidContext = TRUE;
  } else {
    //
    // Derive required-stage progress from recorded stage results.
    //
    for (Index = 0; Index < Context->StageCount; Index++) {
      if (!Context->Stages[Index].Required) {
        continue;
      }

      Policy->RequiredTotal++;

      if (Context->Stages[Index].Result == PostResultPass) {
        Policy->RequiredPassed++;
      } else {
        RequiredStageNotPassed = TRUE;

        if (Context->Stages[Index].Result == PostResultError) {
          RequiredStageFailed = TRUE;
        }
      }
    }
  }

  Policy->RequiredStageFailed = RequiredStageFailed;

  //
  // An invalid context cannot be trusted to authorize boot.
  //
  if (InvalidContext) {
    Policy->OverallStatus = EFI_DEVICE_ERROR;
    Policy->ShouldHalt    = TRUE;
    Policy->Action        = L"HALT";
    return;
  }

  //
  // A failed required stage or an unsatisfied required stage prevents
  // boot, even if the aggregate result incorrectly reports PASS.
  //
  if (RequiredStageFailed || RequiredStageNotPassed) {
    Policy->OverallStatus = EFI_DEVICE_ERROR;
    Policy->ShouldHalt    = TRUE;
    Policy->Action        = L"HALT";
    return;
  }

  //
  // Apply the aggregate POST result after validating required stages.
  //
  switch (Context->OverallResult) {
    case PostResultPass:
      Policy->OverallStatus = EFI_SUCCESS;
      Policy->Action        = L"CONTINUE";
      break;

    case PostResultNotPerformed:
      Policy->OverallStatus = EFI_SUCCESS;
      Policy->Action        = L"CONTINUE";
      break;

    case PostResultSkipped:
      Policy->OverallStatus = EFI_SUCCESS;
      Policy->Action        = L"CONTINUE";
      break;

    case PostResultWarning:
      Policy->OverallStatus = EFI_SUCCESS;
      Policy->Action        = L"WARN";
      break;

    case PostResultUnavailable:
      Policy->OverallStatus = EFI_SUCCESS;
      Policy->Action        = L"CONTINUE";
      break;

    case PostResultError:
      Policy->OverallStatus = EFI_SUCCESS;
      Policy->Action        = L"WARN";
      break;

    default:
      //
      // Unknown aggregate results are treated as errors.
      //
      Policy->OverallStatus = EFI_DEVICE_ERROR;
      Policy->ShouldHalt    = TRUE;
      Policy->Action        = L"HALT";
      break;
  }
}