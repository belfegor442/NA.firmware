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
#include <Protocol/LoadedImage.h>
#include <Protocol/SimpleFileSystem.h>

#include "WSFirmwarePostApp.h"
#include "../UI/UiInput.h"

#define NA_MENU_ITEM_COUNT  4
#define NA_MENU_AUTO_BOOT_TIMEOUT_100NS  (10ULL * 10000000ULL)
#define NA_BOOT_DIAGNOSTIC_LOG_NAME     L"boot-diagnostic.log"
#define NA_BOOT_DIAGNOSTIC_PATH_CHARS   512
#define NA_BOOT_DIAGNOSTIC_MAX_BYTES    4096
#define NA_BOOT_DIAGNOSTIC_INTERNAL_PATH L"\\EFI\\NorthAssembly\\boot-diagnostic.log"

typedef enum {
  NaMenuDiagnostics = 0,
  NaMenuContinueWindows,
  NaMenuRestart,
  NaMenuFirmwareSetup
} NA_MENU_ITEM;

STATIC EFI_FILE_PROTOCOL *mBootDiagnosticFile;

STATIC
VOID
BootMenuDiagnosticWrite (
  IN CONST CHAR8  *Message
  )
{
  UINTN  BufferSize;
  UINT64 Position;

  if (mBootDiagnosticFile == NULL || Message == NULL) {
    return;
  }

  BufferSize = AsciiStrLen (Message);
  if (BufferSize != 0) {
    if (EFI_ERROR (mBootDiagnosticFile->GetPosition (
                                      mBootDiagnosticFile,
                                      &Position
                                      )) ||
        Position >= NA_BOOT_DIAGNOSTIC_MAX_BYTES) {
      return;
    }
    if (BufferSize > NA_BOOT_DIAGNOSTIC_MAX_BYTES - (UINTN)Position) {
      BufferSize = NA_BOOT_DIAGNOSTIC_MAX_BYTES - (UINTN)Position;
    }
    if (EFI_ERROR (mBootDiagnosticFile->Write (
                                      mBootDiagnosticFile,
                                      &BufferSize,
                                      (VOID *)Message
                                      ))) {
      DEBUG ((DEBUG_ERROR, "[NA] Could not write boot diagnostic log\n"));
    }
  }
  (VOID)mBootDiagnosticFile->Flush (mBootDiagnosticFile);
}

STATIC
VOID
BootMenuDiagnosticWriteStatus (
  IN CONST CHAR8  *Event,
  IN EFI_STATUS   Status
  )
{
  CHAR8  Message[96];

  AsciiSPrint (Message, sizeof (Message), "NA_DIAG: %a status=%r\r\n", Event, Status);
  BootMenuDiagnosticWrite (Message);
}

STATIC
VOID
BootMenuDiagnosticClose (
  VOID
  )
{
  if (mBootDiagnosticFile != NULL) {
    (VOID)mBootDiagnosticFile->Flush (mBootDiagnosticFile);
    (VOID)mBootDiagnosticFile->Close (mBootDiagnosticFile);
    mBootDiagnosticFile = NULL;
  }
}

STATIC
EFI_STATUS
BootMenuDiagnosticOpenPath (
  IN EFI_FILE_PROTOCOL  *Root,
  IN CONST CHAR16       *Path
  )
{
  EFI_STATUS         Status;
  EFI_FILE_PROTOCOL *ExistingFile;

  ExistingFile = NULL;
  Status = Root->Open (
                   Root,
                   &ExistingFile,
                   (CHAR16 *)Path,
                   EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE,
                   0
                   );
  if (!EFI_ERROR (Status)) {
    Status = ExistingFile->Delete (ExistingFile);
    if (EFI_ERROR (Status)) {
      return Status;
    }
  } else if (Status != EFI_NOT_FOUND) {
    return Status;
  }

  return Root->Open (
                 Root,
                 &mBootDiagnosticFile,
                 (CHAR16 *)Path,
                 EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE | EFI_FILE_MODE_CREATE,
                 0
                 );
}

