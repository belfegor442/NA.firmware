/** @file
 *  POST Stage Definitions for WS.firmware
 *
 *  Defines the initialization stages executed during POST.
 *  Each stage has a unique ID, name, POST code, and category.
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
  PostStageEntry      = 0x00,  ///< POST ENTRY - initialization marker.
  PostStageFirmware   = 0x01,  ///< FIRMWARE - UEFI environment validation.
  PostStageCpu        = 0x02,  ///< CPU - processor detection and validation.
  PostStageMemory     = 0x03,  ///< MEMORY - memory map inspection.
  PostStagePlatform   = 0x04,  ///< PLATFORM - SMBIOS/ACPI/platform data.
  PostStagePci        = 0x05,  ///< PCI - PCI bus enumeration.
  PostStageStorage    = 0x06,  ///< STORAGE - block I/O device detection.
  PostStageDisplay    = 0x07,  ///< DISPLAY - graphics output detection.
  PostStageInput      = 0x08,  ///< INPUT - keyboard/mouse detection.
  PostStageUsb        = 0x09,  ///< USB - USB host controller and device enumeration.
  PostStageNetwork    = 0x0A,  ///< NETWORK - NIC detection and configuration.
  PostStageBoot       = 0x0B,  ///< BOOT - boot option inspection.
  PostStageComplete   = 0x0C,  ///< POST COMPLETE - summary and finalization.
  PostStageCount      = 0x0D,  ///< Number of valid stages (sentinel).
  PostStageInvalid    = 0xFF   ///< Invalid/uninitialized stage.
} WS_POST_STAGE;

///
/// POST Codes for each stage.
/// Used for diagnostic output, history logging, and firmware POST code display.
///
#define WS_POST_CODE_ENTRY      0x10
#define WS_POST_CODE_FIRMWARE   0x20
#define WS_POST_CODE_CPU        0x30
#define WS_POST_CODE_MEMORY     0x40
#define WS_POST_CODE_PLATFORM   0x50
#define WS_POST_CODE_PCI        0x60
#define WS_POST_CODE_STORAGE    0x70
#define WS_POST_CODE_DISPLAY    0x80
#define WS_POST_CODE_INPUT      0x90
#define WS_POST_CODE_USB        0x91
#define WS_POST_CODE_NETWORK    0x92
#define WS_POST_CODE_BOOT       0xA0
#define WS_POST_CODE_COMPLETE   0xFF

///
/// Stage subsystem categories for grouping.
///
typedef enum {
  PostCategorySystem     = 0,  ///< System-level checks (Entry, Firmware, Complete).
  PostCategoryProcessor  = 1,  ///< Processor-related (CPU).
  PostCategoryMemory     = 2,  ///< Memory-related (Memory).
  PostCategoryPlatform   = 3,  ///< Platform-related (Platform, SMBIOS, ACPI).
  PostCategoryBus        = 4,  ///< Bus enumeration (PCI).
  PostCategoryStorage    = 5,  ///< Storage devices.
  PostCategoryDisplay    = 6,  ///< Display/graphics.
  PostCategoryInput      = 7,  ///< Input devices.
  PostCategoryUsb        = 8,  ///< USB devices.
  PostCategoryNetwork    = 9,  ///< Network interfaces.
  PostCategoryBoot       = 10, ///< Boot configuration.
  PostCategoryCount      = 11  ///< Sentinel.
} WS_POST_STAGE_CATEGORY;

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
#define WS_POST_STAGE_NAME_USB        L"USB"
#define WS_POST_STAGE_NAME_NETWORK    L"NETWORK"
#define WS_POST_STAGE_NAME_BOOT       L"BOOT"
#define WS_POST_STAGE_NAME_COMPLETE   L"POST COMPLETE"

///
/// Human-readable descriptions for POST stages.
///
#define WS_POST_STAGE_DESC_ENTRY      L"POST initialization marker"
#define WS_POST_STAGE_DESC_FIRMWARE   L"UEFI environment validation"
#define WS_POST_STAGE_DESC_CPU        L"Processor detection and validation"
#define WS_POST_STAGE_DESC_MEMORY     L"Memory map validation and scratch RAM test"
#define WS_POST_STAGE_DESC_PLATFORM   L"SMBIOS/ACPI platform data"
#define WS_POST_STAGE_DESC_PCI        L"PCI bus enumeration"
#define WS_POST_STAGE_DESC_STORAGE    L"Block I/O device detection"
#define WS_POST_STAGE_DESC_DISPLAY    L"Graphics output detection"
#define WS_POST_STAGE_DESC_INPUT      L"Input device detection"
#define WS_POST_STAGE_DESC_USB        L"USB host controller and device enumeration"
#define WS_POST_STAGE_DESC_NETWORK    L"NIC detection and configuration"
#define WS_POST_STAGE_DESC_BOOT       L"Boot option inspection"
#define WS_POST_STAGE_DESC_COMPLETE   L"POST summary and finalization"

///
/// Human-readable category names.
///
#define WS_POST_CATEGORY_NAME_SYSTEM     L"System"
#define WS_POST_CATEGORY_NAME_PROCESSOR  L"Processor"
#define WS_POST_CATEGORY_NAME_MEMORY     L"Memory"
#define WS_POST_CATEGORY_NAME_PLATFORM   L"Platform"
#define WS_POST_CATEGORY_NAME_BUS        L"Bus"
#define WS_POST_CATEGORY_NAME_STORAGE    L"Storage"
#define WS_POST_CATEGORY_NAME_DISPLAY    L"Display"
#define WS_POST_CATEGORY_NAME_INPUT      L"Input"
#define WS_POST_CATEGORY_NAME_USB        L"USB"
#define WS_POST_CATEGORY_NAME_NETWORK    L"Network"
#define WS_POST_CATEGORY_NAME_BOOT       L"Boot"

#endif /* WS_POST_STAGE_H_ */