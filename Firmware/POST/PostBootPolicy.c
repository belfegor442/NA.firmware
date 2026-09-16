/** @file
 *  POST Boot Policy Implementation
 *
 *  Separates POST diagnostic results from boot decisions.
 *  Does not implement complex recovery; prepares architecture for it.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/UefiLib.h>

#include "WsPostManager.h"

/**
  Evaluate boot policy based on POST result.

  Policy mapping:
    PASS         -> EFI_SUCCESS,   ShouldHalt=FALSE, Action=CONTINUE
    NOT_PERFORMED-> EFI_SUCCESS,   ShouldHalt=FALSE, Action=CONTINUE
    SKIPPED      -> EFI_SUCCESS,   ShouldHalt=FALSE, Action=CONTINUE
    WARNING      -> EFI_SUCCESS,   ShouldHalt=FALSE, Action=WARN
    UNAVAILABLE  -> EFI_SUCCESS,   ShouldHalt=FALSE, Action=CONTINUE
    ERROR        -> EFI_device_ERROR, ShouldHalt=TRUE, Action=HALT

  @param[in]  Overall  The overall POST result.
  @param[out] Policy   The boot policy decision.
**/
VOID
PostBootPolicyEvaluate (
  IN  WS_POST_RESULT      Overall,
  OUT WS_POST_BOOT_POLICY *Policy
  )
{
  if (Policy == NULL) {
    return;
  }

  Policy->PostResult    = Overall;
  Policy->ShouldHalt    = FALSE;
  Policy->Action        = L"CONTINUE";

  switch (Overall) {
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
      Policy->OverallStatus = EFI_DEVICE_ERROR;
      Policy->ShouldHalt = TRUE;
      Policy->Action = L"HALT";
      break;

    default:
      Policy->OverallStatus = EFI_DEVICE_ERROR;
      Policy->ShouldHalt = TRUE;
      Policy->Action = L"HALT";
      break;
  }
}
