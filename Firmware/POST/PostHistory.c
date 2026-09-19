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

EFI_GUID  gWsPostHistoryVarGuid = {
  0xA1B2C3D4, 0xE5F6, 0x7890,
  { 0xAB, 0xCD, 0xEF, 0x12, 0x34, 0x56, 0x78, 0x90 }
};

STATIC WS_POST_HISTORY_LOG  mHistoryLog;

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
    UINT32 StageIndex;

    if (Log->Entries[Index].StageCount > WS_POST_MAX_STAGES) {
      return FALSE;
    }

    for (StageIndex = 0; StageIndex < Log->Entries[Index].StageCount; StageIndex++) {
      if (Log->Entries[Index].Stages[StageIndex].Stage >= PostStageCount ||
          Log->Entries[Index].Stages[StageIndex].Result >= PostResultCount) {
        return FALSE;
      }
    }
  }

  return TRUE;
}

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

  if (!PostHistoryIsValidLog (&mHistoryLog)) {
    ZeroMem (&mHistoryLog, sizeof (mHistoryLog));
    mHistoryLog.Magic   = WS_POST_HISTORY_MAGIC;
    mHistoryLog.Version = WS_POST_HISTORY_VERSION;
  }

  Entry = &mHistoryLog.Entries[mHistoryLog.Head];

  ZeroMem (Entry, sizeof (*Entry));
  PostHistoryFillTimestamp (&Entry->Timestamp);

  Entry->StageCount = (Context->StageCount < WS_POST_MAX_STAGES)
                        ? (UINT8)Context->StageCount
                        : WS_POST_MAX_STAGES;
  CopyMem (
    &Entry->Stages,
    &Context->Stages,
    sizeof (WS_POST_STAGE_RECORD) * Entry->StageCount
    );
  Entry->OverallResult   = Context->OverallResult;
  Entry->TotalDurationUs = Context->TotalDurationUs;

  mHistoryLog.Head = (mHistoryLog.Head + 1) % WS_POST_HISTORY_MAX;
  if (mHistoryLog.Count < WS_POST_HISTORY_MAX) {
    mHistoryLog.Count++;
  }

  return PostHistorySaveToVariable ();
}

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

  if (Status == EFI_NOT_FOUND) {
    ZeroMem (&mHistoryLog, sizeof (mHistoryLog));
    mHistoryLog.Magic   = WS_POST_HISTORY_MAGIC;
    mHistoryLog.Version = WS_POST_HISTORY_VERSION;
    CopyMem (Log, &mHistoryLog, sizeof (mHistoryLog));
    return EFI_NOT_FOUND;
  }

  if (Status == EFI_BUFFER_TOO_SMALL || VarSize != sizeof (WS_POST_HISTORY_LOG)) {
    ZeroMem (&mHistoryLog, sizeof (mHistoryLog));
    mHistoryLog.Magic   = WS_POST_HISTORY_MAGIC;
    mHistoryLog.Version = WS_POST_HISTORY_VERSION;
    CopyMem (Log, &mHistoryLog, sizeof (mHistoryLog));
    return EFI_BAD_BUFFER_SIZE;
  }

  if (EFI_ERROR (Status)) {
    return Status;
  }

  if (!PostHistoryIsValidLog (&mHistoryLog)) {
    ZeroMem (&mHistoryLog, sizeof (mHistoryLog));
    mHistoryLog.Magic   = WS_POST_HISTORY_MAGIC;
    mHistoryLog.Version = WS_POST_HISTORY_VERSION;
    CopyMem (Log, &mHistoryLog, sizeof (mHistoryLog));
    return EFI_COMPROMISED_DATA;
  }

  CopyMem (Log, &mHistoryLog, sizeof (mHistoryLog));
  return EFI_SUCCESS;
}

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

  RealIndex = (mHistoryLog.Head + WS_POST_HISTORY_MAX - 1 - (UINT32)Index) %
              WS_POST_HISTORY_MAX;

  CopyMem (Entry, &mHistoryLog.Entries[RealIndex], sizeof (WS_POST_HISTORY_ENTRY));
  return EFI_SUCCESS;
}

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

EFI_STATUS
EFIAPI
PostHistoryClear (
  VOID
  )
{
  EFI_STATUS  Status;

  ZeroMem (&mHistoryLog, sizeof (mHistoryLog));
  mHistoryLog.Magic   = WS_POST_HISTORY_MAGIC;
  mHistoryLog.Version = WS_POST_HISTORY_VERSION;

  if (gRT == NULL || gRT->SetVariable == NULL) {
    return EFI_NOT_READY;
  }

  Status = gRT->SetVariable (
              WS_POST_HISTORY_VAR_NAME,
              &gWsPostHistoryVarGuid,
              0,
              0,
              NULL
              );

  if (Status == EFI_NOT_FOUND) {
    return EFI_SUCCESS;
  }

  return Status;
}