STATIC
EFI_STATUS
BootMenuDiagnosticOpen (
  IN EFI_HANDLE  ImageHandle
  )
{
  EFI_STATUS                     Status;
  EFI_LOADED_IMAGE_PROTOCOL     *LoadedImage;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *FileSystem;
  EFI_HANDLE                     FileSystemHandle;
  EFI_DEVICE_PATH_PROTOCOL      *DevicePath;
  EFI_FILE_PROTOCOL             *Root;
  EFI_DEVICE_PATH_PROTOCOL      *Node;
  FILEPATH_DEVICE_PATH          *FilePathNode;
  CHAR16                         FilePath[NA_BOOT_DIAGNOSTIC_PATH_CHARS];
  CHAR16                         DiagnosticPath[NA_BOOT_DIAGNOSTIC_PATH_CHARS];
  UINTN                          NodeLength;
  UINTN                          PathOffset;
  UINTN                          PathCapacity;
  UINTN                          PathLength;
  UINTN                          DirectoryLength;

  mBootDiagnosticFile = NULL;
  LoadedImage = NULL;
  Status = gBS->HandleProtocol (
                  ImageHandle,
                  &gEfiLoadedImageProtocolGuid,
                  (VOID **)&LoadedImage
                  );
  if (EFI_ERROR (Status) || LoadedImage == NULL ||
      LoadedImage->DeviceHandle == NULL) {
    return EFI_NOT_FOUND;
  }

  FileSystem = NULL;
  Status = gBS->HandleProtocol (
                  LoadedImage->DeviceHandle,
                  &gEfiSimpleFileSystemProtocolGuid,
                  (VOID **)&FileSystem
                  );
  if (EFI_ERROR (Status) || FileSystem == NULL) {
    DevicePath = DevicePathFromHandle (LoadedImage->DeviceHandle);
    if (DevicePath == NULL) {
      DEBUG ((DEBUG_ERROR, "[NA] Diagnostic log: image device has no device path; direct SimpleFileSystem lookup failed: %r\n", Status));
      return EFI_UNSUPPORTED;
    }

    FileSystemHandle = NULL;
    Status = gBS->LocateDevicePath (
                    &gEfiSimpleFileSystemProtocolGuid,
                    &DevicePath,
                    &FileSystemHandle
                    );
    if (EFI_ERROR (Status) || FileSystemHandle == NULL) {
      DEBUG ((DEBUG_ERROR, "[NA] Diagnostic log: no SimpleFileSystem handle matched the image device path: %r\n", Status));
      return Status;
    }

    Status = gBS->HandleProtocol (
                    FileSystemHandle,
                    &gEfiSimpleFileSystemProtocolGuid,
                    (VOID **)&FileSystem
                    );
    if (EFI_ERROR (Status) || FileSystem == NULL) {
      DEBUG ((DEBUG_ERROR, "[NA] Diagnostic log: matched filesystem handle has no protocol: %r\n", Status));
      return Status;
    }
  }

  Root = NULL;
  Status = FileSystem->OpenVolume (FileSystem, &Root);
  if (EFI_ERROR (Status) || Root == NULL) {
    DEBUG ((DEBUG_ERROR, "[NA] Diagnostic log: could not open matched filesystem volume: %r\n", Status));
    return Status;
  }

  Status = BootMenuDiagnosticOpenPath (Root, NA_BOOT_DIAGNOSTIC_INTERNAL_PATH);
  if (EFI_ERROR (Status) && (LoadedImage->FilePath != NULL)) {
    FilePathNode = NULL;
    for (Node = LoadedImage->FilePath;
         !IsDevicePathEnd (Node);
         Node = NextDevicePathNode (Node)) {
      if ((DevicePathType (Node) == MEDIA_DEVICE_PATH) &&
          (DevicePathSubType (Node) == MEDIA_FILEPATH_DP)) {
        FilePathNode = (FILEPATH_DEVICE_PATH *)Node;
      }
    }
    if (FilePathNode != NULL) {
      NodeLength = DevicePathNodeLength ((EFI_DEVICE_PATH_PROTOCOL *)FilePathNode);
      PathOffset = OFFSET_OF (FILEPATH_DEVICE_PATH, PathName);
      if ((NodeLength > PathOffset) &&
          (((NodeLength - PathOffset) % sizeof (CHAR16)) == 0)) {
        PathCapacity = (NodeLength - PathOffset) / sizeof (CHAR16);
        for (PathLength = 0; PathLength < PathCapacity; PathLength++) {
          if (FilePathNode->PathName[PathLength] == L'\0') {
            break;
          }
        }
        if ((PathLength > 0) && (PathLength < PathCapacity) &&
            (PathLength < ARRAY_SIZE (FilePath)) &&
            !EFI_ERROR (StrCpyS (
                          FilePath,
                          ARRAY_SIZE (FilePath),
                          FilePathNode->PathName
                          ))) {
          DirectoryLength = PathLength;
          while ((DirectoryLength > 0) && (FilePath[DirectoryLength - 1] != L'\\')) {
            DirectoryLength--;
          }
          if ((DirectoryLength > 0) &&
              (DirectoryLength + StrLen (NA_BOOT_DIAGNOSTIC_LOG_NAME) < ARRAY_SIZE (DiagnosticPath))) {
            FilePath[DirectoryLength] = L'\0';
            if (!EFI_ERROR (StrCpyS (DiagnosticPath, ARRAY_SIZE (DiagnosticPath), FilePath)) &&
                !EFI_ERROR (StrCatS (
                              DiagnosticPath,
                              ARRAY_SIZE (DiagnosticPath),
                              NA_BOOT_DIAGNOSTIC_LOG_NAME
                              ))) {
              Status = BootMenuDiagnosticOpenPath (Root, DiagnosticPath);
            }
          }
        }
      }
    }
  }

  (VOID)Root->Close (Root);
  if (EFI_ERROR (Status)) {
    mBootDiagnosticFile = NULL;
    return Status;
  }

  BootMenuDiagnosticWrite ("NA_DIAG: APP_ENTRY\r\n");
  return EFI_SUCCESS;
}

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
EFI_STATUS
BootMenuWriteText (
  IN CONST CHAR16  *Text
  )
{
  if (gST == NULL || gST->ConOut == NULL ||
      gST->ConOut->OutputString == NULL || Text == NULL) {
    return EFI_NOT_READY;
  }

  return gST->ConOut->OutputString (gST->ConOut, (CHAR16 *)Text);
}

