/** @file
 *  POST History Log Viewer
 *
 *  UEFI shell application that reads the POST history from the NV
 *  variable and displays previous boot POST results in a table.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/UefiLib.h>
#include <Library/PrintLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/LoadedImage.h>
#include <Guid/SmBios.h>

#include "../POST/PostHistory.h"
#include "../POST/WsPostManager.h"

///
/// Number of POST stages in the execution table.
/// Must match POST_STAGE_COUNT in WsPostManager.c.
///
#define WS_POST_STAGE_COUNT  11

#define WS_LOG_VIEWER_TITLE  L"WS.firmware POST History Log"

/**
  Format a POST timestamp into a readable string.

  @param[in]  Ts     Timestamp to format.
  @param[out] Buf    Output buffer (at least 20 chars).
  @param[in]  BufSize Size of output buffer in CHAR16.
**/
STATIC
VOID
FormatTimestamp (
  IN  WS_POST_TIMESTAMP *Ts,
  OUT CHAR16             *Buf,
  IN  UINTN              BufSize
  )
{
  UnicodeSPrint (
    Buf,
    BufSize,
    L"%04u-%02u-%02u %02u:%02u:%02u",
    (UINT32)Ts->Year,
    (UINT32)Ts->Month,
    (UINT32)Ts->Day,
    (UINT32)Ts->Hour,
    (UINT32)Ts->Minute,
    (UINT32)Ts->Second
    );
}

/**
  Format a duration value to a human-readable string.

  @param[in]  DurationUs  Duration in microseconds.
  @param[out] Buf         Output buffer.
  @param[in]  BufSize     Size of output buffer in CHAR16.
**/
STATIC
VOID
FormatDuration (
  IN  UINT32  DurationUs,
  OUT CHAR16  *Buf,
  IN  UINTN   BufSize
  )
{
  if (DurationUs >= 1000000) {
    UnicodeSPrint (
      Buf,
      BufSize,
      L"%u.%03u s",
      (UINT32)(DurationUs / 1000000),
      (UINT32)((DurationUs % 1000000) / 1000)
      );
  } else if (DurationUs >= 1000) {
    UnicodeSPrint (
      Buf,
      BufSize,
      L"%u.%02u ms",
      (UINT32)(DurationUs / 1000),
      (UINT32)((DurationUs % 1000) / 10)
      );
  } else {
    UnicodeSPrint (
      Buf,
      BufSize,
      L"%u us",
      DurationUs
      );
  }
}

/**
  Print a horizontal line of a given character.

  @param[in] Char   Character to print.
  @param[in] Count  Number of times to print.
**/
STATIC
VOID
PrintLine (
  IN CHAR16  Char,
  IN UINTN   Count
  )
{
  UINTN i;
  for (i = 0; i < Count; i++) {
    Print (L"%c", Char);
  }
  Print (L"\n");
}

/**
  Display detailed stage results for a history entry.

  @param[in] Entry  History entry to display.
**/
STATIC
VOID
PrintEntryDetails (
  IN WS_POST_HISTORY_ENTRY *Entry
  )
{
  UINTN i;
  CHAR16 ResultStr[20];

  for (i = 0; i < Entry->StageCount; i++) {
    if (Entry->Stages[i].Stage == PostStageEntry ||
        Entry->Stages[i].Stage == PostStageComplete) {
      continue;
    }

    switch (Entry->Stages[i].Result) {
      case PostResultPass:         CopyMem (ResultStr, L"PASS", sizeof (L"PASS"));         break;
      case PostResultWarning:      CopyMem (ResultStr, L"WARNING", sizeof (L"WARNING"));      break;
      case PostResultError:        CopyMem (ResultStr, L"ERROR", sizeof (L"ERROR"));        break;
      case PostResultSkipped:      CopyMem (ResultStr, L"SKIPPED", sizeof (L"SKIPPED"));      break;
      case PostResultUnavailable:  CopyMem (ResultStr, L"UNAVAILABLE", sizeof (L"UNAVAILABLE"));  break;
      case PostResultNotPerformed: CopyMem (ResultStr, L"NOT_PERFORMED", sizeof (L"NOT_PERFORMED")); break;
      default:                     CopyMem (ResultStr, L"???", sizeof (L"???"));          break;
    }

    Print (
      L"  %-16s %s\n",
      PostGetStageName (Entry->Stages[i].Stage),
      ResultStr
      );
  }
}

