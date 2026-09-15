/** @file
 *  POST Manager Header for WS.firmware
 *
 *  Provides DXE-phase POST status reporting for the firmware.
 *  Uses a table-driven stage execution model.
 *
 *  This is NOT a SEC/PEI hardware POST. It runs as a DXE driver
 *  and tracks the results of software-level initialization stages.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#ifndef WS_POST_MANAGER_H_
#define WS_POST_MANAGER_H_

#include <Uefi.h>
#include "PostStage.h"
#include "PostResult.h"

#define WS_POST_MANAGER_VERSION_MAJOR  0
#define WS_POST_MANAGER_VERSION_MINOR  1

///
/// Maximum number of POST stages tracked.
/// When exceeded, PostRecordStage() returns EFI_OUT_OF_RESOURCES.
///
#define WS_POST_MAX_STAGES  16

///
/// Individual POST stage record.
///
/// Each record stores the stage identifier, the semantic result of the
/// stage, and the UEFI status code from the underlying operation.
///
/// Coherence rules:
///   PostResultPass        + EFI_SUCCESS       (normal)
///   PostResultWarning     + EFI_SUCCESS       (degraded but functional)
///   PostResultError       + EFI_DEVICE_ERROR  (or other error)
///   PostResultSkipped     + EFI_SUCCESS       (intentionally not run)
///   PostResultUnavailable + EFI_UNSUPPORTED   (no hardware/driver)
///   PostResultNotPerformed+ EFI_SUCCESS       (no real check exists)
///
typedef struct {
  WS_POST_STAGE    Stage;
  WS_POST_RESULT   Result;
  EFI_STATUS       StatusCode;
} WS_POST_STAGE_RECORD;

///
/// POST Manager context.
///
/// Obtained via WsPostManagerGetContext(), which copies this structure
/// to the caller's buffer. The caller cannot modify the internal state.
///
typedef struct {
  UINT32                Version;
  BOOLEAN               Initialized;
  UINT32                StageCount;
  WS_POST_STAGE_RECORD  Stages[WS_POST_MAX_STAGES];
  WS_POST_RESULT        OverallResult;
} WS_POST_MANAGER_CONTEXT;

/**
  Initialize the POST Manager and execute the POST sequence.

  Performs one-time initialization: zeroes context, runs all stages
  from the stage table, and records results.

  @retval EFI_SUCCESS          POST initialization completed successfully.
  @retval EFI_ALREADY_STARTED  POST Manager is already initialized.
  @retval EFI_OUT_OF_RESOURCES POST stage count exceeds WS_POST_MAX_STAGES.
**/
EFI_STATUS
EFIAPI
WsPostManagerInitialize (
  VOID
  );

/**
  Reset the POST Manager, returning it to uninitialized state.

  Clears all recorded stage data and the overall result.
  After reset, WsPostManagerInitialize() can be called again
  to re-execute the POST sequence.

  @retval EFI_SUCCESS  POST Manager reset successfully.
**/
EFI_STATUS
EFIAPI
WsPostManagerReset (
  VOID
  );

/**
  Get the current POST Manager context (copy to caller's buffer).

  The internal context is copied via CopyMem(); the caller receives
  an independent snapshot and cannot modify the manager's state.

  @param[out] Context  Pointer to receive the POST manager context.
                       The caller must provide a valid buffer of at least
                       sizeof(WS_POST_MANAGER_CONTEXT) bytes.

  @retval EFI_SUCCESS            Context copied successfully.
  @retval EFI_INVALID_PARAMETER  Context is NULL.
  @retval EFI_NOT_READY          POST manager has not been initialized.
**/
EFI_STATUS
EFIAPI
WsPostManagerGetContext (
  OUT WS_POST_MANAGER_CONTEXT  *Context
  );

/**
  Get a human-readable name for a POST stage.

  @param[in] Stage  The POST stage.

  @retval CONST CHAR16*  Name of the stage, or L"UNKNOWN" if invalid.
**/
CONST CHAR16 *
PostGetStageName (
  IN WS_POST_STAGE  Stage
  );

/**
  Get a human-readable name for a POST result.

  @param[in] Result  The POST result.

  @retval CONST CHAR16*  Name of the result, or L"UNKNOWN" if invalid.
**/
CONST CHAR16 *
PostGetResultName (
  IN WS_POST_RESULT  Result
  );

#endif /* WS_POST_MANAGER_H_ */
