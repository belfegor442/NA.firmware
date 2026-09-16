/** @file
 *  POST History Log Implementation
 *
 *  Maintains a circular buffer of POST run records and persists them
 *  across reboots via a UEFI NV variable.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/PrintLib.h>
#include <Guid/GlobalVariable.h>

#include "PostHistory.h"
#include "WsPostManager.h"

///
/// NV variable GUID for POST history persistence.
///
EFI_GUID  gWsPostHistoryVarGuid = {
  0xA1B2C3D4, 0xE5F6, 0x7890,
  { 0xAB, 0xCD, 0xEF, 0x12, 0x34, 0x56, 0x78, 0x90 }
};

///
/// In-memory history log.
///
STATIC WS_POST_HISTORY_LOG  mHistoryLog;

/**
  Get the current RTC time and fill a timestamp structure.

  @param[out] Ts  Timestamp to fill.
**/
STATIC
VOID
PostHistoryFillTimestamp (
  OUT WS_POST_TIMESTAMP *Ts
  )
{
  EFI_TIME  Time;

  if (gRT == NULL) {
    ZeroMem (Ts, sizeof (*Ts));
    return;
  }

  if (EFI_ERROR (gRT->GetTime (&Time, NULL))) {
    ZeroMem (Ts, sizeof (*Ts));
    return;
  }

  Ts->Year   = Time.Year;
  Ts->Month  = Time.Month;
  Ts->Day    = Time.Day;
  Ts->Hour   = Time.Hour;
  Ts->Minute = Time.Minute;
  Ts->Second = Time.Second;
}

/**
  Save the in-memory history log to the NV variable.
**/
STATIC
EFI_STATUS
PostHistorySaveToVariable (
  VOID
  )
{
  return gRT->SetVariable (
               WS_POST_HISTORY_VAR_NAME,
               &gWsPostHistoryVarGuid,
               EFI_VARIABLE_NON_VOLATILE | EFI_VARIABLE_BOOTSERVICE_ACCESS,
               sizeof (WS_POST_HISTORY_LOG),
               &mHistoryLog
               );
}