/**
  Display the POST history log.
**/
STATIC
VOID
PrintHistory (
  VOID
  )
{
  EFI_STATUS              Status;
  WS_POST_HISTORY_LOG     Log;
  UINT32                  Count;
  UINTN                   Index;
  WS_POST_HISTORY_ENTRY   Entry;
  CHAR16                  TimeBuf[24];
  CHAR16                  DurationBuf[16];
  CHAR16                  OverallBuf[16];

  Status = PostHistoryLoad (&Log);
  if (EFI_ERROR (Status)) {
    Print (L"\nNo POST history available.\n");
    Print (L"Run WSFirmwareCore first to generate history.\n\n");
    return;
  }

  Status = PostHistoryGetCount (&Count);
  if (EFI_ERROR (Status) || Count == 0) {
    Print (L"\nNo POST history entries recorded.\n\n");
    return;
  }

  Print (L"\n");
  PrintLine (L'=', 70);
  Print (L"  POST HISTORY LOG  (%u entries)\n", Count);
  PrintLine (L'=', 70);

  for (Index = 0; Index < Count; Index++) {
    Status = PostHistoryGetEntry (Index, &Entry);
    if (EFI_ERROR (Status)) {
      continue;
    }

    FormatTimestamp (&Entry.Timestamp, TimeBuf, sizeof (TimeBuf));
    FormatDuration (Entry.TotalDurationUs, DurationBuf, sizeof (DurationBuf));

    switch (Entry.OverallResult) {
      case PostResultPass:         CopyMem (OverallBuf, L"PASS", sizeof (L"PASS"));         break;
      case PostResultWarning:      CopyMem (OverallBuf, L"WARNING", sizeof (L"WARNING"));      break;
      case PostResultError:        CopyMem (OverallBuf, L"ERROR", sizeof (L"ERROR"));        break;
      case PostResultSkipped:      CopyMem (OverallBuf, L"SKIPPED", sizeof (L"SKIPPED"));      break;
      case PostResultUnavailable:  CopyMem (OverallBuf, L"UNAVAILABLE", sizeof (L"UNAVAILABLE"));  break;
      case PostResultNotPerformed: CopyMem (OverallBuf, L"NOT_PERFORMED", sizeof (L"NOT_PERFORMED")); break;
      default:                     CopyMem (OverallBuf, L"???", sizeof (L"???"));          break;
    }

    Print (L"\n  [%u] %s  |  Overall: %-14s  |  %s\n", Index, TimeBuf, OverallBuf, DurationBuf);
    PrintLine (L'-', 70);

    PrintEntryDetails (&Entry);
  }

  Print (L"\n");
  PrintLine (L'=', 70);
}

/**
  Entry point for the POST History Log Viewer.

  @param[in] ImageHandle  Handle to the loaded image.
  @param[in] SystemTable  Pointer to the EFI System Table.

  @retval EFI_SUCCESS  Log displayed successfully.
**/
EFI_STATUS
EFIAPI
WsPostLogViewerEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;
  UINT32      Count;

  Print (L"\n");
  PrintLine (L'=', 70);
  Print (L"  %s\n", WS_LOG_VIEWER_TITLE);
  PrintLine (L'=', 70);

  //
  // Also show a quick check of current POST state if available.
  //
  Status = PostHistoryGetCount (&Count);
  if (EFI_ERROR (Status)) {
    Count = 0;
  }

  //
  // If called with "clear" argument, clear history.
  // For simplicity, we just display the log here.
  //
  PrintHistory ();

  //
  // Summary of current system state.
  //
  Print (L"  POST stages defined: %u\n", (UINT32)WS_POST_STAGE_COUNT);
  Print (L"  History slots used:  %u / %u\n", Count, WS_POST_HISTORY_MAX);
  Print (L"\n");

  return EFI_SUCCESS;
}
