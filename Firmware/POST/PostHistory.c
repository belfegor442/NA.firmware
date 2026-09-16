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
  Validate the structural fields of a loaded history log.

  This protects all later circular-buffer indexing from malformed or
  partially corrupted NVRAM contents.
**/
STATIC
BOOLEAN
PostHistoryIsValidLog (
  IN CONST WS_POST_HISTORY_LOG *Log
  )
{
  UINT32  Index;

  if (Log == NULL || Log->Magic != WS_POST_HISTORY_MAGIC ||
      Log->Version != WS_POST_HISTORY_VERSION ||
      Log->Head >= WS_POST_HISTORY_MAX ||
      Log->Count > WS_POST_HISTORY_MAX) {
    return FALSE;
  }

  for (Index = 0; Index < Log->Count; Index++) {
    if (Log->Entries[Index].StageCount > WS_POST_MAX_STAGES) {
      return FALSE;
    }
  }

  return TRUE;
}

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

  if (Ts == NULL) {
    return;
  }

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
  if (gRT == NULL || gRT->SetVariable == NULL) {
    return EFI_NOT_READY;
  }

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
  // Validate log integrity. If the current in-memory state is corrupt,
  // reset it before using Head as a circular-buffer index.
  //
  if (!PostHistoryIsValidLog (&mHistoryLog)) {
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
  // Persist to NV variable. The in-memory record remains valid even if
  // firmware does not expose Runtime Services here.
  //
  return PostHistorySaveToVariable ();
}

/**
  Load the history log from the NV variable into memory.

  @param[out] Log  Pointer to receive the history log.

  @retval EFI_SUCCESS           History loaded successfully.
  @retval EFI_INVALID_PARAMETER Log is NULL.
  @retval EFI_NOT_FOUND         No valid history variable exists.
  @retval EFI_NOT_READY         Runtime Services are unavailable.
  @retval EFI_BAD_BUFFER_SIZE   Stored variable has an unexpected size.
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

  if (gRT == NULL || gRT->GetVariable == NULL) {
    return EFI_NOT_READY;
  }

  VarSize = sizeof (WS_POST_HISTORY_LOG);
  Status = gRT->GetVariable (
                  WS_POST_HISTORY_VAR_NAME,
                  &gWsPostHistoryVarGuid,
                  NULL,
                  &VarSize,
                  &mHistoryLog
                  );

  if (Status == EFI_BUFFER_TOO_SMALL || VarSize != sizeof (WS_POST_HISTORY_LOG)) {
    ZeroMem (&mHistoryLog, sizeof (mHistoryLog));
    mHistoryLog.Magic   = WS_POST_HISTORY_MAGIC;
    mHistoryLog.Version = WS_POST_HISTORY_VERSION;
    CopyMem (Log, &mHistoryLog, sizeof (mHistoryLog));
    return EFI_BAD_BUFFER_SIZE;
  }

  if (EFI_ERROR (Status) || !PostHistoryIsValidLog (&mHistoryLog)) {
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

  if (!PostHistoryIsValidLog (&mHistoryLog) || mHistoryLog.Count == 0) {
    return EFI_NOT_FOUND;
  }

  if (Index >= mHistoryLog.Count) {
    return EFI_INVALID_PARAMETER;
  }

  //
  // Head points to the next write position. Walk backwards from Head - 1
  // while preserving unsigned arithmetic and the circular-buffer boundary.
  //
  RealIndex = (mHistoryLog.Head + WS_POST_HISTORY_MAX - 1 - (UINT32)Index) %
              WS_POST_HISTORY_MAX;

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

  if (!PostHistoryIsValidLog (&mHistoryLog)) {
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

  if (gRT != NULL && gRT->SetVariable != NULL) {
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
