/** @file North Assembly UEFI boot menu application. */
#include <Uefi.h>
#include <Guid/GlobalVariable.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiApplicationEntryPoint.h>
#include <Library/UefiBootManagerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/DevicePath.h>

#include "WSFirmwarePostApp.h"
#include "../UI/UiInput.h"
#include "../UI/UiRenderer.h"
#include "../UI/UiTheme.h"

#define NA_MENU_ITEM_COUNT  4
#define NA_MENU_AUTO_BOOT_TIMEOUT_100NS  (10ULL * 10000000ULL)

STATIC BOOLEAN mBootMenuGraphicsAvailable;

typedef enum {
  NaMenuDiagnostics = 0,
  NaMenuContinueWindows,
  NaMenuRestart,
  NaMenuFirmwareSetup
} NA_MENU_ITEM;

STATIC
BOOLEAN
BootMenuSuffixMatches (
  IN CONST CHAR16  *Path,
  IN UINTN         PathLength,
  IN CONST CHAR16  *Suffix
  )
{
  UINTN  SuffixLength;
  UINTN  Index;
  CHAR16 PathCharacter;
  CHAR16 SuffixCharacter;

  SuffixLength = StrLen (Suffix);
  if (PathLength < SuffixLength) {
    return FALSE;
  }

  Path += PathLength - SuffixLength;
  for (Index = 0; Index < SuffixLength; Index++) {
    PathCharacter = Path[Index];
    SuffixCharacter = Suffix[Index];
    if ((PathCharacter >= L'a') && (PathCharacter <= L'z')) {
      PathCharacter = (CHAR16)(PathCharacter - (L'a' - L'A'));
    }
    if ((SuffixCharacter >= L'a') && (SuffixCharacter <= L'z')) {
      SuffixCharacter = (CHAR16)(SuffixCharacter - (L'a' - L'A'));
    }
    if (PathCharacter != SuffixCharacter) {
      return FALSE;
    }
  }

  return TRUE;
}

STATIC
BOOLEAN
BootMenuPathIsWindowsLoader (
  IN EFI_DEVICE_PATH_PROTOCOL  *DevicePath
  )
{
  EFI_DEVICE_PATH_PROTOCOL  *Node;
  FILEPATH_DEVICE_PATH      *FilePathNode;
  UINTN                     NodeLength;
  UINTN                     PathOffset;
  UINTN                     PathCapacity;
  UINTN                     PathLength;

  if (DevicePath == NULL) {
    return FALSE;
  }

  for (Node = DevicePath; !IsDevicePathEnd (Node); Node = NextDevicePathNode (Node)) {
    if ((DevicePathType (Node) != MEDIA_DEVICE_PATH) ||
        (DevicePathSubType (Node) != MEDIA_FILEPATH_DP)) {
      continue;
    }

    NodeLength = DevicePathNodeLength (Node);
    PathOffset = OFFSET_OF (FILEPATH_DEVICE_PATH, PathName);
    if (NodeLength <= PathOffset ||
        ((NodeLength - PathOffset) % sizeof (CHAR16)) != 0) {
      return FALSE;
    }

    PathCapacity = (NodeLength - PathOffset) / sizeof (CHAR16);
    FilePathNode = (FILEPATH_DEVICE_PATH *)Node;
    for (PathLength = 0; PathLength < PathCapacity; PathLength++) {
      if (FilePathNode->PathName[PathLength] == L'\0') {
        break;
      }
    }
    if ((PathLength == PathCapacity) || (PathLength == 0)) {
      return FALSE;
    }

    if (BootMenuSuffixMatches (
          FilePathNode->PathName,
          PathLength,
          L"\\EFI\\Microsoft\\Boot\\bootmgfw.efi"
          )) {
      return TRUE;
    }
  }

  return FALSE;
}

