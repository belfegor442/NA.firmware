/** @file
 *  Interactive POST diagnostic console interface.
 *
 *  Declares the public interface for POST mode selection, mode naming,
 *  and the interactive diagnostic console.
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
#include "../UI/UiSettings.h"

/**
  Return the display name of a POST execution mode.

  @param[in] Mode  POST execution mode.

  @return A static, null-terminated Unicode string describing the mode.
          Returns L"UNKNOWN" for unsupported mode values.
**/
CONST CHAR16 *
EFIAPI
PostDiagnosticModeName (
  IN WS_POST_MODE Mode
  );

/**
  Select the POST execution mode using the firmware console.

  Displays the mode-selection interface and waits for operator input
  until the configured timeout expires.

  @param[in]  DefaultMode   Default mode used when no valid selection
                            is made before the timeout.
  @param[out] SelectedMode  Receives the selected execution mode.

  @retval EFI_SUCCESS           A mode was selected or the timeout expired.
  @retval EFI_INVALID_PARAMETER SelectedMode is NULL.
  @retval EFI_NOT_READY         Required UEFI console services are unavailable.
  @retval Others                An input operation failed.
**/
EFI_STATUS
EFIAPI
PostDiagnosticSelectMode (
  IN  WS_POST_MODE DefaultMode,
  OUT WS_POST_MODE *SelectedMode
  );

/**
  Run the interactive POST diagnostic console.

  Provides access to POST stage details, retained logs, hardware inventory,
  persistent history, burn-in testing, and boot-related settings.

  The supplied POST context is treated as the initial snapshot. Operations
  that execute new diagnostics may update the manager's active context.

  @param[in]     Context            Initial POST manager context.
  @param[in,out] Settings           Firmware UI and POST configuration.
  @param[in]     SettingsLoadStatus Status returned by settings loading.

  @retval EFI_SUCCESS           The console exited normally.
  @retval EFI_INVALID_PARAMETER A required argument is NULL.
  @retval EFI_COMPROMISED_DATA  The supplied POST context is invalid.
  @retval Others                A required console operation failed.
**/
EFI_STATUS
EFIAPI
PostDiagnosticConsole (
  IN CONST WS_POST_MANAGER_CONTEXT *Context,
  IN OUT WS_UI_SETTINGS            *Settings,
  IN EFI_STATUS                    SettingsLoadStatus
  );

#endif /* WS_POST_DIAGNOSTIC_H_ */