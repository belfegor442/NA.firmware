/** @file
 *  POST Stage Executor Declarations
 *
 *  Declares the executor functions for each POST stage.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#ifndef WS_POST_STAGES_H_
#define WS_POST_STAGES_H_

#include <Uefi.h>
#include "WsPostManager.h"
#include "PostDisplay.h"

EFI_STATUS
EFIAPI
PostExecEntry (
  OUT WS_POST_STAGE_RECORD *Record
  );

EFI_STATUS
EFIAPI
PostExecFirmware (
  OUT WS_POST_STAGE_RECORD *Record
  );

EFI_STATUS
EFIAPI
PostExecCpu (
  OUT WS_POST_STAGE_RECORD *Record
  );

EFI_STATUS
EFIAPI
PostExecMemory (
  OUT WS_POST_STAGE_RECORD *Record
  );

EFI_STATUS
EFIAPI
PostExecPlatform (
  OUT WS_POST_STAGE_RECORD *Record
  );

EFI_STATUS
EFIAPI
PostExecPci (
  OUT WS_POST_STAGE_RECORD *Record
  );

EFI_STATUS
EFIAPI
PostExecStorage (
  OUT WS_POST_STAGE_RECORD *Record
  );

EFI_STATUS
EFIAPI
PostExecDisplay (
  OUT WS_POST_STAGE_RECORD *Record
  );

EFI_STATUS
EFIAPI
PostExecInput (
  OUT WS_POST_STAGE_RECORD *Record
  );

EFI_STATUS
EFIAPI
PostExecUsb (
  OUT WS_POST_STAGE_RECORD *Record
  );

EFI_STATUS
EFIAPI
PostExecNetwork (
  OUT WS_POST_STAGE_RECORD *Record
  );

EFI_STATUS
EFIAPI
PostExecBoot (
  OUT WS_POST_STAGE_RECORD *Record
  );

EFI_STATUS
EFIAPI
PostExecComplete (
  OUT WS_POST_STAGE_RECORD *Record
  );

#endif /* WS_POST_STAGES_H_ */
