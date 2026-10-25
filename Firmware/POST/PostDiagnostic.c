/** @file
 *  Interactive POST diagnostic console.
 *
 *  Provides a firmware-style operator console for inspecting POST results,
 *  retained logs/history, hardware inventory, configuration, and controlled
 *  burn-in verification.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/PrintLib.h>
#include <Library/BaseMemoryLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/PciIo.h>
#include <Protocol/SimpleNetwork.h>
#include <Protocol/UsbIo.h>

#include "PostDiagnostic.h"
#include "PostDiagnosticEngine.h"
#include "PostHistory.h"
#include "PostDisplay.h"
#include "../UI/UiRenderer.h"
#include "../UI/UiInput.h"

#define WS_DIAG_MODE_TIMEOUT_100NS  50000000ULL
#define WS_DIAG_LOG_PAGE_SIZE       14U
#define WS_DIAG_MAX_PCI_DISPLAY     10U
#define WS_DIAG_MAX_BLOCK_DISPLAY   8U
#define WS_DIAG_MAX_STAGES          WS_POST_MAX_STAGES
#define CHAR_ESC                    0x1B

STATIC
VOID
DiagPrintLine (
  IN CONST CHAR16 *Text
  )
{
  UiRenderPrintf (L"%s\n", Text != NULL ? Text : L"");
}

STATIC
CHAR16
DiagReadKey (
  VOID
  )
{
  EFI_INPUT_KEY Key;
  EFI_STATUS    Status;

  ZeroMem (&Key, sizeof (Key));

  Status = UiInputReadKey (&Key);
  if (EFI_ERROR (Status)) {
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
  EFI_INPUT_KEY Key;

  ZeroMem (&Key, sizeof (Key));
  (VOID)UiInputWaitKey (&Key);
}

STATIC
VOID
DiagReleaseHandleBuffer (
  IN OUT EFI_HANDLE **Handles
  )
{
  if (Handles != NULL && *Handles != NULL) {
    if (gBS != NULL) {
      gBS->FreePool (*Handles);
    }

    *Handles = NULL;
  }
}

STATIC
EFI_STATUS
DiagLocateHandles (
  IN  EFI_GUID   *ProtocolGuid,
  OUT EFI_HANDLE **Handles,
  OUT UINTN      *HandleCount
  )
{
  if (ProtocolGuid == NULL || Handles == NULL || HandleCount == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *Handles = NULL;
  *HandleCount = 0;

  if (gBS == NULL) {
    return EFI_NOT_READY;
  }

  return gBS->LocateHandleBuffer (
                ByProtocol,
                ProtocolGuid,
                NULL,
                HandleCount,
                Handles
                );
}

STATIC
BOOLEAN
DiagIsValidContext (
  IN CONST WS_POST_MANAGER_CONTEXT *Context
  )
{
  return (BOOLEAN)(
           Context != NULL &&
           Context->StageCount <= WS_DIAG_MAX_STAGES
           );
}

EFI_STATUS
EFIAPI
PostDiagnosticSelectMode (
  IN  WS_POST_MODE DefaultMode,
  OUT WS_POST_MODE *SelectedMode
  )
{
  EFI_STATUS    Status;
  EFI_INPUT_KEY Key;

  if (SelectedMode == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (DefaultMode >= PostModeCount) {
    DefaultMode = PostModeNormal;
  }

  *SelectedMode = DefaultMode;

  if (gST == NULL || gST->ConIn == NULL || gBS == NULL) {
    return EFI_NOT_READY;
  }

  PostDisplayModeSelection (DefaultMode);

  ZeroMem (&Key, sizeof (Key));

  Status = UiInputWaitKeyTimeout (
             &Key,
             WS_DIAG_MODE_TIMEOUT_100NS
             );

  if (Status == EFI_TIMEOUT) {
    return EFI_SUCCESS;
  }

  if (EFI_ERROR (Status)) {
    return Status;
  }

  if (Key.ScanCode == SCAN_F2) {
    *SelectedMode = PostModeDiagnostic;
    return EFI_SUCCESS;
  }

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

  return EFI_SUCCESS;
}

CONST CHAR16 *
PostDiagnosticModeName (
  IN WS_POST_MODE Mode
  )
{
  switch (Mode) {
    case PostModeQuick:
      return L"QUICK";

    case PostModeNormal:
      return L"NORMAL";

    case PostModeExtended:
      return L"EXTENDED";

    case PostModeDiagnostic:
      return L"DIAGNOSTIC";

    default:
      return L"UNKNOWN";
  }
}

STATIC
VOID
PostDiagnosticShowStage (
  IN CONST WS_POST_MANAGER_CONTEXT *Context,
  IN UINTN                         Index
  )
{
  CONST WS_POST_STAGE_RECORD *Record;

  if (!DiagIsValidContext (Context) || Index >= Context->StageCount) {
    return;
  }

  Record = &Context->Stages[Index];

  UiRenderPrintf (
    L"  %02X  %-14s  %-12s  %lu us\n",
    Record->PostCode,
    PostGetStageName (Record->Stage),
    PostGetResultName (Record->Result),
    Record->DurationUs
    );

  if (Record->Detail[0] != L'\0') {
    UiRenderPrintf (L"      %s\n", Record->Detail);
  }
}

STATIC
VOID
PostDiagnosticShowStages (
  IN CONST WS_POST_MANAGER_CONTEXT *Context
  )
{
  UINTN Index;
  UINTN RequiredPassed;
  UINTN RequiredTotal;

  DiagPrintLine (L"+------------------------------------------------------------------------------+");
  DiagPrintLine (L"| POST STAGE DETAIL                                                           |");
  DiagPrintLine (L"+------------------------------------------------------------------------------+");

  if (!DiagIsValidContext (Context)) {
    DiagPrintLine (L"  Invalid POST context or stage count.");
    return;
  }

  UiRenderPrintf (L"  CODE  STAGE           RESULT        DURATION\n");

  RequiredPassed = 0;
  RequiredTotal  = 0;

  for (Index = 0; Index < Context->StageCount; Index++) {
    if (Context->Stages[Index].Required) {
      RequiredTotal++;
      if (Context->Stages[Index].Result == PostResultPass) {
        RequiredPassed++;
      }
    }

    PostDiagnosticShowStage (Context, Index);
  }

  UiRenderPrintf (
    L"\n  Required stages: %u/%u passed\n",
    RequiredPassed,
    RequiredTotal
    );
}

STATIC
VOID
PostDiagnosticShowLogs (
  VOID
  )
{
  UINTN           Count;
  UINTN           Index;
  UINTN           PageStart;
  UINTN           PageEnd;
  WS_POST_LOG_ENTRY Entry;
  EFI_INPUT_KEY   Key;
  EFI_STATUS      Status;

  Count = PostLoggerGetCount ();

  if (Count == 0) {
    UiRenderClearScreen ();
    DiagPrintLine (L"+------------------------------------------------------------------------------+");
    DiagPrintLine (L"| POST LOG                                                                    |");
    DiagPrintLine (L"+------------------------------------------------------------------------------+");
    DiagPrintLine (L"  No log entries retained.");
    DiagWaitForKey ();
    return;
  }

  PageStart = 0;

  while (PageStart < Count) {
    UiRenderClearScreen ();

    DiagPrintLine (L"+------------------------------------------------------------------------------+");
    DiagPrintLine (L"| POST LOG                                                                    |");
    DiagPrintLine (L"+------------------------------------------------------------------------------+");

    PageEnd = Count - PageStart;
    if (PageEnd > WS_DIAG_LOG_PAGE_SIZE) {
      PageEnd = WS_DIAG_LOG_PAGE_SIZE;
    }

    for (Index = PageStart; Index < PageStart + PageEnd; Index++) {
      ZeroMem (&Entry, sizeof (Entry));

      Status = PostLoggerGetEntry (Index, &Entry);
      if (EFI_ERROR (Status)) {
        UiRenderPrintf (L"  Entry %u unavailable: %r\n", Index, Status);
        continue;
      }

      UiRenderPrintf (
        L"  %08lu  [%u] POST %02X  %s\n",
        Entry.TimestampUs,
        Entry.Level,
        Entry.PostCode,
        Entry.Message
        );
    }

    UiRenderPrintf (
      L"\n  Entries %u-%u of %u.\n"
      L"  Any key: next page | Esc: return\n",
      PageStart + 1,
      PageStart + PageEnd,
      Count
      );

    ZeroMem (&Key, sizeof (Key));

    Status = UiInputWaitKey (&Key);
    if (EFI_ERROR (Status) || Key.ScanCode == SCAN_ESC) {
      return;
    }

    PageStart += PageEnd;
  }
}

STATIC
VOID
PostDiagnosticShowPciDevices (
  VOID
  )
{
  EFI_STATUS          Status;
  EFI_HANDLE          *Handles;
  UINTN               HandleCount;
  UINTN               Index;
  UINTN               Shown;
  EFI_PCI_IO_PROTOCOL *PciIo;
  UINT16              Identifiers[2];

  Handles = NULL;
  HandleCount = 0;

  Status = DiagLocateHandles (
             &gEfiPciIoProtocolGuid,
             &Handles,
             &HandleCount
             );

  if (Status == EFI_NOT_FOUND) {
    DiagPrintLine (L"  PCI devices: none");
    return;
  }

  if (EFI_ERROR (Status)) {
    UiRenderPrintf (L"  PCI enumeration failed: %r\n", Status);
    DiagReleaseHandleBuffer (&Handles);
    return;
  }

  UiRenderPrintf (L"  PCI devices: %u\n", HandleCount);

  Shown = (HandleCount < WS_DIAG_MAX_PCI_DISPLAY)
          ? HandleCount
          : WS_DIAG_MAX_PCI_DISPLAY;

  for (Index = 0; Index < Shown; Index++) {
    PciIo = NULL;

    Status = gBS->HandleProtocol (
                    Handles[Index],
                    &gEfiPciIoProtocolGuid,
                    (VOID **)&PciIo
                    );

    if (EFI_ERROR (Status) || PciIo == NULL) {
      UiRenderPrintf (L"    %02u: protocol error %r\n", Index, Status);
      continue;
    }

    ZeroMem (Identifiers, sizeof (Identifiers));

    Status = PciIo->Pci.Read (
                          PciIo,
                          EfiPciIoWidthUint16,
                          0,
                          ARRAY_SIZE (Identifiers),
                          Identifiers
                          );

    if (EFI_ERROR (Status)) {
      UiRenderPrintf (L"    %02u: ID unavailable (%r)\n", Index, Status);
      continue;
    }

    UiRenderPrintf (
      L"    %02u: vendor %04X  device %04X\n",
      Index,
      Identifiers[0],
      Identifiers[1]
      );
  }

  if (HandleCount > Shown) {
    UiRenderPrintf (
      L"    ... %u additional PCI handles\n",
      HandleCount - Shown
      );
  }

  DiagReleaseHandleBuffer (&Handles);
}

STATIC
VOID
PostDiagnosticShowBlockDevices (
  VOID
  )
{
  EFI_STATUS           Status;
  EFI_HANDLE           *Handles;
  UINTN                HandleCount;
  UINTN                Index;
  UINTN                Shown;
  EFI_BLOCK_IO_PROTOCOL *BlockIo;

  Handles = NULL;
  HandleCount = 0;

  Status = DiagLocateHandles (
             &gEfiBlockIoProtocolGuid,
             &Handles,
             &HandleCount
             );

  if (Status == EFI_NOT_FOUND) {
    DiagPrintLine (L"  Block devices: none");
    return;
  }

  if (EFI_ERROR (Status)) {
    UiRenderPrintf (L"  Block device enumeration failed: %r\n", Status);
    DiagReleaseHandleBuffer (&Handles);
    return;
  }

  UiRenderPrintf (L"  Block devices: %u\n", HandleCount);

  Shown = (HandleCount < WS_DIAG_MAX_BLOCK_DISPLAY)
          ? HandleCount
          : WS_DIAG_MAX_BLOCK_DISPLAY;

  for (Index = 0; Index < Shown; Index++) {
    BlockIo = NULL;

    Status = gBS->HandleProtocol (
                    Handles[Index],
                    &gEfiBlockIoProtocolGuid,
                    (VOID **)&BlockIo
                    );

    if (EFI_ERROR (Status) || BlockIo == NULL || BlockIo->Media == NULL) {
      UiRenderPrintf (
        L"    %02u: media information unavailable (%r)\n",
        Index,
        Status
        );
      continue;
    }

    if (BlockIo->Media->MediaPresent) {
      UiRenderPrintf (
        L"    %02u: present, %u-byte blocks, last LBA %Lu\n",
        Index,
        BlockIo->Media->BlockSize,
        BlockIo->Media->LastBlock
        );
    } else {
      UiRenderPrintf (L"    %02u: no media\n", Index);
    }
  }

  if (HandleCount > Shown) {
    UiRenderPrintf (
      L"    ... %u additional block handles\n",
      HandleCount - Shown
      );
  }

  DiagReleaseHandleBuffer (&Handles);
}

STATIC
VOID
PostDiagnosticShowProtocolCount (
  IN EFI_GUID    *ProtocolGuid,
  IN CONST CHAR16 *Label
  )
{
  EFI_STATUS Status;
  EFI_HANDLE *Handles;
  UINTN      HandleCount;

  Handles = NULL;
  HandleCount = 0;

  Status = DiagLocateHandles (
             ProtocolGuid,
             &Handles,
             &HandleCount
             );

  if (Status == EFI_NOT_FOUND) {
    UiRenderPrintf (L"  %s: none\n", Label);
    return;
  }

  if (EFI_ERROR (Status)) {
    UiRenderPrintf (L"  %s enumeration failed: %r\n", Label, Status);
    DiagReleaseHandleBuffer (&Handles);
    return;
  }

  UiRenderPrintf (L"  %s: %u\n", Label, HandleCount);

  DiagReleaseHandleBuffer (&Handles);
}

STATIC
VOID
PostDiagnosticShowDevices (
  VOID
  )
{
  if (gBS == NULL) {
    return;
  }

  UiRenderClearScreen ();

  DiagPrintLine (L"+------------------------------------------------------------------------------+");
  DiagPrintLine (L"| HARDWARE INVENTORY                                                          |");
  DiagPrintLine (L"+------------------------------------------------------------------------------+");

  PostDiagnosticShowPciDevices ();
  PostDiagnosticShowBlockDevices ();

  PostDiagnosticShowProtocolCount (
    &gEfiUsbIoProtocolGuid,
    L"USB devices"
    );

  PostDiagnosticShowProtocolCount (
    &gEfiSimpleNetworkProtocolGuid,
    L"Network interfaces"
    );

  UiRenderPrintf (
    L"\n  Values come from live UEFI protocols; press any key to return."
    );

  DiagWaitForKey ();
}

STATIC
VOID
PostDiagnosticClearHistory (
  VOID
  )
{
  EFI_INPUT_KEY Key;
  EFI_STATUS    Status;

  UiRenderClearScreen ();

  DiagPrintLine (L"+------------------------------------------------------------------------------+");
  DiagPrintLine (L"| CLEAR POST HISTORY                                                          |");
  DiagPrintLine (L"+------------------------------------------------------------------------------+");
  DiagPrintLine (L"  This permanently deletes retained POST run history from NVRAM.");
  DiagPrintLine (L"  Press Y to confirm, any other key to cancel.");

  ZeroMem (&Key, sizeof (Key));

  Status = UiInputWaitKey (&Key);
  if (EFI_ERROR (Status) ||
      (Key.UnicodeChar != L'y' && Key.UnicodeChar != L'Y')) {
    return;
  }

  Status = PostHistoryClear ();

  if (EFI_ERROR (Status)) {
    UiRenderPrintf (L"\n  History clear failed: %r\n", Status);
  } else {
    DiagPrintLine (L"\n  Persistent POST history cleared.");
  }

  DiagWaitForKey ();
}

STATIC
VOID
PostDiagnosticShowHistory (
  VOID
  )
{
  UINT32                Count;
  UINTN                 Index;
  WS_POST_HISTORY_ENTRY Entry;
  EFI_STATUS            Status;

  DiagPrintLine (L"+------------------------------------------------------------------------------+");
  DiagPrintLine (L"| POST HISTORY                                                                |");
  DiagPrintLine (L"+------------------------------------------------------------------------------+");

  Status = PostHistoryGetCount (&Count);

  if (EFI_ERROR (Status) || Count == 0) {
    DiagPrintLine (L"  No persistent POST history available.");
    return;
  }

  for (Index = 0; Index < Count; Index++) {
    ZeroMem (&Entry, sizeof (Entry));

    Status = PostHistoryGetEntry (Index, &Entry);
    if (EFI_ERROR (Status)) {
      UiRenderPrintf (
        L"  #%u  Entry unavailable: %r\n",
        (UINT32)Index,
        Status
        );
      continue;
    }

    UiRenderPrintf (
      L"  #%u  %04u-%02u-%02u %02u:%02u:%02u  %-12s  %Lu us  %u stages\n",
      (UINT32)Index,
      Entry.Timestamp.Year,
      Entry.Timestamp.Month,
      Entry.Timestamp.Day,
      Entry.Timestamp.Hour,
      Entry.Timestamp.Minute,
      Entry.Timestamp.Second,
      PostGetResultName (Entry.OverallResult),
      (UINT64)Entry.TotalDurationUs,
      Entry.StageCount
      );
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

  if (!DiagIsValidContext (Context)) {
    DiagPrintLine (L"  Invalid POST context or stage count.");
    return;
  }

  UiRenderPrintf (L"  Mode             : %s\n", PostDiagnosticModeName (Context->Mode));
  UiRenderPrintf (L"  Overall result   : %s\n", PostGetResultName (Context->OverallResult));
  UiRenderPrintf (L"  Stages executed  : %u\n", Context->Stats.StagesExecuted);
  UiRenderPrintf (L"  PASS             : %u\n", Context->Stats.PassCount);
  UiRenderPrintf (L"  WARN             : %u\n", Context->Stats.WarningCount);
  UiRenderPrintf (L"  FAIL             : %u\n", Context->Stats.ErrorCount);
  UiRenderPrintf (L"  UNAVAILABLE      : %u\n", Context->Stats.UnavailableCount);
  UiRenderPrintf (L"  Required failures: %u\n", Context->Stats.RequiredFailures);

  for (Index = 0; Index < Context->StageCount; Index++) {
    if (Context->Stages[Index].Detail[0] != L'\0') {
      UiRenderPrintf (
        L"  %-14s : %s\n",
        PostGetStageName (Context->Stages[Index].Stage),
        Context->Stages[Index].Detail
        );
    }
  }
}

STATIC
EFI_STATUS
PostDiagnosticRunBurnIn (
  IN OUT WS_POST_MANAGER_CONTEXT *Context
  )
{
  CHAR16                Key;
  UINTN                 RunCount;
  WS_POST_BURNIN_RESULT Result;
  EFI_STATUS            Status;
  EFI_STATUS            ContextStatus;

  if (Context == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  DiagPrintLine (L"+------------------------------------------------------------------------------+");
  DiagPrintLine (L"| BURN-IN TEST                                                                |");
  DiagPrintLine (L"+------------------------------------------------------------------------------+");
  DiagPrintLine (L"  [1] 1 pass");
  DiagPrintLine (L"  [3] 3 passes");
  DiagPrintLine (L"  [5] 5 passes");
  DiagPrintLine (L"  [0] 10 passes");
  DiagPrintLine (L"  [6] 16 passes");
  DiagPrintLine (L"  [ESC] cancel");
  UiRenderPrintf (L"\n  Select: ");

  do {
    Key = DiagReadKey ();
  } while (Key == CHAR_NULL);

  switch (Key) {
    case L'1':
      RunCount = 1;
      break;

    case L'3':
      RunCount = 3;
      break;

    case L'5':
      RunCount = 5;
      break;

    case L'0':
      RunCount = 10;
      break;

    case L'6':
      RunCount = 16;
      break;

    case CHAR_ESC:
      return EFI_ABORTED;

    default:
      UiRenderPrintf (L"\n  Invalid selection.\n");
      DiagWaitForKey ();
      return EFI_INVALID_PARAMETER;
  }

  UiRenderPrintf (L"\n");

  PostDisplayBurnInHeader (
    1,
    (UINT8)RunCount,
    L"INITIALIZING"
    );

  UiRenderPrintf (L"\n");

  ZeroMem (&Result, sizeof (Result));

  Status = PostDiagnosticBurnInDetailed (
             PostModeDiagnostic,
             RunCount,
             &Result
             );

  ContextStatus = WsPostManagerGetContext (Context);

  if (EFI_ERROR (ContextStatus)) {
    UiRenderPrintf (
      L"\n  Unable to refresh POST context: %r\n",
      ContextStatus
      );

    return EFI_ERROR (Status) ? Status : ContextStatus;
  }

  PostDisplayBurnInSummary (&Result);

  UiRenderPrintf (L"\n  Press any key...");
  DiagWaitForKey ();

  return Status;
}

EFI_STATUS
EFIAPI
PostDiagnosticConsole (
  IN CONST WS_POST_MANAGER_CONTEXT *Context,
  IN OUT WS_UI_SETTINGS            *Settings,
  IN EFI_STATUS                    SettingsLoadStatus
  )
{
  EFI_INPUT_KEY            Key;
  EFI_STATUS               Status;
  EFI_STATUS               SaveStatus;
  WS_POST_MANAGER_CONTEXT  CurrentContext;
  UINTN                    SelectedPage;
  BOOLEAN                  BiosLayout;
  BOOLEAN                  SettingsDirty;
  UINTN                    BootPage;

  if (Context == NULL || Settings == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (!DiagIsValidContext (Context)) {
    return EFI_COMPROMISED_DATA;
  }

  if (Settings->DefaultPostMode >= PostModeCount) {
    Settings->DefaultPostMode = PostModeNormal;
  }

  CopyMem (&CurrentContext, Context, sizeof (CurrentContext));

  SelectedPage = 0;
  BiosLayout = FALSE;
  SettingsDirty = FALSE;
  SaveStatus = SettingsLoadStatus;

  for (;;) {
    BootPage = BiosLayout ? 2 : 3;

    if (BiosLayout) {
      PostDisplayBiosSetupPage (
        &CurrentContext,
        SelectedPage,
        Settings,
        SettingsDirty,
        SaveStatus
        );
    } else {
      PostDisplaySetupPage (
        &CurrentContext,
        SelectedPage,
        Settings,
        SettingsDirty,
        SaveStatus
        );
    }

    ZeroMem (&Key, sizeof (Key));

    Status = UiInputWaitKey (&Key);
    if (EFI_ERROR (Status)) {
      return Status;
    }

    if (Key.ScanCode == SCAN_F3) {
      BiosLayout = !BiosLayout;
      continue;
    }

    switch (Key.ScanCode) {
      case SCAN_UP:
        if (SelectedPage > 0) {
          SelectedPage--;
        }
        continue;

      case SCAN_DOWN:
        if (SelectedPage < 4) {
          SelectedPage++;
        }
        continue;

      case SCAN_ESC:
        return EFI_SUCCESS;

      default:
        break;
    }

    switch (Key.UnicodeChar) {
      case CHAR_CARRIAGE_RETURN:
        if (SelectedPage == 4) {
          return EFI_SUCCESS;
        }
        continue;

      case L's':
      case L'S':
        if (SelectedPage == BootPage) {
          if (SettingsDirty) {
            SaveStatus = UiSettingsSave (Settings);
            SettingsDirty = EFI_ERROR (SaveStatus);
          }

          continue;
        }

        UiRenderClearScreen ();
        PostDiagnosticShowStages (&CurrentContext);
        UiRenderPrintf (L"\n  Press any key...");
        DiagWaitForKey ();
        break;

      case L'm':
      case L'M':
        if (SelectedPage == BootPage) {
          Settings->DefaultPostMode =
            (UINT8)((Settings->DefaultPostMode + 1) % PostModeCount);

          SettingsDirty = TRUE;
          SaveStatus = EFI_SUCCESS;
        }
        break;

      case L't':
      case L'T':
        if (SelectedPage == BootPage) {
          STATIC CONST UINT8 Delays[] = { 0, 5, 10, 15, 30, 60 };
          UINTN DelayIndex;

          for (DelayIndex = 0;
               DelayIndex < ARRAY_SIZE (Delays);
               DelayIndex++) {
            if (Delays[DelayIndex] == Settings->ContinueSeconds) {
              break;
            }
          }

          if (DelayIndex >= ARRAY_SIZE (Delays)) {
            DelayIndex = 0;
          } else {
            DelayIndex = (DelayIndex + 1) % ARRAY_SIZE (Delays);
          }

          Settings->ContinueSeconds = Delays[DelayIndex];
          SettingsDirty = TRUE;
          SaveStatus = EFI_SUCCESS;
        }
        break;

      case L'l':
      case L'L':
        UiRenderClearScreen ();
        PostDiagnosticShowLogs ();
        break;

      case L'd':
      case L'D':
        PostDiagnosticShowDevices ();
        break;

      case L'h':
      case L'H':
        UiRenderClearScreen ();
        PostDiagnosticShowHistory ();
        UiRenderPrintf (L"\n  Press any key...");
        DiagWaitForKey ();
        break;

      case L'i':
      case L'I':
        UiRenderClearScreen ();
        PostDiagnosticShowHardwareSummary (&CurrentContext);
        UiRenderPrintf (L"\n  Press any key...");
        DiagWaitForKey ();
        break;

      case L'b':
      case L'B':
        UiRenderClearScreen ();
        Status = PostDiagnosticRunBurnIn (&CurrentContext);
        if (Status == EFI_ABORTED) {
          break;
        }
        break;

      case L'c':
      case L'C':
        PostDiagnosticClearHistory ();
        break;

      case L'q':
      case L'Q':
        return EFI_SUCCESS;

      default:
        break;
    }
  }
}