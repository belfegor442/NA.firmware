/** @file
 *  Interactive POST diagnostic console.
 *
 *  Provides a firmware-style operator console for inspecting POST results,
 *  retained logs/history, and running controlled burn-in verification.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/PrintLib.h>
#include <Library/BaseMemoryLib.h>

#include "PostDiagnostic.h"
#include "PostDiagnosticEngine.h"
#include "PostHistory.h"

#define WS_DIAG_MODE_TIMEOUT_100NS  15000000ULL

STATIC
VOID
DiagPrintLine (
  IN CONST CHAR16 *Text
  )
{
  Print (L"%s\n", Text != NULL ? Text : L"");
}

STATIC
CHAR16
DiagReadKey (
  VOID
  )
{
  EFI_INPUT_KEY Key;

  if (gST == NULL || gST->ConIn == NULL) {
    return CHAR_NULL;
  }

  if (EFI_ERROR (gST->ConIn->ReadKeyStroke (gST->ConIn, &Key))) {
    return CHAR_NULL;
  }

  return Key.UnicodeChar;
}

STATIC
VOID
DiagWaitForKey (
  VOID
  )
{
  while (DiagReadKey () == CHAR_NULL) {
  }
}

EFI_STATUS
EFIAPI
PostDiagnosticSelectMode (
  IN  WS_POST_MODE DefaultMode,
  OUT WS_POST_MODE *SelectedMode
  )
{
  EFI_STATUS Status;
  EFI_EVENT KeyEvent;
  EFI_EVENT TimerEvent;
  EFI_EVENT Events[2];
  UINTN EventIndex;
  EFI_INPUT_KEY Key;

  if (SelectedMode == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *SelectedMode = DefaultMode;
  KeyEvent = NULL;
  TimerEvent = NULL;

  if (gST == NULL || gST->ConIn == NULL || gBS == NULL) {
    return EFI_NOT_READY;
  }

  KeyEvent = gST->ConIn->WaitForKey;
  if (KeyEvent == NULL) {
    return EFI_NOT_READY;
  }

  Status = gBS->CreateEvent (EVT_TIMER, TPL_CALLBACK, NULL, NULL, &TimerEvent);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = gBS->SetTimer (TimerEvent, TimerRelative, WS_DIAG_MODE_TIMEOUT_100NS);
  if (EFI_ERROR (Status)) {
    gBS->CloseEvent (TimerEvent);
    return Status;
  }

  Events[0] = KeyEvent;
  Events[1] = TimerEvent;

  Print (L"POST mode: [D]iagnostic [N]ormal [E]xtended [Q]uick (default in 1.5s) ");

  Status = gBS->WaitForEvent (2, Events, &EventIndex);
  if (!EFI_ERROR (Status) && EventIndex == 0) {
    ZeroMem (&Key, sizeof (Key));
    if (!EFI_ERROR (gST->ConIn->ReadKeyStroke (gST->ConIn, &Key))) {
      switch (Key.UnicodeChar) {
        case L'd':
        case L'D':
          *SelectedMode = PostModeDiagnostic;
          break;
        case L'e':
        case L'E':
          *SelectedMode = PostModeExtended;
          break;
        case L'q':
        case L'Q':
          *SelectedMode = PostModeQuick;
          break;
        case L'n':
        case L'N':
        default:
          *SelectedMode = PostModeNormal;
          break;
      }
    }
  }

  gBS->CloseEvent (TimerEvent);
  Print (L"%s\n", PostDiagnosticModeName (*SelectedMode));
  return EFI_SUCCESS;
}

CONST CHAR16 *
PostDiagnosticModeName (
  IN WS_POST_MODE Mode
  )
{
  switch (Mode) {
    case PostModeQuick:      return L"QUICK";
    case PostModeNormal:     return L"NORMAL";
    case PostModeExtended:   return L"EXTENDED";
    case PostModeDiagnostic: return L"DIAGNOSTIC";
    default:                 return L"UNKNOWN";
  }
}

STATIC
VOID
PostDiagnosticShowStage (
  IN CONST WS_POST_MANAGER_CONTEXT *Context,
  IN UINTN Index
  )
{
  CONST WS_POST_STAGE_RECORD *Record;

  Record = &Context->Stages[Index];
  Print (L"  %02X  %-14s  %-12s  %lu us\n",
    Record->PostCode,
    PostGetStageName (Record->Stage),
    PostGetResultName (Record->Result),
    Record->DurationUs);

  if (Record->Detail[0] != L'\0') {
    Print (L"      %s\n", Record->Detail);
  }
}

STATIC
VOID
PostDiagnosticShowStages (
  IN CONST WS_POST_MANAGER_CONTEXT *Context
  )
{
  UINTN Index;

  DiagPrintLine (L"+------------------------------------------------------------------------------+");
  DiagPrintLine (L"| POST STAGE DETAIL                                                           |");
  DiagPrintLine (L"+------------------------------------------------------------------------------+");
  Print (L"  CODE  STAGE           RESULT        DURATION\n");

  for (Index = 0; Index < Context->StageCount; Index++) {
    PostDiagnosticShowStage (Context, Index);
  }
}

STATIC
VOID
PostDiagnosticShowLogs (
  VOID
  )
{
  UINTN Count;
  UINTN Index;
  WS_POST_LOG_ENTRY Entry;

  Count = PostLoggerGetCount ();
  DiagPrintLine (L"+------------------------------------------------------------------------------+");
  DiagPrintLine (L"| POST LOG                                                                    |");
  DiagPrintLine (L"+------------------------------------------------------------------------------+");

  if (Count == 0) {
    DiagPrintLine (L"  No log entries retained.");
    return;
  }

  for (Index = 0; Index < Count; Index++) {
    if (EFI_ERROR (PostLoggerGetEntry (Index, &Entry))) {
      continue;
    }

    Print (L"  %08lu  [%u] POST %02X  %s\n",
      Entry.TimestampUs,
      Entry.Level,
      Entry.PostCode,
      Entry.Message);
  }
}

STATIC
VOID
PostDiagnosticShowHistory (
  VOID
  )
{
  UINT32 Count;
  UINTN Index;
  WS_POST_HISTORY_ENTRY Entry;

  DiagPrintLine (L"+------------------------------------------------------------------------------+");
  DiagPrintLine (L"| POST HISTORY                                                                |");
  DiagPrintLine (L"+------------------------------------------------------------------------------+");

  if (EFI_ERROR (PostHistoryGetCount (&Count)) || Count == 0) {
    DiagPrintLine (L"  No persistent POST history available.");
    return;
  }

  for (Index = 0; Index < Count; Index++) {
    if (EFI_ERROR (PostHistoryGetEntry (Index, &Entry))) {
      continue;
    }

    Print (L"  #%u  %04u-%02u-%02u %02u:%02u:%02u  %-12s  %lu us  %u stages\n",
      (UINT32)Index,
      Entry.Timestamp.Year,
      Entry.Timestamp.Month,
      Entry.Timestamp.Day,
      Entry.Timestamp.Hour,
      Entry.Timestamp.Minute,
      Entry.Timestamp.Second,
      PostGetResultName (Entry.OverallResult),
      (UINT64)Entry.TotalDurationUs,
      Entry.StageCount);
  }
}

STATIC
VOID
PostDiagnosticShowHardwareSummary (
  IN CONST WS_POST_MANAGER_CONTEXT *Context
  )
{
  UINTN Index;

  DiagPrintLine (L"+------------------------------------------------------------------------------+");
  DiagPrintLine (L"| HARDWARE / POST SUMMARY                                                     |");
  DiagPrintLine (L"+------------------------------------------------------------------------------+");
  Print (L"  Mode             : %s\n", PostDiagnosticModeName (Context->Mode));
  Print (L"  Overall result   : %s\n", PostGetResultName (Context->OverallResult));
  Print (L"  Stages executed  : %u\n", Context->Stats.StagesExecuted);
  Print (L"  PASS             : %u\n", Context->Stats.PassCount);
  Print (L"  WARN             : %u\n", Context->Stats.WarningCount);
  Print (L"  FAIL             : %u\n", Context->Stats.ErrorCount);
  Print (L"  UNAVAILABLE      : %u\n", Context->Stats.UnavailableCount);
  Print (L"  Required failures: %u\n", Context->Stats.RequiredFailures);

  for (Index = 0; Index < Context->StageCount; Index++) {
    if (Context->Stages[Index].Detail[0] != L'\0') {
      Print (L"  %-14s : %s\n",
        PostGetStageName (Context->Stages[Index].Stage),
        Context->Stages[Index].Detail);
    }
  }
}

STATIC
VOID
PostDiagnosticShowBurnInResult (
  IN CONST WS_POST_BURNIN_RESULT *Result
  )
{
  DiagPrintLine (L"+------------------------------------------------------------------------------+");
  DiagPrintLine (L"| BURN-IN RESULT                                                              |");
  DiagPrintLine (L"+------------------------------------------------------------------------------+");
  Print (L"  Requested        : %u\n", Result->RequestedRuns);
  Print (L"  Completed        : %u\n", Result->CompletedRuns);
  Print (L"  Passed           : %u\n", Result->PassedRuns);
  Print (L"  Failed           : %u\n", Result->FailedRuns);
  Print (L"  Aborted          : %s\n", Result->Aborted ? L"YES" : L"NO");
  Print (L"  Min duration     : %lu us\n", Result->MinDurationUs);
  Print (L"  Max duration     : %lu us\n", Result->MaxDurationUs);
  Print (L"  Average duration : %lu us\n", Result->AverageDurationUs);

  if (Result->FirstFailureRun != 0) {
    Print (L"  First failure    : pass %u, stage %02X, POST %02X\n",
      Result->FirstFailureRun,
      Result->FirstFailureStage,
      Result->FirstFailurePostCode);
  } else {
    Print (L"  First failure    : none\n");
  }
}

STATIC
EFI_STATUS
PostDiagnosticRunBurnIn (
  IN OUT WS_POST_MANAGER_CONTEXT *Context
  )
{
  CHAR16 Key;
  UINTN RunCount;
  WS_POST_BURNIN_RESULT Result;
  EFI_STATUS Status;

  DiagPrintLine (L"+------------------------------------------------------------------------------+");
  DiagPrintLine (L"| BURN-IN TEST                                                                |");
  DiagPrintLine (L"+------------------------------------------------------------------------------+");
  DiagPrintLine (L"  [1] 1 pass");
  DiagPrintLine (L"  [3] 3 passes");
  DiagPrintLine (L"  [5] 5 passes");
  DiagPrintLine (L"  [0] 10 passes");
  DiagPrintLine (L"  [6] 16 passes");
  DiagPrintLine (L"  [ESC] cancel");
  Print (L"\n  Select: ");

  do {
    Key = DiagReadKey ();
  } while (Key == CHAR_NULL);

  switch (Key) {
    case L'1': RunCount = 1; break;
    case L'3': RunCount = 3; break;
    case L'5': RunCount = 5; break;
    case L'0': RunCount = 10; break;
    case L'6': RunCount = 16; break;
    case CHAR_ESC:
      return EFI_ABORTED;
    default:
      Print (L"\n  Invalid selection.\n");
      DiagWaitForKey ();
      return EFI_INVALID_PARAMETER;
  }

  Print (L"\n[BURN-IN] Starting %u-pass verification. Press ESC to abort.\n", RunCount);
  Status = PostDiagnosticBurnInDetailed (PostModeDiagnostic, RunCount, &Result);

  if (EFI_ERROR (WsPostManagerGetContext (Context))) {
    return Status;
  }

  PostDiagnosticShowBurnInResult (&Result);
  Print (L"\n  Press any key...");
  DiagWaitForKey ();
  return Status;
}

EFI_STATUS
EFIAPI
PostDiagnosticConsole (
  IN CONST WS_POST_MANAGER_CONTEXT *Context
  )
{
  CHAR16 Key;
  WS_POST_MANAGER_CONTEXT CurrentContext;

  if (Context == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  CopyMem (&CurrentContext, Context, sizeof (CurrentContext));

  for (;;) {
    if (gST != NULL && gST->ConOut != NULL) {
      gST->ConOut->ClearScreen (gST->ConOut);
    }

    DiagPrintLine (L"+------------------------------------------------------------------------------+");
    DiagPrintLine (L"| WS.firmware POST DIAGNOSTIC CONSOLE                                        |");
    DiagPrintLine (L"+------------------------------------------------------------------------------+");
    Print (L"  Result: %-12s  Time: %lu us\n\n",
      PostGetResultName (CurrentContext.OverallResult),
      CurrentContext.TotalDurationUs);
    DiagPrintLine (L"  [S] Stage results");
    DiagPrintLine (L"  [L] POST log");
    DiagPrintLine (L"  [H] POST history");
    DiagPrintLine (L"  [I] Hardware / summary");
    DiagPrintLine (L"  [B] Burn-in test");
    DiagPrintLine (L"  [Q] Exit diagnostic console");
    Print (L"\n  Command: ");

    do {
      Key = DiagReadKey ();
    } while (Key == CHAR_NULL);

    switch (Key) {
      case L's':
      case L'S':
        if (gST != NULL && gST->ConOut != NULL) {
          gST->ConOut->ClearScreen (gST->ConOut);
        }
        PostDiagnosticShowStages (&CurrentContext);
        Print (L"\n  Press any key...");
        DiagWaitForKey ();
        break;

      case L'l':
      case L'L':
        if (gST != NULL && gST->ConOut != NULL) {
          gST->ConOut->ClearScreen (gST->ConOut);
        }
        PostDiagnosticShowLogs ();
        Print (L"\n  Press any key...");
        DiagWaitForKey ();
        break;

      case L'h':
      case L'H':
        if (gST != NULL && gST->ConOut != NULL) {
          gST->ConOut->ClearScreen (gST->ConOut);
        }
        PostDiagnosticShowHistory ();
        Print (L"\n  Press any key...");
        DiagWaitForKey ();
        break;

      case L'i':
      case L'I':
        if (gST != NULL && gST->ConOut != NULL) {
          gST->ConOut->ClearScreen (gST->ConOut);
        }
        PostDiagnosticShowHardwareSummary (&CurrentContext);
        Print (L"\n  Press any key...");
        DiagWaitForKey ();
        break;

      case L'b':
      case L'B':
        if (gST != NULL && gST->ConOut != NULL) {
          gST->ConOut->ClearScreen (gST->ConOut);
        }
        PostDiagnosticRunBurnIn (&CurrentContext);
        break;

      case L'q':
      case L'Q':
      case CHAR_ESC:
        return EFI_SUCCESS;

      default:
        break;
    }
  }
}
