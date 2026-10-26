/** @file North Assembly automatic POST and Windows handoff application. */
#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiApplicationEntryPoint.h>
#include <Library/UefiBootManagerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/DevicePath.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/SimpleFileSystem.h>

#include "WSFirmwarePostApp.h"

#define NA_BOOT_DIAGNOSTIC_LOG_NAME     L"boot-diagnostic.log"
#define NA_BOOT_DIAGNOSTIC_PATH_CHARS   512
#define NA_BOOT_DIAGNOSTIC_MAX_BYTES    4096
#define NA_BOOT_DIAGNOSTIC_INTERNAL_PATH L"\\EFI\\NorthAssembly\\boot-diagnostic.log"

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

EFI_STATUS
EFIAPI
WSFirmwareBootMenuEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS     Status;
  EFI_INPUT_KEY  Key;

  if ((SystemTable == NULL) || (SystemTable->BootServices == NULL) ||
      (SystemTable->RuntimeServices == NULL) || (SystemTable->ConIn == NULL) ||
      (SystemTable->ConOut == NULL)) {
    return EFI_NOT_READY;
  }

  DEBUG ((DEBUG_INFO, "[NA] Automatic NA startup sequence started\n"));
  Status = BootMenuDiagnosticOpen (ImageHandle);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_WARN, "[NA] Boot diagnostic log unavailable: %r\n", Status));
  } else {
    DEBUG ((DEBUG_INFO, "[NA] Boot diagnostic log opened beside the EFI application\n"));
  }
  BootMenuDiagnosticWriteStatus ("APP_ENTRY", EFI_SUCCESS);
  BootMenuDiagnosticWrite ("NA_DIAG: AUTO_POST_BEGIN\r\n");
  Status = WSFirmwarePostAppAutomaticEntryPoint (ImageHandle, SystemTable);
  BootMenuDiagnosticWriteStatus ("AUTO_POST_RETURN", Status);
  if (!EFI_ERROR (Status)) {
    DEBUG ((DEBUG_INFO, "[NA] Automatic POST complete; attempting Windows Boot Manager\n"));
    BootMenuDiagnosticWrite ("NA_DIAG: AUTO_WINDOWS_BEGIN\r\n");
    Status = BootMenuContinueToWindows ();
    BootMenuDiagnosticWriteStatus ("AUTO_WINDOWS_RETURN", Status);
  }

  DEBUG ((DEBUG_ERROR, "[NA] Automatic startup could not continue to Windows: %r\n", Status));
  Print (L"\nNA Firmware could not start Windows: %r\n", Status);
  Print (L"Press W to retry Windows Boot Manager, or Esc to continue firmware boot.\n");
  for (;;) {
    Status = BootMenuWaitForKey (&Key);
    if (EFI_ERROR (Status)) {
      BootMenuDiagnosticWriteStatus ("RECOVERY_INPUT_ERROR", Status);
      BootMenuDiagnosticClose ();
      return Status;
    }
    if ((Key.ScanCode == SCAN_ESC) || (Key.UnicodeChar == 0x1B)) {
      DEBUG ((DEBUG_WARN, "[NA] Recovery requested return to firmware boot manager\n"));
      BootMenuDiagnosticWrite ("NA_DIAG: RECOVERY_RETURN_BDS\r\n");
      BootMenuDiagnosticClose ();
      return EFI_SUCCESS;
    }
    if ((Key.UnicodeChar == L'w') || (Key.UnicodeChar == L'W')) {
      BootMenuDiagnosticWrite ("NA_DIAG: RECOVERY_WINDOWS_RETRY\r\n");
      Status = BootMenuContinueToWindows ();
      BootMenuDiagnosticWriteStatus ("RECOVERY_WINDOWS_RETURN", Status);
      if (!EFI_ERROR (Status)) {
        Status = EFI_ABORTED;
      }
      Print (L"\nWindows Boot Manager returned: %r\n", Status);
    }
  }
}
