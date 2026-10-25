/** @file
 *  DXE bootstrap for the North Assembly POST application.
 *
 *  This scheduler is for the QEMU/OVMF image only. It is not an installable
 *  MSI firmware module and must not be used to modify OEM firmware.
 *
 *  The DXE driver only registers the POST application and requests it through
 *  BootNext. The interactive checks themselves run later as a UEFI
 *  application, after BDS has connected the system consoles.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Guid/GlobalVariable.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DevicePathLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootManagerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/DevicePath.h>
#include <Protocol/FirmwareVolume2.h>

#include "WSFirmwareCore.h"

#define NA_POST_OPTION_VARIABLE  L"PostAppBootOption"
#define NA_POST_BOOT_OPTION_MIN  0xF000
#define NA_POST_BOOT_OPTION_MAX  0xFFFE

STATIC EFI_GUID mNaPostApplicationFileGuid = {
  0xD0E6C499, 0xAE09, 0x4B9E,
  { 0xBB, 0x55, 0x46, 0xC1, 0x5E, 0x3F, 0xBA, 0x31 }
};

STATIC
EFI_STATUS
CoreReadPostOptionNumber (
  OUT UINT16  *OptionNumber,
  OUT BOOLEAN *Present
  )
{
  EFI_STATUS Status;
  UINTN      DataSize;

  if (OptionNumber == NULL || Present == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *OptionNumber = 0;
  *Present = FALSE;
  DataSize = 0;
  Status = gRT->GetVariable (
                  NA_POST_OPTION_VARIABLE,
                  &gNaFirmwareVendorGuid,
                  NULL,
                  &DataSize,
                  NULL
                  );
  if (Status == EFI_NOT_FOUND) {
    return EFI_SUCCESS;
  }
  if (Status != EFI_BUFFER_TOO_SMALL && EFI_ERROR (Status)) {
    return Status;
  }
  if (DataSize != sizeof (*OptionNumber)) {
    return EFI_COMPROMISED_DATA;
  }

  DataSize = sizeof (*OptionNumber);
  Status = gRT->GetVariable (
                  NA_POST_OPTION_VARIABLE,
                  &gNaFirmwareVendorGuid,
                  NULL,
                  &DataSize,
                  OptionNumber
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }
  if (DataSize != sizeof (*OptionNumber)) {
    return EFI_COMPROMISED_DATA;
  }

  *Present = TRUE;
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
CoreFindFreePostOptionNumber (
  OUT UINT16 *OptionNumber
  )
{
  EFI_STATUS Status;
  UINTN      DataSize;
  UINT32     Number;
  CHAR16     VariableName[16];

  if (OptionNumber == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  for (Number = NA_POST_BOOT_OPTION_MAX; Number >= NA_POST_BOOT_OPTION_MIN; Number--) {
    UnicodeSPrint (
      VariableName,
      sizeof (VariableName),
      L"Boot%04X",
      Number
      );
    DataSize = 0;
    Status = gRT->GetVariable (
                    VariableName,
                    &gEfiGlobalVariableGuid,
                    NULL,
                    &DataSize,
                    NULL
                    );
    if (Status == EFI_NOT_FOUND) {
      *OptionNumber = (UINT16)Number;
      return EFI_SUCCESS;
    }
    if (Status != EFI_BUFFER_TOO_SMALL && EFI_ERROR (Status)) {
      return Status;
    }
  }

  return EFI_OUT_OF_RESOURCES;
}

/**
  Check whether a Boot#### variable is an active load option for our POST app.

  The private option-number variable is only a hint. Never trust it without
  checking that the corresponding load option actually points at the POST FV
  file; otherwise a stale/corrupt variable could redirect BootNext to a disk
  or another vendor's boot entry.
**/
STATIC
EFI_STATUS
CoreIsPostBootOption (
  IN  UINT16   OptionNumber,
  OUT BOOLEAN  *Matches
  )
{
  EFI_STATUS                 Status;
  UINTN                      DataSize;
  UINT8                      *LoadOption;
  UINT32                     Attributes;
  UINT16                     FilePathListLength;
  UINTN                      DescriptionOffset;
  UINTN                      FilePathOffset;
  UINTN                      FilePathEnd;
  UINTN                      Offset;
  UINT16                     NodeLength;
  BOOLEAN                    FoundFile;
  BOOLEAN                    FoundEnd;
  EFI_GUID                   FileGuid;
  MEDIA_FW_VOL_FILEPATH_DEVICE_PATH  *FileNode;
  CHAR16                     VariableName[16];

  if (Matches == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *Matches = FALSE;
  FoundFile = FALSE;
  FoundEnd = FALSE;
  UnicodeSPrint (
    VariableName,
    sizeof (VariableName),
    L"Boot%04X",
    OptionNumber
    );

  DataSize = 0;
  Status = gRT->GetVariable (
                  VariableName,
                  &gEfiGlobalVariableGuid,
                  NULL,
                  &DataSize,
                  NULL
                  );
  if (Status == EFI_NOT_FOUND) {
    return EFI_SUCCESS;
  }
  if (Status != EFI_BUFFER_TOO_SMALL || DataSize < 8) {
    return EFI_ERROR (Status) ? Status : EFI_SUCCESS;
  }

  LoadOption = NULL;
  Status = gBS->AllocatePool (EfiBootServicesData, DataSize, (VOID **)&LoadOption);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = gRT->GetVariable (
                  VariableName,
                  &gEfiGlobalVariableGuid,
                  NULL,
                  &DataSize,
                  LoadOption
                  );
  if (EFI_ERROR (Status)) {
    gBS->FreePool (LoadOption);
    return Status;
  }

  *Matches = FALSE;
  if (DataSize < 8) {
    gBS->FreePool (LoadOption);
    return EFI_SUCCESS;
  }

  CopyMem (&Attributes, LoadOption, sizeof (Attributes));
  CopyMem (&FilePathListLength, LoadOption + sizeof (Attributes), sizeof (FilePathListLength));
  if ((Attributes & LOAD_OPTION_ACTIVE) == 0 || FilePathListLength < sizeof (EFI_DEVICE_PATH_PROTOCOL)) {
    gBS->FreePool (LoadOption);
    return EFI_SUCCESS;
  }

  // EFI_LOAD_OPTION is Attributes + FilePathListLength + a NUL-terminated
  // UTF-16 description, followed by the device path and optional data.
  DescriptionOffset = sizeof (Attributes) + sizeof (FilePathListLength);
  FilePathOffset = DescriptionOffset;
  while (FilePathOffset + sizeof (CHAR16) <= DataSize) {
    CHAR16 Character;
    CopyMem (&Character, LoadOption + FilePathOffset, sizeof (Character));
    FilePathOffset += sizeof (Character);
    if (Character == L'\0') {
      break;
    }
  }

  if (FilePathOffset > DataSize || FilePathOffset - DescriptionOffset < sizeof (CHAR16) ||
      FilePathListLength > DataSize - FilePathOffset) {
    gBS->FreePool (LoadOption);
    return EFI_SUCCESS;
  }

  FilePathEnd = FilePathOffset + FilePathListLength;
  Offset = FilePathOffset;
  while (Offset < FilePathEnd) {
    EFI_DEVICE_PATH_PROTOCOL *Node;

    if (FilePathEnd - Offset < sizeof (EFI_DEVICE_PATH_PROTOCOL)) {
      break;
    }

    Node = (EFI_DEVICE_PATH_PROTOCOL *)(LoadOption + Offset);
    CopyMem (&NodeLength, Node->Length, sizeof (NodeLength));
    if (NodeLength < sizeof (EFI_DEVICE_PATH_PROTOCOL) || NodeLength > FilePathEnd - Offset) {
      break;
    }

    if (Node->Type == MEDIA_DEVICE_PATH && Node->SubType == MEDIA_PIWG_FW_FILE_DP &&
        NodeLength == sizeof (MEDIA_FW_VOL_FILEPATH_DEVICE_PATH)) {
      FileNode = (MEDIA_FW_VOL_FILEPATH_DEVICE_PATH *)Node;
      CopyMem (&FileGuid, &FileNode->FvFileName, sizeof (FileGuid));
      if (CompareGuid (&FileGuid, &mNaPostApplicationFileGuid)) {
        FoundFile = TRUE;
      }
    }

    Offset += NodeLength;
    if (Node->Type == END_DEVICE_PATH_TYPE && Node->SubType == END_ENTIRE_DEVICE_PATH_SUBTYPE) {
      FoundEnd = (Offset == FilePathEnd);
      break;
    }
  }

  *Matches = FoundFile && FoundEnd;
  gBS->FreePool (LoadOption);
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
CoreLocatePostApplicationPath (
  OUT EFI_DEVICE_PATH_PROTOCOL **FilePath
  )
{
  EFI_STATUS                       Status;
  EFI_HANDLE                      *FvHandles;
  UINTN                            FvHandleCount;
  UINTN                            Index;
  EFI_FIRMWARE_VOLUME2_PROTOCOL   *FirmwareVolume;
  VOID                            *FileBuffer;
  UINTN                            BufferSize;
  EFI_FV_FILETYPE                  FileType;
  EFI_FV_FILE_ATTRIBUTES           FileAttributes;
  UINT32                           AuthenticationStatus;
  MEDIA_FW_VOL_FILEPATH_DEVICE_PATH FileNode;
  EFI_DEVICE_PATH_PROTOCOL        *FvDevicePath;

  if (FilePath == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *FilePath = NULL;
  FvHandles = NULL;
  FvHandleCount = 0;
  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiFirmwareVolume2ProtocolGuid,
                  NULL,
                  &FvHandleCount,
                  &FvHandles
                  );
  if (EFI_ERROR (Status) || FvHandles == NULL) {
    return EFI_ERROR (Status) ? Status : EFI_NOT_FOUND;
  }

  EfiInitializeFwVolDevicepathNode (&FileNode, &mNaPostApplicationFileGuid);
  for (Index = 0; Index < FvHandleCount; Index++) {
    FirmwareVolume = NULL;
    Status = gBS->HandleProtocol (
                    FvHandles[Index],
                    &gEfiFirmwareVolume2ProtocolGuid,
                    (VOID **)&FirmwareVolume
                    );
    if (EFI_ERROR (Status) || FirmwareVolume == NULL) {
      continue;
    }

    FileBuffer = NULL;
    BufferSize = 0;
    Status = FirmwareVolume->ReadFile (
                              FirmwareVolume,
                              &mNaPostApplicationFileGuid,
                              &FileBuffer,
                              &BufferSize,
                              &FileType,
                              &FileAttributes,
                              &AuthenticationStatus
                              );
    if (FileBuffer != NULL) {
      FreePool (FileBuffer);
    }
    if (EFI_ERROR (Status)) {
      continue;
    }

    FvDevicePath = DevicePathFromHandle (FvHandles[Index]);
    if (FvDevicePath == NULL) {
      continue;
    }

    *FilePath = AppendDevicePathNode (
                  FvDevicePath,
                  (EFI_DEVICE_PATH_PROTOCOL *)&FileNode
                  );
    if (*FilePath != NULL) {
      FreePool (FvHandles);
      return EFI_SUCCESS;
    }
  }

  FreePool (FvHandles);
  return EFI_NOT_FOUND;
}

STATIC
EFI_STATUS
CoreCreatePostBootOption (
  IN UINT16 OptionNumber
  )
{
  EFI_STATUS                         Status;
  EFI_BOOT_MANAGER_LOAD_OPTION       Option;
  EFI_DEVICE_PATH_PROTOCOL          *DevicePath;
  CHAR16                             VariableName[16];

  ZeroMem (&Option, sizeof (Option));
  DevicePath = NULL;
  Status = CoreLocatePostApplicationPath (&DevicePath);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = EfiBootManagerInitializeLoadOption (
             &Option,
             OptionNumber,
             LoadOptionTypeBoot,
             LOAD_OPTION_ACTIVE,
             L"North Assembly POST",
             DevicePath,
             NULL,
             0
             );
  FreePool (DevicePath);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = EfiBootManagerLoadOptionToVariable (&Option);
  EfiBootManagerFreeLoadOption (&Option);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  UnicodeSPrint (
    VariableName,
    sizeof (VariableName),
    L"Boot%04X",
    OptionNumber
    );
  DEBUG ((DEBUG_INFO, "[NA] Registered POST application as %s\n", VariableName));
  return EFI_SUCCESS;
}

STATIC
EFI_STATUS
CoreEnsurePostBootOption (
  OUT UINT16 *OptionNumber
  )
{
  EFI_STATUS Status;
  BOOLEAN    Present;
  BOOLEAN    Matches;
  UINT16     Number;
  UINT32     Attributes;

  if (OptionNumber == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Status = CoreReadPostOptionNumber (&Number, &Present);
  if (Status == EFI_COMPROMISED_DATA) {
    // The private cache is recoverable. Rebuild it instead of silently
    // skipping POST because an old NVRAM value has the wrong size.
    Present = FALSE;
    Status = EFI_SUCCESS;
  }
  if (EFI_ERROR (Status)) {
    return Status;
  }

  if (Present) {
    Status = CoreIsPostBootOption (Number, &Matches);
    if (EFI_ERROR (Status)) {
      return Status;
    }
    if (Matches) {
      *OptionNumber = Number;
      return EFI_SUCCESS;
    }
  }

  if (!Present || !Matches) {
    Status = CoreFindFreePostOptionNumber (&Number);
    if (EFI_ERROR (Status)) {
      return Status;
    }
  }

  Status = CoreCreatePostBootOption (Number);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Attributes = EFI_VARIABLE_NON_VOLATILE |
               EFI_VARIABLE_BOOTSERVICE_ACCESS |
               EFI_VARIABLE_RUNTIME_ACCESS;
  Status = gRT->SetVariable (
                  NA_POST_OPTION_VARIABLE,
                  &gNaFirmwareVendorGuid,
                  Attributes,
                  sizeof (Number),
                  &Number
                  );
  if (!EFI_ERROR (Status)) {
    *OptionNumber = Number;
  }
  return Status;
}

STATIC
EFI_STATUS
CoreRequestPostOnNextBoot (
  IN UINT16 OptionNumber
  )
{
  EFI_STATUS Status;
  UINTN      DataSize;
  UINT16     BootNext;
  UINT32     Attributes;

  DataSize = sizeof (BootNext);
  Status = gRT->GetVariable (
                  EFI_BOOT_NEXT_VARIABLE_NAME,
                  &gEfiGlobalVariableGuid,
                  &Attributes,
                  &DataSize,
                  &BootNext
                  );
  if (!EFI_ERROR (Status)) {
    // Preserve a one-shot boot request explicitly made by the operator.
    return (DataSize == sizeof (BootNext)) ? EFI_SUCCESS : EFI_COMPROMISED_DATA;
  }
  if (Status == EFI_BUFFER_TOO_SMALL) {
    return EFI_COMPROMISED_DATA;
  }
  if (Status != EFI_NOT_FOUND) {
    return Status;
  }

  Attributes = EFI_VARIABLE_NON_VOLATILE |
               EFI_VARIABLE_BOOTSERVICE_ACCESS |
               EFI_VARIABLE_RUNTIME_ACCESS;
  return gRT->SetVariable (
                EFI_BOOT_NEXT_VARIABLE_NAME,
                &gEfiGlobalVariableGuid,
                Attributes,
                sizeof (OptionNumber),
                &OptionNumber
                );
}

EFI_STATUS
EFIAPI
WSFirmwareCoreEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS Status;
  UINT16     OptionNumber;

  (VOID)ImageHandle;
  if (SystemTable == NULL ||
      SystemTable->BootServices == NULL ||
      SystemTable->RuntimeServices == NULL) {
    return EFI_NOT_READY;
  }

  Status = CoreEnsurePostBootOption (&OptionNumber);
  if (!EFI_ERROR (Status)) {
    Status = CoreRequestPostOnNextBoot (OptionNumber);
  }
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "[NA] Could not schedule POST application: %r\n", Status));
    // A driver-entry failure is reported to DXE, but does not stop the
    // platform's normal boot path. Do not disguise a missing POST as success.
    return Status;
  }

  return EFI_SUCCESS;
}
