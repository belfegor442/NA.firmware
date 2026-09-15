/** @file
 *  POST Stage Definitions for WS.firmware
 *
 *  Defines the initialization stages executed during POST.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#ifndef WS_POST_STAGE_H_
#define WS_POST_STAGE_H_

///
/// POST Stage identifiers.
///
typedef enum {
  PostStageReset          = 0x00,
  PostStageFirmwareCore   = 0x01,
  PostStagePlatform       = 0x02,
  PostStagePostInit       = 0x03,
  PostStagePostComplete   = 0x04,
  PostStageMax            = 0xFF
} WS_POST_STAGE;

///
/// Human-readable names for POST stages.
///
#define WS_POST_STAGE_NAME_RESET        L"RESET"
#define WS_POST_STAGE_NAME_FIRMWARE_CORE L"FIRMWARE CORE"
#define WS_POST_STAGE_NAME_PLATFORM     L"PLATFORM"
#define WS_POST_STAGE_NAME_POST_INIT    L"POST INITIALIZATION"
#define WS_POST_STAGE_NAME_POST_COMPLETE L"POST COMPLETE"

#endif /* WS_POST_STAGE_H_ */
