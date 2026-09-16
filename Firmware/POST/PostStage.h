/** @file
 *  POST Stage Definitions for WS.firmware
 *
 *  Defines the initialization stages executed during POST.
 *  Stages are numbered to correspond with their display order.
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
/// Each stage corresponds to a specific hardware or software check.
/// Stage numbers match their display order in the POST output.
///
typedef enum {
  PostStageEntry      = 0x00,  ///< POST ENTRY - initialization marker.
  PostStageFirmware   = 0x01,  ///< FIRMWARE - UEFI environment validation.
  PostStageCpu        = 0x02,  ///< CPU - processor detection and validation.
  PostStageMemory     = 0x03,  ///< MEMORY - memory map inspection.
  PostStagePlatform   = 0x04,  ///< PLATFORM - SMBIOS/ACPI/platform data.
  PostStagePci        = 0x05,  ///< PCI - PCI bus enumeration.
  PostStageStorage    = 0x06,  ///< STORAGE - block I/O device detection.
  PostStageDisplay    = 0x07,  ///< DISPLAY - graphics output detection.
  PostStageInput      = 0x08,  ///< INPUT - keyboard/mouse detection.
  PostStageBoot       = 0x09,  ///< BOOT - boot option inspection.
  PostStageComplete   = 0x0A,  ///< POST COMPLETE - summary and finalization.
  PostStageCount      = 0x0B,  ///< Number of valid stages (sentinel).
  PostStageInvalid    = 0xFF   ///< Invalid/uninitialized stage.
} WS_POST_STAGE;

///
/// Human-readable names for POST stages.
///
#define WS_POST_STAGE_NAME_ENTRY      L"POST ENTRY"
#define WS_POST_STAGE_NAME_FIRMWARE   L"FIRMWARE"
#define WS_POST_STAGE_NAME_CPU        L"CPU"
#define WS_POST_STAGE_NAME_MEMORY     L"MEMORY"
#define WS_POST_STAGE_NAME_PLATFORM   L"PLATFORM"
#define WS_POST_STAGE_NAME_PCI        L"PCI"
#define WS_POST_STAGE_NAME_STORAGE    L"STORAGE"
#define WS_POST_STAGE_NAME_DISPLAY    L"DISPLAY"
#define WS_POST_STAGE_NAME_INPUT      L"INPUT"
#define WS_POST_STAGE_NAME_BOOT       L"BOOT"
#define WS_POST_STAGE_NAME_COMPLETE   L"POST COMPLETE"
#define WS_POST_STAGE_NAME_COUNT      L"COUNT"

#endif /* WS_POST_STAGE_H_ */
