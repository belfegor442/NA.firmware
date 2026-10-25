/** @file
 *  POST History Log Header
 *
 *  Provides a circular buffer of POST run records with optional UEFI NV
 *  variable persistence. Enables diagnostics and boot policy to inspect
 *  previous POST runs across reboots when persistence is explicitly enabled.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#ifndef WS_POST_HISTORY_H_
#define WS_POST_HISTORY_H_

#include <Uefi.h>

#include "WsPostManager.h"

#define WS_POST_HISTORY_MAGIC    0x504F5354  // "POST"
#define WS_POST_HISTORY_VERSION  0x00000101  // 1.0

///
/// Four entries keep the NV variable payload within the expected
/// OVMF variable-store size limit.
///
#define WS_POST_HISTORY_MAX  4

///
/// NV variable name and GUID for persistence.
///
#define WS_POST_HISTORY_VAR_NAME  L"WS_POST_History"

extern EFI_GUID gWsPostHistoryVarGuid;

///
/// Timestamp for a history entry.
///
#pragma pack(1)
typedef struct {
  UINT16 Year;
  UINT8  Month;
  UINT8  Day;
  UINT8  Hour;
  UINT8  Minute;
  UINT8  Second;
} WS_POST_TIMESTAMP;
#pragma pack()

///
/// Single POST run history entry.
///
#pragma pack(1)
typedef struct {
  WS_POST_TIMESTAMP     Timestamp;
  WS_POST_RESULT        OverallResult;
  UINT64                TotalDurationUs;
  UINT8                 StageCount;
  WS_POST_STAGE_RECORD  Stages[WS_POST_MAX_STAGES];
} WS_POST_HISTORY_ENTRY;
#pragma pack()

///
/// Full history log stored in an NV variable.
///
#pragma pack(1)
typedef struct {
  UINT32                 Magic;
  UINT32                 Version;
  UINT32                 Head;
  UINT32                 Count;
  WS_POST_HISTORY_ENTRY  Entries[WS_POST_HISTORY_MAX];
} WS_POST_HISTORY_LOG;
#pragma pack()

/**
  Save the current POST context to the history log (in-memory + NV variable).

  @param[in] Context  The POST manager context to save.

  @retval EFI_SUCCESS            History saved successfully.
  @retval EFI_INVALID_PARAMETER  Context is NULL or contains invalid data.
  @retval EFI_NOT_READY          Runtime services are unavailable.
  @retval EFI_DEVICE_ERROR       NV variable write failed.
**/
EFI_STATUS
EFIAPI
PostHistorySave (
  IN WS_POST_MANAGER_CONTEXT *Context
  );

/**
  Load the history log from the NV variable into memory.

  @param[out] Log  Pointer to receive the history log.

  @retval EFI_SUCCESS            History loaded successfully.
  @retval EFI_INVALID_PARAMETER  Log is NULL.
  @retval EFI_NOT_FOUND          No history variable exists yet.
  @retval EFI_BAD_BUFFER_SIZE    Variable size is invalid.
  @retval EFI_COMPROMISED_DATA   Variable contents failed validation.
  @retval EFI_NOT_READY          Runtime services are unavailable.
**/
EFI_STATUS
EFIAPI
PostHistoryLoad (
  OUT WS_POST_HISTORY_LOG *Log
  );

/**
  Get a specific history entry by index.

  @param[in]  Index  Entry index (0 = most recent).
  @param[out] Entry  Pointer to receive the entry.

  @retval EFI_SUCCESS            Entry retrieved.
  @retval EFI_INVALID_PARAMETER  Entry is NULL or Index out of range.
  @retval EFI_NOT_FOUND          No history available.
**/
EFI_STATUS
EFIAPI
PostHistoryGetEntry (
  IN  UINTN                 Index,
  OUT WS_POST_HISTORY_ENTRY *Entry
  );

/**
  Get the number of history entries available.

  @param[out] Count  Pointer to receive the count.

  @retval EFI_SUCCESS            Count retrieved.
  @retval EFI_INVALID_PARAMETER  Count is NULL.
  @retval EFI_NOT_FOUND          No history available.
**/
EFI_STATUS
EFIAPI
PostHistoryGetCount (
  OUT UINT32 *Count
  );

/**
  Clear all history entries and delete the NV variable.

  @retval EFI_SUCCESS       History cleared.
  @retval EFI_NOT_READY     Runtime services are unavailable.
  @retval EFI_DEVICE_ERROR  NV variable deletion failed.
**/
EFI_STATUS
EFIAPI
PostHistoryClear (
  VOID
  );

#endif /* WS_POST_HISTORY_H_ */