STATIC
EFI_STATUS
BootMenuContinueToWindows (
  VOID
  )
{
  EFI_BOOT_MANAGER_LOAD_OPTION  *Options;
  UINTN                         OptionCount;
  UINTN                         Index;
  EFI_STATUS                    Status;

  OptionCount = 0;
  Options = EfiBootManagerGetLoadOptions (&OptionCount, LoadOptionTypeBoot);
  if ((Options == NULL) || (OptionCount == 0)) {
    DEBUG ((DEBUG_ERROR, "[NA] Windows boot option not found: BootOrder is empty\n"));
    return EFI_NOT_FOUND;
  }

  Status = EFI_NOT_FOUND;
  for (Index = 0; Index < OptionCount; Index++) {
    if (!BootMenuPathIsWindowsLoader (Options[Index].FilePath)) {
      continue;
    }

    Print (L"\nStarting the Windows Boot Manager entry \"%s\"...\n", Options[Index].Description);
    EfiBootManagerBoot (&Options[Index]);
    Status = Options[Index].Status;
    DEBUG ((DEBUG_ERROR, "[NA] Windows boot option returned from StartImage: %r\n", Status));
    if (!EFI_ERROR (Status)) {
      Status = EFI_ABORTED;
    }
    break;
  }

  if (Status == EFI_NOT_FOUND) {
    DEBUG ((DEBUG_ERROR, "[NA] Windows boot option not found in BootOrder\n"));
  }
  EfiBootManagerFreeLoadOptions (Options, OptionCount);
  return Status;
}

STATIC
EFI_STATUS
BootMenuRequestFirmwareSetup (
  VOID
  )
{
  EFI_STATUS  Status;
  UINT64      Supported;
  UINT64      Indications;
  UINTN       DataSize;
  UINT32      Attributes;

  DataSize = sizeof (Supported);
  Status = gRT->GetVariable (
                  L"OsIndicationsSupported",
                  &gEfiGlobalVariableGuid,
                  NULL,
                  &DataSize,
                  &Supported
                  );
  if (EFI_ERROR (Status) || (DataSize != sizeof (Supported))) {
    return EFI_UNSUPPORTED;
  }
  if ((Supported & EFI_OS_INDICATIONS_BOOT_TO_FW_UI) == 0) {
    return EFI_UNSUPPORTED;
  }

  DataSize = sizeof (Indications);
  Attributes = 0;
  Status = gRT->GetVariable (
                  EFI_OS_INDICATIONS_VARIABLE_NAME,
                  &gEfiGlobalVariableGuid,
                  &Attributes,
                  &DataSize,
                  &Indications
                  );
  if (Status == EFI_NOT_FOUND) {
    Indications = 0;
    Attributes = EFI_VARIABLE_NON_VOLATILE |
                 EFI_VARIABLE_BOOTSERVICE_ACCESS |
                 EFI_VARIABLE_RUNTIME_ACCESS;
  } else if (EFI_ERROR (Status) || (DataSize != sizeof (Indications))) {
    return EFI_COMPROMISED_DATA;
  }

  Indications |= EFI_OS_INDICATIONS_BOOT_TO_FW_UI;
  Status = gRT->SetVariable (
                  EFI_OS_INDICATIONS_VARIABLE_NAME,
                  &gEfiGlobalVariableGuid,
                  Attributes,
                  sizeof (Indications),
                  &Indications
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Print (L"\nRequesting firmware setup through the UEFI OS-indication protocol.\n");
  gRT->ResetSystem (EfiResetCold, EFI_SUCCESS, 0, NULL);
  return EFI_DEVICE_ERROR;
}

STATIC
VOID
BootMenuRender (
  IN UINTN  Selected
  )
{
  EFI_STATUS  Status;
  UINTN       Index;
  UINTN       Row;
  CONST CHAR16 *Items[NA_MENU_ITEM_COUNT] = {
    L"NA.firmware Diagnostics",
    L"Continue to Windows",
    L"Restart",
    L"Firmware Setup"
  };

  if (mBootMenuGraphicsAvailable) {
    Status = UiRenderClearScreen ();
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "[NA] Boot menu GOP clear failed: %r; falling back to UEFI text output\n", Status));
      mBootMenuGraphicsAvailable = FALSE;
    }
  }

  if (mBootMenuGraphicsAvailable) {
    UiRendererSetSize (UiRendererColumns (), UiRendererRows ());
    UiRenderSetCursor (2, 1);
    UiRenderColor (WS_COLOR_HEADER);
    UiRenderWriteString (L"NORTH ASSEMBLY | UEFI BOOT MENU");
    UiRenderSetCursor (2, 3);
    UiRenderColor (WS_COLOR_MUTED);
    UiRenderWriteString (L"Platform firmware has already initialized the hardware.");

    for (Index = 0; Index < NA_MENU_ITEM_COUNT; Index++) {
      Row = 6 + (Index * 2);
      if (Row >= UiRendererRows () - 2) {
        Row = 4 + Index;
      }

      UiRenderSetCursor (4, (INT32)Row);
      UiRenderColor ((Index == Selected) ? WS_COLOR_HIGHLIGHT : WS_COLOR_NORMAL);
      UiRenderWriteString ((Index == Selected) ? L"> " : L"  ");
      UiRenderWriteString (Items[Index]);
    }

    Row = (UiRendererRows () > 2) ? UiRendererRows () - 2 : 0;
    UiRenderSetCursor (2, (INT32)Row);
    UiRenderColor (WS_COLOR_MUTED);
    UiRenderWriteString (L"UP/DOWN select  ENTER run  ESC return to firmware");
    UiRenderSetCursor (2, (INT32)(UiRendererRows () - 1));
    UiRenderWriteString (L"Windows Boot Manager starts automatically after 10 seconds.");
    UiRenderResetColor ();
    DEBUG ((DEBUG_INFO, "[NA] UEFI boot menu rendered through current GOP mode\n"));
    return;
  }

  if (gST->ConOut->ClearScreen != NULL) {
    gST->ConOut->ClearScreen (gST->ConOut);
  }
  DEBUG ((DEBUG_INFO, "[NA] UEFI boot menu rendered, selection=%u\n", Selected));
  Print (L"North Assembly | UEFI Boot Menu\n");
  Print (L"Hardware initialization has already been performed by platform firmware.\n\n");
  for (Index = 0; Index < NA_MENU_ITEM_COUNT; Index++) {
    Print (L"%c %s\n", (Index == Selected) ? L'>' : L' ', Items[Index]);
  }
  Print (L"\nUp/Down: select   Enter: run   Esc: return to firmware boot manager\n");
  Print (L"If idle, Windows Boot Manager starts automatically in 10 seconds.\n");
  DEBUG ((DEBUG_WARN, "[NA] UEFI boot menu rendered through firmware text output fallback\n"));
}