/**
  Save the current POST context to the history log (in-memory + NV variable).

  @param[in] Context  The POST manager context to save.

  @retval EFI_SUCCESS            History saved successfully.
  @retval EFI_INVALID_PARAMETER  Context is NULL.
  @retval EFI_OUT_OF_RESOURCES   Failed to set NV variable.
**/
EFI_STATUS
EFIAPI
PostHistorySave (
  IN WS_POST_MANAGER_CONTEXT *Context
  )
{
  WS_POST_HISTORY_ENTRY  *Entry;

  if (Context == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  //
  // Validate log integrity.
  //
  if (mHistoryLog.Magic != WS_POST_HISTORY_MAGIC) {
    ZeroMem (&mHistoryLog, sizeof (mHistoryLog));
    mHistoryLog.Magic   = WS_POST_HISTORY_MAGIC;
    mHistoryLog.Version = WS_POST_HISTORY_VERSION;
  }

  //
  // Write to the next slot in the circular buffer.
  //
  Entry = &mHistoryLog.Entries[mHistoryLog.Head];

  ZeroMem (Entry, sizeof (*Entry));
  PostHistoryFillTimestamp (&Entry->Timestamp);

  //
  // Clamp StageCount to fit in history entry and WS_POST_MAX_STAGES.
  //
  Entry->StageCount = (Context->StageCount < WS_POST_MAX_STAGES)
                        ? (UINT8)Context->StageCount
                        : WS_POST_MAX_STAGES;
  CopyMem (
    &Entry->Stages,
    &Context->Stages,
    sizeof (WS_POST_STAGE_RECORD) * Entry->StageCount
    );
  Entry->OverallResult   = Context->OverallResult;
  Entry->TotalDurationUs = (UINT32)Context->TotalDurationUs;

  mHistoryLog.Head = (mHistoryLog.Head + 1) % WS_POST_HISTORY_MAX;
  if (mHistoryLog.Count < WS_POST_HISTORY_MAX) {
    mHistoryLog.Count++;
  }

  //
  // Persist to NV variable.
  //
  return PostHistorySaveToVariable ();
}

/**
  Load the history log from the NV variable into memory.

  @param[out] Log  Pointer to receive the history log.

  @retval EFI_SUCCESS          History loaded successfully.
  @retval EFI_INVALID_PARAMETER  Log is NULL.
  @retval EFI_NOT_FOUND        No history variable exists yet.
  @retval EFI_OUT_OF_RESOURCES  Variable too large.
**/
EFI_STATUS
EFIAPI
PostHistoryLoad (
  OUT WS_POST_HISTORY_LOG *Log
  )
{
  EFI_STATUS  Status;
  UINTN       VarSize;

  if (Log == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (gRT == NULL) {
    return EFI_NOT_STARTED;
  }

  VarSize = sizeof (WS_POST_HISTORY_LOG);
  Status = gRT->GetVariable (
                  WS_POST_HISTORY_VAR_NAME,
                  &gWsPostHistoryVarGuid,
                  NULL,
                  &VarSize,
                  &mHistoryLog
                  );

  if (EFI_ERROR (Status)) {
    ZeroMem (&mHistoryLog, sizeof (mHistoryLog));
    mHistoryLog.Magic   = WS_POST_HISTORY_MAGIC;
    mHistoryLog.Version = WS_POST_HISTORY_VERSION;
    CopyMem (Log, &mHistoryLog, sizeof (mHistoryLog));
    return EFI_NOT_FOUND;
  }

  //
  // Validate loaded data.
  //
  if (mHistoryLog.Magic != WS_POST_HISTORY_MAGIC) {
    ZeroMem (&mHistoryLog, sizeof (mHistoryLog));
    mHistoryLog.Magic   = WS_POST_HISTORY_MAGIC;
    mHistoryLog.Version = WS_POST_HISTORY_VERSION;
    CopyMem (Log, &mHistoryLog, sizeof (mHistoryLog));
    return EFI_NOT_FOUND;
  }

  CopyMem (Log, &mHistoryLog, sizeof (mHistoryLog));
  return EFI_SUCCESS;
}

/**
  Get a specific history entry by index.

  Index 0 = most recent, Index 1 = second most recent, etc.

  @param[in]  Index   Entry index (0 = most recent).
  @param[out] Entry   Pointer to receive the entry.

  @retval EFI_SUCCESS            Entry retrieved.
  @retval EFI_INVALID_PARAMETER  Entry is NULL or Index out of range.
  @retval EFI_NOT_FOUND          No history available.
**/
EFI_STATUS
EFIAPI
PostHistoryGetEntry (
  IN  UINTN                   Index,
  OUT WS_POST_HISTORY_ENTRY   *Entry
  )
{
  UINT32  RealIndex;

  if (Entry == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (mHistoryLog.Magic != WS_POST_HISTORY_MAGIC || mHistoryLog.Count == 0) {
    return EFI_NOT_FOUND;
  }

  if (Index >= mHistoryLog.Count) {
    return EFI_INVALID_PARAMETER;
  }

  //
  // Convert logical index (0 = most recent) to circular buffer index.
  //
  if (mHistoryLog.Count < WS_POST_HISTORY_MAX) {
    //
    // Buffer not full yet: entries are at 0..Count-1, most recent is at Head-1.
    //
    RealIndex = (UINT32)((mHistoryLog.Head - 1 - Index + WS_POST_HISTORY_MAX) %
                          WS_POST_HISTORY_MAX);
  } else {
    //
    // Buffer full: Head points to next write, so most recent is at Head-1.
    //
    RealIndex = (UINT32)((mHistoryLog.Head - 1 - Index + WS_POST_HISTORY_MAX) %
                          WS_POST_HISTORY_MAX);
  }

  CopyMem (Entry, &mHistoryLog.Entries[RealIndex], sizeof (WS_POST_HISTORY_ENTRY));
  return EFI_SUCCESS;
}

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
  )
{
  if (Count == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (mHistoryLog.Magic != WS_POST_HISTORY_MAGIC) {
    *Count = 0;
    return EFI_NOT_FOUND;
  }

  *Count = mHistoryLog.Count;
  return EFI_SUCCESS;
}

/**
  Clear all history entries and delete the NV variable.

  @retval EFI_SUCCESS  History cleared.
**/
EFI_STATUS
EFIAPI
PostHistoryClear (
  VOID
  )
{
  ZeroMem (&mHistoryLog, sizeof (mHistoryLog));
  mHistoryLog.Magic   = WS_POST_HISTORY_MAGIC;
  mHistoryLog.Version = WS_POST_HISTORY_VERSION;

  if (gRT != NULL) {
    gRT->SetVariable (
           WS_POST_HISTORY_VAR_NAME,
           &gWsPostHistoryVarGuid,
           EFI_VARIABLE_NON_VOLATILE | EFI_VARIABLE_BOOTSERVICE_ACCESS,
           0,
           NULL
           );
  }

  return EFI_SUCCESS;
}
