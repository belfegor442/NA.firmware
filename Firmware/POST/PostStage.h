/** @file
 *  POST Stage Definitions for WS.firmware
 *
 *  Defines the initialization stages executed during POST.
 *  This is a DXE-phase POST framework; it does not perform SEC/PEI
 *  hardware initialization.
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
/// PostStageReset (0x00) is a logical stage marker for tracking reset events
/// in the stage history. It is not executed as part of the normal POST
/// sequence and is reserved for future use (e.g., reset-reason logging).
///
typedef enum {
  PostStageReset          = 0x00,  ///< Logical marker for reset events (not executed).
  PostStageFirmwareCore   = 0x01,  ///< Firmware core initialization.
  PostStagePlatform       = 0x02,  ///< Platform-specific initialization.
  PostStagePostInit       = 0x03,  ///< POST initialization tasks.
  PostStagePostComplete   = 0x04,  ///< POST finalization tasks.
  PostStageCount          = 0x05,  ///< Number of valid stage values (sentinel).
  PostStageInvalid        = 0xFF   ///< Invalid/uninitialized stage.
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