STATIC
EFI_STATUS
BootMenuWaitForKey (
  OUT EFI_INPUT_KEY  *Key
  )
{
  EFI_STATUS  Status;
  UINTN       EventIndex;

  if ((Key == NULL) || (gST->ConIn == NULL) ||
      (gST->ConIn->WaitForKey == NULL) ||
      (gST->ConIn->ReadKeyStroke == NULL)) {
    return EFI_NOT_READY;
  }

  do {
    Status = gBS->WaitForEvent (1, &gST->ConIn->WaitForKey, &EventIndex);
    if (EFI_ERROR (Status)) {
      return Status;
    }
    Status = gST->ConIn->ReadKeyStroke (gST->ConIn, Key);
  } while (Status == EFI_NOT_READY);

  return Status;
}

STATIC
VOID
BootMenuWaitAfterError (
  IN EFI_STATUS  Status
  )
{
  EFI_INPUT_KEY  Key;

  DEBUG ((DEBUG_ERROR, "[NA] UEFI boot menu action returned: %r\n", Status));
  Print (L"\nOperation did not complete: %r\nPress any key to return to the menu.\n", Status);
  (VOID)BootMenuWaitForKey (&Key);
}

EFI_STATUS
EFIAPI
WSFirmwareBootMenuEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS     RenderStatus;
  EFI_STATUS     Status;
  EFI_INPUT_KEY  Key;
  UINTN          Selected;
  UINTN          Columns;
  UINTN          Rows;
  BOOLEAN        InitialWait;

  if ((SystemTable == NULL) || (SystemTable->BootServices == NULL) ||
      (SystemTable->RuntimeServices == NULL) || (SystemTable->ConIn == NULL) ||
      (SystemTable->ConOut == NULL)) {
    return EFI_NOT_READY;
  }

  DEBUG ((DEBUG_INFO, "[NA] UEFI boot menu started\n"));
  mBootMenuGraphicsAvailable = FALSE;
  RenderStatus = UiRendererGetSize (&Columns, &Rows);
  if (!EFI_ERROR (RenderStatus) && (Columns > 0) && (Rows > 0)) {
    UiRendererSetSize ((INT32)Columns, (INT32)Rows);
    RenderStatus = UiRenderClearScreen ();
    if (!EFI_ERROR (RenderStatus)) {
      mBootMenuGraphicsAvailable = TRUE;
      DEBUG ((DEBUG_INFO, "[NA] Boot menu GOP output active (%ux%u cells); current firmware mode retained\n", Columns, Rows));
    }
  }
  if (!mBootMenuGraphicsAvailable) {
    DEBUG ((DEBUG_WARN, "[NA] Boot menu GOP output unavailable: %r; trying firmware text output\n", RenderStatus));
    if ((SystemTable->ConOut == NULL) ||
        (SystemTable->ConOut->OutputString == NULL)) {
      return EFI_UNSUPPORTED;
    }
  }

  Selected = NaMenuContinueWindows;
  InitialWait = TRUE;
  for (;;) {
    BootMenuRender (Selected);
    if (InitialWait) {
      Status = UiInputWaitKeyTimeout (&Key, NA_MENU_AUTO_BOOT_TIMEOUT_100NS);
      InitialWait = FALSE;
      if (Status == EFI_TIMEOUT) {
        DEBUG ((DEBUG_WARN, "[NA] Boot menu inactivity timeout; attempting Windows handoff\n"));
        Status = BootMenuContinueToWindows ();
        BootMenuWaitAfterError (Status);
        continue;
      }
    } else {
      Status = BootMenuWaitForKey (&Key);
    }
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "[NA] Boot menu input failed: %r\n", Status));
      return Status;
    }

    if (Key.ScanCode == SCAN_UP) {
      Selected = (Selected == 0) ? (NA_MENU_ITEM_COUNT - 1) : Selected - 1;
      continue;
    }
    if (Key.ScanCode == SCAN_DOWN) {
      Selected = (Selected + 1) % NA_MENU_ITEM_COUNT;
      continue;
    }
    if ((Key.ScanCode == SCAN_ESC) || (Key.UnicodeChar == 0x1B)) {
      DEBUG ((DEBUG_INFO, "[NA] UEFI boot menu returned to BDS\n"));
      return EFI_SUCCESS;
    }
    if ((Key.UnicodeChar == L'd') || (Key.UnicodeChar == L'D')) {
      Selected = NaMenuDiagnostics;
    } else if ((Key.UnicodeChar == L'w') || (Key.UnicodeChar == L'W')) {
      Selected = NaMenuContinueWindows;
    } else if ((Key.UnicodeChar == L'r') || (Key.UnicodeChar == L'R')) {
      Selected = NaMenuRestart;
    } else if ((Key.UnicodeChar == L'f') || (Key.UnicodeChar == L'F')) {
      Selected = NaMenuFirmwareSetup;
    } else if (Key.UnicodeChar != CHAR_CARRIAGE_RETURN) {
      continue;
    }

    switch ((NA_MENU_ITEM)Selected) {
      case NaMenuDiagnostics:
        DEBUG ((DEBUG_INFO, "[NA] UEFI boot menu selected diagnostics\n"));
        Status = WSFirmwarePostAppEntryPoint (ImageHandle, SystemTable);
        if (EFI_ERROR (Status)) {
          BootMenuWaitAfterError (Status);
        }
        break;

      case NaMenuContinueWindows:
        DEBUG ((DEBUG_INFO, "[NA] UEFI boot menu selected Windows handoff\n"));
        Status = BootMenuContinueToWindows ();
        BootMenuWaitAfterError (Status);
        break;

      case NaMenuRestart:
        DEBUG ((DEBUG_INFO, "[NA] UEFI boot menu selected restart\n"));
        gRT->ResetSystem (EfiResetCold, EFI_SUCCESS, 0, NULL);
        Status = EFI_DEVICE_ERROR;
        BootMenuWaitAfterError (Status);
        break;

      case NaMenuFirmwareSetup:
        DEBUG ((DEBUG_INFO, "[NA] UEFI boot menu selected firmware setup\n"));
        Status = BootMenuRequestFirmwareSetup ();
        BootMenuWaitAfterError (Status);
        break;

      default:
        return EFI_COMPROMISED_DATA;
    }
  }
}
