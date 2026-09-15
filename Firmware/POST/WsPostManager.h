/** @file
 *  POST Manager Header for WS.firmware
 *
 *  Provides POST initialization and status reporting for the firmware.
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
///
#define WS_POST_MAX_STAGES  16

///
/// Individual POST stage record.
///
typedef struct {
  WS_POST_STAGE    Stage;
  WS_POST_RESULT   Result;
  EFI_STATUS       StatusCode;
} WS_POST_STAGE_RECORD;

///
/// POST Manager context.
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

  @retval EFI_SUCCESS            POST initialization completed successfully.
  @retval EFI_OUT_OF_RESOURCES   POST stage count exceeds maximum.
**/
EFI_STATUS
EFIAPI
WsPostManagerInitialize (
  VOID
  );

/**
  Get the current POST Manager context (copy to caller's buffer).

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

  @retval CONST CHAR16*  Name of the stage.
**/
CONST CHAR16 *
PostGetStageName (
  IN WS_POST_STAGE  Stage
  );

/**
  Get a human-readable name for a POST result.

  @param[in] Result  The POST result.

  @retval CONST CHAR16*  Name of the result.
**/
CONST CHAR16 *
PostGetResultName (
  IN WS_POST_RESULT  Result
  );

#endif /* WS_POST_MANAGER_H_ */
