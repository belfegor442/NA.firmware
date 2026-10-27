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
#include "PostPersistence.h"
#include "WsPostManager.h"

EFI_GUID gWsPostHistoryVarGuid = {
  0xA1B2C3D4, 0xE5F6, 0x7890,
  { 0xAB, 0xCD, 0xEF, 0x12, 0x34, 0x56, 0x78, 0x90 }
};

STATIC WS_POST_HISTORY_LOG mHistoryLog;
STATIC BOOLEAN            mHistoryLoaded;

STATIC
BOOLEAN
PostHistoryTextIsTerminated (
  IN CONST CHAR16 *Text,
  IN UINTN         Capacity
  )
{
  UINTN Index;

  if (Text == NULL) {
    return FALSE;
  }

  for (Index = 0; Index < Capacity; Index++) {
    if (Text[Index] == L'\0') {
      return TRUE;
    }
  }

  return FALSE;
}

STATIC
BOOLEAN
PostHistoryIsValidStageRecord (
  IN CONST WS_POST_STAGE_RECORD *Record
  )
{
  if (Record == NULL ||
      (UINTN)Record->Stage >= PostStageCount ||
      (UINTN)Record->Result >= PostResultCount ||
      (UINTN)Record->Category >= PostCategoryCount ||
      !PostHistoryTextIsTerminated (
         Record->Detail,
         ARRAY_SIZE (Record->Detail)
         ))
  {
    return FALSE;
  }

  return TRUE;
}

STATIC
BOOLEAN
PostHistoryIsValidLog (
  IN CONST WS_POST_HISTORY_LOG *Log
  )
{
  UINT32 Index;

  if (Log == NULL ||
      Log->Magic != WS_POST_HISTORY_MAGIC ||
      Log->Version != WS_POST_HISTORY_VERSION ||
      Log->Head >= WS_POST_HISTORY_MAX ||
      Log->Count > WS_POST_HISTORY_MAX)
  {
    return FALSE;
  }

  for (Index = 0; Index < Log->Count; Index++) {
    UINT32 StageIndex;

    if (Log->Entries[Index].StageCount > WS_POST_MAX_STAGES ||
        (UINTN)Log->Entries[Index].OverallResult >= PostResultCount)
    {
      return FALSE;
    }

    for (StageIndex = 0;
         StageIndex < Log->Entries[Index].StageCount;
         StageIndex++)
    {
      if (!PostHistoryIsValidStageRecord (
             &Log->Entries[Index].Stages[StageIndex]
             ))
      {
        return FALSE;
      }
    }
  }

  return TRUE;
}

STATIC
VOID
PostHistoryInitializeLog (
  OUT WS_POST_HISTORY_LOG *Log
  )
{
  if (Log == NULL) {
    return;
  }

  ZeroMem (Log, sizeof (*Log));
  Log->Magic   = WS_POST_HISTORY_MAGIC;
  Log->Version = WS_POST_HISTORY_VERSION;
}