STATIC
EFI_STATUS
BootMenuRender (
  IN UINTN  Selected
  )
{
  EFI_STATUS  Status;
  UINTN       Index;
  CONST CHAR16 *Items[NA_MENU_ITEM_COUNT] = {
    L"NA.firmware Diagnostics\r\n",
    L"Continue to Windows\r\n",
    L"Restart\r\n",
    L"Firmware Setup\r\n"
  };
  CONST CHAR16  *Header;
  CONST CHAR16  *Footer;

  if (gST == NULL || gST->ConOut == NULL ||
      gST->ConOut->OutputString == NULL ||
      gST->ConOut->SetCursorPosition == NULL) {
    return EFI_UNSUPPORTED;
  }

  Status = gST->ConOut->SetCursorPosition (gST->ConOut, 0, 0);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "[NA] Boot menu console cursor setup failed: %r\n", Status));
    return Status;
  }

  if (gST->ConOut->SetAttribute != NULL) {
    Status = gST->ConOut->SetAttribute (
                            gST->ConOut,
                            EFI_TEXT_ATTR (EFI_WHITE, EFI_BLACK)
                            );
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "[NA] Boot menu console attribute setup failed: %r\n", Status));
      return Status;
    }
  }

  Header = L"North Assembly | UEFI Boot Menu\r\n";
  Footer = L"\r\nUp/Down: select   Enter: run   Esc: return to firmware boot manager\r\n"
           L"If idle, control returns to the firmware boot manager in 10 seconds.\r\n";
  Status = BootMenuWriteText (Header);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "[NA] Boot menu console header output failed: %r\n", Status));
    return Status;
  }
  Status = BootMenuWriteText (L"Hardware initialization has already been performed by platform firmware.\r\n\r\n");
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "[NA] Boot menu console introduction output failed: %r\n", Status));
    return Status;
  }

  for (Index = 0; Index < NA_MENU_ITEM_COUNT; Index++) {
    Status = BootMenuWriteText ((Index == Selected) ? L"> " : L"  ");
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "[NA] Boot menu console selection output failed: %r\n", Status));
      return Status;
    }
    Status = BootMenuWriteText (Items[Index]);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "[NA] Boot menu console item output failed: %r\n", Status));
      return Status;
    }
  }
  Status = BootMenuWriteText (Footer);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "[NA] Boot menu console footer output failed: %r\n", Status));
    return Status;
  }

  DEBUG ((DEBUG_INFO, "[NA] UEFI boot menu rendered, selection=%u\n", Selected));
  DEBUG ((DEBUG_INFO, "[NA] UEFI boot menu rendered through firmware text console without clearing the screen\n"));
  return EFI_SUCCESS;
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
  BOOLEAN        InitialWait;

  if ((SystemTable == NULL) || (SystemTable->BootServices == NULL) ||
      (SystemTable->RuntimeServices == NULL) || (SystemTable->ConIn == NULL) ||
      (SystemTable->ConOut == NULL)) {
    return EFI_NOT_READY;
  }

  DEBUG ((DEBUG_INFO, "[NA] UEFI boot menu started\n"));
  Status = BootMenuDiagnosticOpen (ImageHandle);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_WARN, "[NA] Boot diagnostic log unavailable: %r\n", Status));
  } else {
    DEBUG ((DEBUG_INFO, "[NA] Boot diagnostic log opened beside the EFI application\n"));
  }
  BootMenuDiagnosticWriteStatus ("APP_ENTRY", EFI_SUCCESS);
  RenderStatus = EFI_SUCCESS;

  Selected = NaMenuContinueWindows;
  InitialWait = TRUE;
  for (;;) {
    RenderStatus = BootMenuRender (Selected);
    BootMenuDiagnosticWriteStatus ("MENU_RENDER", RenderStatus);
    if (EFI_ERROR (RenderStatus)) {
      DEBUG ((DEBUG_ERROR, "[NA] Boot menu text rendering failed; returning to firmware boot manager: %r\n", RenderStatus));
      BootMenuDiagnosticWriteStatus ("RETURN_RENDER_ERROR", RenderStatus);
      BootMenuDiagnosticClose ();
      return RenderStatus;
    }
    if (InitialWait) {
      BootMenuDiagnosticWrite ("NA_DIAG: INPUT_WAIT_BEGIN\r\n");
      Status = UiInputWaitKeyTimeout (&Key, NA_MENU_AUTO_BOOT_TIMEOUT_100NS);
      InitialWait = FALSE;
      if (Status == EFI_TIMEOUT) {
        DEBUG ((DEBUG_WARN, "[NA] Boot menu inactivity timeout; returning to firmware boot manager\n"));
        BootMenuDiagnosticWrite ("NA_DIAG: INPUT_TIMEOUT_RETURN_BDS\r\n");
        BootMenuDiagnosticClose ();
        return EFI_ABORTED;
      }
    } else {
      Status = BootMenuWaitForKey (&Key);
    }
    BootMenuDiagnosticWriteStatus ("INPUT_WAIT", Status);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "[NA] Boot menu input failed: %r\n", Status));
      BootMenuDiagnosticWriteStatus ("RETURN_INPUT_ERROR", Status);
      BootMenuDiagnosticClose ();
      return Status;
    }
    {
      CHAR8  KeyMessage[80];

      AsciiSPrint (
        KeyMessage,
        sizeof (KeyMessage),
        "NA_DIAG: KEY scan=%u unicode=%u\r\n",
        Key.ScanCode,
        Key.UnicodeChar
        );
      BootMenuDiagnosticWrite (KeyMessage);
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
      BootMenuDiagnosticWrite ("NA_DIAG: ESC_RETURN_BDS\r\n");
      BootMenuDiagnosticClose ();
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
        BootMenuDiagnosticWrite ("NA_DIAG: DIAGNOSTICS_BEGIN\r\n");
        Status = WSFirmwarePostAppEntryPoint (ImageHandle, SystemTable);
        BootMenuDiagnosticWriteStatus ("DIAGNOSTICS_RETURN", Status);
        if (EFI_ERROR (Status)) {
          BootMenuWaitAfterError (Status);
        }
        break;

      case NaMenuContinueWindows:
        DEBUG ((DEBUG_INFO, "[NA] UEFI boot menu selected Windows handoff\n"));
        BootMenuDiagnosticWrite ("NA_DIAG: WINDOWS_HANDOFF_BEGIN\r\n");
        Status = BootMenuContinueToWindows ();
        BootMenuDiagnosticWriteStatus ("WINDOWS_HANDOFF_RETURN", Status);
        BootMenuWaitAfterError (Status);
        break;

      case NaMenuRestart:
        DEBUG ((DEBUG_INFO, "[NA] UEFI boot menu selected restart\n"));
        BootMenuDiagnosticWrite ("NA_DIAG: RESET_REQUEST\r\n");
        gRT->ResetSystem (EfiResetCold, EFI_SUCCESS, 0, NULL);
        Status = EFI_DEVICE_ERROR;
        BootMenuWaitAfterError (Status);
        break;

      case NaMenuFirmwareSetup:
        DEBUG ((DEBUG_INFO, "[NA] UEFI boot menu selected firmware setup\n"));
        BootMenuDiagnosticWrite ("NA_DIAG: FIRMWARE_SETUP_BEGIN\r\n");
        Status = BootMenuRequestFirmwareSetup ();
        BootMenuDiagnosticWriteStatus ("FIRMWARE_SETUP_RETURN", Status);
        BootMenuWaitAfterError (Status);
        break;

      default:
        BootMenuDiagnosticWrite ("NA_DIAG: INVALID_MENU_SELECTION\r\n");
        BootMenuDiagnosticClose ();
        return EFI_COMPROMISED_DATA;
    }
  }
}