STATIC
VOID
PostHistoryFillTimestamp (
  OUT WS_POST_TIMESTAMP *Ts
  )
{
  EFI_TIME Time;

  if (Ts == NULL) {
    return;
  }

  ZeroMem (Ts, sizeof (*Ts));

  if (gRT == NULL || gRT->GetTime == NULL) {
    return;
  }

  if (EFI_ERROR (gRT->GetTime (&Time, NULL))) {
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
  IN CONST WS_POST_HISTORY_LOG *Log
  )
{
  if (Log == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (gRT == NULL || gRT->SetVariable == NULL) {
    return EFI_NOT_READY;
  }

  return gRT->SetVariable (
                WS_POST_HISTORY_VAR_NAME,
                &gWsPostHistoryVarGuid,
                EFI_VARIABLE_NON_VOLATILE |
                EFI_VARIABLE_BOOTSERVICE_ACCESS,
                sizeof (*Log),
                (VOID *)Log
                );
}

EFI_STATUS
EFIAPI
PostHistorySave (
  IN WS_POST_MANAGER_CONTEXT *Context
  )
{
  WS_POST_HISTORY_LOG *UpdatedLog;
  WS_POST_HISTORY_ENTRY *Entry;
  UINT32 StageIndex;
  UINTN StageCount;
  EFI_STATUS Status;

  if (Context == NULL ||
      Context->StageCount > WS_POST_MAX_STAGES ||
      (UINTN)Context->OverallResult >= PostResultCount)
  {
    return EFI_INVALID_PARAMETER;
  }

  if (!PostPersistenceIsEnabled ()) {
    return EFI_WRITE_PROTECTED;
  }

  if (!mHistoryLoaded) {
    Status = PostHistoryLoad (&mHistoryLog);
    if (EFI_ERROR (Status) &&
        (Status != EFI_NOT_FOUND) &&
        (Status != EFI_BAD_BUFFER_SIZE) &&
        (Status != EFI_COMPROMISED_DATA)) {
      return Status;
    }
  }

  for (StageIndex = 0; StageIndex < Context->StageCount; StageIndex++) {
    if (!PostHistoryIsValidStageRecord (&Context->Stages[StageIndex])) {
      return EFI_INVALID_PARAMETER;
    }
  }

  if (gBS == NULL || gBS->AllocatePool == NULL || gBS->FreePool == NULL) {
    return EFI_NOT_READY;
  }

  UpdatedLog = NULL;
  Status = gBS->AllocatePool (
                  EfiBootServicesData,
                  sizeof (*UpdatedLog),
                  (VOID **)&UpdatedLog
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if (PostHistoryIsValidLog (&mHistoryLog)) {
    CopyMem (UpdatedLog, &mHistoryLog, sizeof (*UpdatedLog));
  } else {
    PostHistoryInitializeLog (UpdatedLog);
  }

  Entry = &UpdatedLog->Entries[UpdatedLog->Head];
  ZeroMem (Entry, sizeof (*Entry));

  PostHistoryFillTimestamp (&Entry->Timestamp);

  StageCount = Context->StageCount;
  if (StageCount > WS_POST_MAX_STAGES) {
    StageCount = WS_POST_MAX_STAGES;
  }

  Entry->StageCount = (UINT8)StageCount;

  if (StageCount > 0) {
    CopyMem (
      Entry->Stages,
      Context->Stages,
      sizeof (WS_POST_STAGE_RECORD) * StageCount
      );
  }

  Entry->OverallResult   = Context->OverallResult;
  Entry->TotalDurationUs = Context->TotalDurationUs;

  UpdatedLog->Head = (UpdatedLog->Head + 1) % WS_POST_HISTORY_MAX;

  if (UpdatedLog->Count < WS_POST_HISTORY_MAX) {
    UpdatedLog->Count++;
  }

  Status = PostHistorySaveToVariable (UpdatedLog);
  if (!EFI_ERROR (Status)) {
    CopyMem (&mHistoryLog, UpdatedLog, sizeof (mHistoryLog));
    mHistoryLoaded = TRUE;
  }

  gBS->FreePool (UpdatedLog);
  return Status;
}

EFI_STATUS
EFIAPI
PostHistoryLoad (
  OUT WS_POST_HISTORY_LOG *Log
  )
{
  EFI_STATUS Status;
  UINTN VarSize;

  if (Log == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (gRT == NULL || gRT->GetVariable == NULL) {
    return EFI_NOT_READY;
  }

  ZeroMem (Log, sizeof (*Log));

  VarSize = sizeof (WS_POST_HISTORY_LOG);

  Status = gRT->GetVariable (
                  WS_POST_HISTORY_VAR_NAME,
                  &gWsPostHistoryVarGuid,
                  NULL,
                  &VarSize,
                  &mHistoryLog
                  );

  if (Status == EFI_NOT_FOUND) {
    PostHistoryInitializeLog (&mHistoryLog);
    mHistoryLoaded = TRUE;
    CopyMem (Log, &mHistoryLog, sizeof (*Log));
    return EFI_NOT_FOUND;
  }

  if (Status == EFI_BUFFER_TOO_SMALL ||
      (!EFI_ERROR (Status) && VarSize != sizeof (WS_POST_HISTORY_LOG)))
  {
    PostHistoryInitializeLog (&mHistoryLog);
    mHistoryLoaded = TRUE;
    CopyMem (Log, &mHistoryLog, sizeof (*Log));
    return EFI_BAD_BUFFER_SIZE;
  }

  if (EFI_ERROR (Status)) {
    return Status;
  }

  if (!PostHistoryIsValidLog (&mHistoryLog)) {
    PostHistoryInitializeLog (&mHistoryLog);
    mHistoryLoaded = TRUE;
    CopyMem (Log, &mHistoryLog, sizeof (*Log));
    return EFI_COMPROMISED_DATA;
  }

  mHistoryLoaded = TRUE;
  CopyMem (Log, &mHistoryLog, sizeof (*Log));
  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
PostHistoryGetEntry (
  IN  UINTN                  Index,
  OUT WS_POST_HISTORY_ENTRY *Entry
  )
{
  UINT32 RealIndex;

  if (Entry == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (!PostHistoryIsValidLog (&mHistoryLog) ||
      mHistoryLog.Count == 0)
  {
    return EFI_NOT_FOUND;
  }

  if (Index >= mHistoryLog.Count) {
    return EFI_INVALID_PARAMETER;
  }

  RealIndex = (
                mHistoryLog.Head +
                WS_POST_HISTORY_MAX -
                1 -
                (UINT32)Index
                ) % WS_POST_HISTORY_MAX;

  CopyMem (
    Entry,
    &mHistoryLog.Entries[RealIndex],
    sizeof (WS_POST_HISTORY_ENTRY)
    );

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
  EFI_STATUS Status;

  if (!PostPersistenceIsEnabled ()) {
    return EFI_WRITE_PROTECTED;
  }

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
    Status = EFI_SUCCESS;
  }

  if (!EFI_ERROR (Status)) {
    PostHistoryInitializeLog (&mHistoryLog);
    mHistoryLoaded = TRUE;
  }

  return Status;
}