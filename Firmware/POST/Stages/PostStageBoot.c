/** @file WS.firmware POST stage module. */
#include <Uefi.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/DebugLib.h>
#include <Library/PrintLib.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/SimpleFileSystem.h>
#include <Protocol/DevicePath.h>
#include <Guid/GlobalVariable.h>
#include "WsPostManager.h"
#include "PostDisplay.h"
#include "PostStages.h"
#include "PostStagesCommon.h"

///
/// Maximum BOOT#### entries inspected.
///
#define WS_MAX_BOOT_OPTIONS  64
#define WS_BOOT_ORDER_READ_ATTEMPTS  3
#define WS_BOOT_ORDER_HEADROOM       (8 * sizeof (UINT16))

/**
  Count volumes that expose a file system, i.e. that could carry a bootloader.

  @param[out] FilesystemCount  Receives the number of file system handles.

  @retval EFI_SUCCESS  Count completed (zero is a valid count).
**/
STATIC
EFI_STATUS
PostBootCountFilesystems (
  OUT UINTN  *FilesystemCount
  )
{
  EFI_STATUS Status;
  UINTN      HandleCount;
  EFI_HANDLE *HandleBuffer;

  *FilesystemCount = 0;
  HandleCount = 0;
  HandleBuffer = NULL;

  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiSimpleFileSystemProtocolGuid,
                  NULL,
                  &HandleCount,
                  &HandleBuffer
                  );
  if (Status == EFI_NOT_FOUND) {
    return EFI_SUCCESS;
  }

  if (EFI_ERROR (Status)) {
    return Status;
  }

  if (HandleBuffer == NULL) {
    return (HandleCount == 0) ? EFI_SUCCESS : EFI_COMPROMISED_DATA;
  }

  *FilesystemCount = HandleCount;
  gBS->FreePool (HandleBuffer);
  return EFI_SUCCESS;
}

/**
  Read and validate the BootOrder variable.

  @param[out] BootOrder   Receives the allocated boot order array (caller frees).
  @param[out] BootCount   Receives the number of entries.
  @param[out] Present     Receives TRUE when BootOrder exists.

  @retval EFI_SUCCESS            Inspected successfully.
  @retval EFI_OUT_OF_RESOURCES   Allocation failed.
**/
STATIC
EFI_STATUS
PostBootReadOrder (
  OUT UINT16  **BootOrder,
  OUT UINTN   *BootCount,
  OUT BOOLEAN *Present
  )
{
  EFI_STATUS Status;
  UINTN      VarSize;
  UINTN      AllocationSize;
  UINTN      Attempt;
  EFI_GUID   EfiGlobalVariable = EFI_GLOBAL_VARIABLE;

  *BootOrder  = NULL;
  *BootCount  = 0;
  *Present    = FALSE;

  for (Attempt = 0; Attempt < WS_BOOT_ORDER_READ_ATTEMPTS; Attempt++) {
    VarSize = 0;
    Status = gRT->GetVariable (L"BootOrder", &EfiGlobalVariable, NULL, &VarSize, NULL);
    if (Status == EFI_NOT_FOUND) {
      return EFI_SUCCESS;
    }

    // BUFFER_TOO_SMALL is the normal size-query result and must be handled
    // before EFI_ERROR(), because UEFI classifies it as an error status.
    if (Status == EFI_SUCCESS && VarSize == 0) {
      *Present = TRUE;
      return EFI_COMPROMISED_DATA;
    }
    if (Status != EFI_BUFFER_TOO_SMALL) {
      return EFI_ERROR (Status) ? Status : EFI_COMPROMISED_DATA;
    }
    if (VarSize == 0 || VarSize > MAX_UINTN - WS_BOOT_ORDER_HEADROOM) {
      *Present = TRUE;
      return EFI_COMPROMISED_DATA;
    }

    AllocationSize = VarSize + WS_BOOT_ORDER_HEADROOM;
    Status = gBS->AllocatePool (EfiBootServicesData, AllocationSize, (VOID **)BootOrder);
    if (EFI_ERROR (Status)) {
      return Status;
    }

    VarSize = AllocationSize;
    Status = gRT->GetVariable (L"BootOrder", &EfiGlobalVariable, NULL, &VarSize, *BootOrder);
    if (Status == EFI_BUFFER_TOO_SMALL) {
      gBS->FreePool (*BootOrder);
      *BootOrder = NULL;
      continue;
    }
    if (Status == EFI_NOT_FOUND) {
      gBS->FreePool (*BootOrder);
      *BootOrder = NULL;
      return EFI_SUCCESS;
    }
    if (EFI_ERROR (Status)) {
      gBS->FreePool (*BootOrder);
      *BootOrder = NULL;
      return Status;
    }

    if (VarSize == 0 || (VarSize % sizeof (UINT16)) != 0) {
      gBS->FreePool (*BootOrder);
      *BootOrder = NULL;
      *Present = TRUE;
      return EFI_COMPROMISED_DATA;
    }

    *BootCount = VarSize / sizeof (UINT16);
    *Present   = TRUE;
    return EFI_SUCCESS;
  }

  return EFI_NOT_READY;
}

/**
  Extract the description string from a BOOT#### variable.

  @param[in]      BootOption  Raw variable contents.
  @param[in]      OptionSize  Size of BootOption in bytes.
  @param[out]     Description Receives the description (caller-sized, >= 64).
  @param[in]      DescChars   Capacity of Description in CHAR16 units.

  @retval TRUE   Description extracted.
  @retval FALSE  Variable malformed or empty.
**/
STATIC
BOOLEAN
PostBootExtractDescription (
  IN  CONST UINT8  *BootOption,
  IN  UINTN        OptionSize,
  OUT CHAR16       *Description,
  IN  UINTN        DescChars
  )
{
  UINT16  FilePathSize;
  UINT32  LoadAttributes;
  CONST CHAR16 *Desc;
  UINTN   DescMax;
  UINTN   DescLen;
  UINTN   CopyChars;
  UINTN   PathStart;
  UINTN   PathEnd;
  BOOLEAN DescriptionTerminated;

  Description[0] = L'\0';

  if (BootOption == NULL || OptionSize < 6 || DescChars < 2) {
    return FALSE;
  }

  CopyMem (&LoadAttributes, BootOption, sizeof (LoadAttributes));
  CopyMem (&FilePathSize, BootOption + 4, sizeof (UINT16));
  if ((LoadAttributes & LOAD_OPTION_ACTIVE) == 0 || FilePathSize < sizeof (EFI_DEVICE_PATH_PROTOCOL) ||
      FilePathSize > OptionSize - 6) {
    return FALSE;
  }

  //
  // EFI_LOAD_OPTION stores Attributes(4) + FilePathListLength(2) followed
  // by the NUL-terminated Description; the FilePathList comes after it.
  // The description therefore starts at offset 6 and can occupy at most
  // (total - 6 - FilePathListLength) bytes.
  //
  Desc    = (CONST CHAR16 *)(BootOption + 6);
  DescMax = (OptionSize - 6 - FilePathSize) / sizeof (CHAR16);
  DescLen = 0;
  DescriptionTerminated = FALSE;
  while (DescLen < DescMax && Desc[DescLen] != L'\0') {
    DescLen++;
  }
  if (DescLen < DescMax) {
    DescriptionTerminated = TRUE;
  }

  if (!DescriptionTerminated || DescLen == 0) {
    return FALSE;
  }

  PathStart = 6 + (DescLen + 1) * sizeof (CHAR16);
  PathEnd = PathStart + FilePathSize;
  if (PathEnd > OptionSize) {
    return FALSE;
  }

  // Validate the device path nodes and require an end-entire marker exactly
  // at the declared end of FilePathList before accepting this boot option.
  {
    UINTN   Offset;
    BOOLEAN EndFound;

    Offset = PathStart;
    EndFound = FALSE;
    while (Offset < PathEnd) {
      UINT8  NodeType;
      UINT8  NodeSubType;
      UINT16 NodeLength;

      if (PathEnd - Offset < sizeof (EFI_DEVICE_PATH_PROTOCOL)) {
        return FALSE;
      }
      NodeType = BootOption[Offset];
      NodeSubType = BootOption[Offset + 1];
      CopyMem (&NodeLength, BootOption + Offset + 2, sizeof (NodeLength));
      if (NodeLength < sizeof (EFI_DEVICE_PATH_PROTOCOL) || NodeLength > PathEnd - Offset) {
        return FALSE;
      }

      Offset += NodeLength;
      if (NodeType == END_DEVICE_PATH_TYPE) {
        if (NodeLength != sizeof (EFI_DEVICE_PATH_PROTOCOL)) {
          return FALSE;
        }
        if (NodeSubType == END_ENTIRE_DEVICE_PATH_SUBTYPE) {
          EndFound = (Offset == PathEnd);
          break;
        }
        if (NodeSubType != END_INSTANCE_DEVICE_PATH_SUBTYPE) {
          return FALSE;
        }
      }
    }

    if (!EndFound) {
      return FALSE;
    }
  }

  CopyChars = (DescLen < DescChars - 1) ? DescLen : DescChars - 1;
  CopyMem (Description, Desc, CopyChars * sizeof (CHAR16));
  Description[CopyChars] = L'\0';
  return TRUE;
}

EFI_STATUS
EFIAPI
PostExecBoot (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  UINT64     StartUs;
  EFI_STATUS Status;
  UINT16     *BootOrder;
  UINTN      BootCount;
  BOOLEAN    OrderPresent;
  UINTN      FsCount;
  UINTN      ValidCount;
  UINTN      InvalidCount;
  UINTN      Index;
  BOOLEAN    Truncated;
  CHAR16     VarName[16];
  CHAR16     Detail[WS_POST_DETAIL_MAX];
  CHAR16     DescBuf[64];
  EFI_GUID   EfiGlobalVariable = EFI_GLOBAL_VARIABLE;

  StartUs     = PostGetTimeUs ();

  if (Record == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  BootOrder   = NULL;
  BootCount   = 0;
  OrderPresent = FALSE;
  FsCount     = 0;
  ValidCount  = 0;
  InvalidCount = 0;
  Truncated   = FALSE;

  PostDisplayDetail (L"Inspecting boot configuration", L"...");

  Status = PostBootCountFilesystems (&FsCount);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_WARN, "[NA] File system enumeration failed: %r\n", Status));
    Record->Stage = PostStageBoot;
    Record->Result = PostResultWarning;
    Record->StatusCode = Status;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    UnicodeSPrint (Record->Detail, sizeof (Record->Detail), L"File system enumeration failed: %r", Status);
    return EFI_SUCCESS;
  }
  PostDisplayDetailInt (L"Bootable Volumes", FsCount);

  Status = PostBootReadOrder (&BootOrder, &BootCount, &OrderPresent);
  if (Status == EFI_COMPROMISED_DATA) {
    DEBUG ((DEBUG_ERROR, "[NA] BootOrder is malformed (size/count=%lu)\n", BootCount));
    Record->Stage      = PostStageBoot;
    Record->Result     = PostResultError;
    Record->StatusCode = EFI_COMPROMISED_DATA;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    return EFI_SUCCESS;
  }
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "[NA] BootOrder read failed: %r\n", Status));
    Record->Stage      = PostStageBoot;
    Record->Result     = PostResultWarning;
    Record->StatusCode = Status;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    UnicodeSPrint (Record->Detail, sizeof (Record->Detail), L"BootOrder could not be read: %r", Status);
    return EFI_SUCCESS;
  }

  if (!OrderPresent) {
    //
    // POST runs at EndOfDxe, before BDS has enumerated boot options. Absence of
    // BootOrder here is normal on a freshly provisioned platform, not a fault.
    //
    PostDisplayDetail (L"Boot Order", L"NOT YET ENUMERATED");
    UnicodeSPrint (Detail, sizeof (Detail), L"%lu bootable volume(s)", FsCount);
    UnicodeSPrint (Record->Detail, sizeof (Record->Detail), L"%s", Detail);

    Record->Stage      = PostStageBoot;
    Record->Result     = (FsCount > 0) ? PostResultPass : PostResultUnavailable;
    Record->StatusCode = EFI_SUCCESS;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    return EFI_SUCCESS;
  }

  //
  // Display BootOrder.
  //
  {
    CHAR16 OrderStr[64];
    UINTN  Pos = 0;
    OrderStr[0] = L'\0';
    for (Index = 0; Index < BootCount && Pos < 60; Index++) {
      Pos += UnicodeSPrint (
               OrderStr + Pos,
               sizeof (OrderStr) - Pos * sizeof (CHAR16),
               L"%s%04X",
               Index > 0 ? L"," : L"",
               BootOrder[Index]
               );
    }
    PostDisplayDetail (L"Boot Order", OrderStr);
  }

  PostDisplayDetailInt (L"Boot Options", BootCount);

  for (Index = 0; Index < BootCount && Index < WS_MAX_BOOT_OPTIONS; Index++) {
    UINT8 *BootOption = NULL;
    UINTN  OptionSize = 0;

    UnicodeSPrint (VarName, sizeof (VarName), L"Boot%04X", BootOrder[Index]);

    OptionSize = 0;
    Status = gRT->GetVariable (VarName, &EfiGlobalVariable, NULL, &OptionSize, NULL);
    if (Status == EFI_BUFFER_TOO_SMALL) {
      Status = gBS->AllocatePool (EfiBootServicesData, OptionSize, (VOID **)&BootOption);
      if (!EFI_ERROR (Status)) {
        Status = gRT->GetVariable (VarName, &EfiGlobalVariable, NULL, &OptionSize, BootOption);
      }
    }

    if (!EFI_ERROR (Status) && BootOption != NULL) {
      if (PostBootExtractDescription (BootOption, OptionSize, DescBuf, ARRAY_SIZE (DescBuf))) {
        UnicodeSPrint (Detail, sizeof (Detail), L"%s: %s", VarName, DescBuf);
        PostDisplayDetail (L"  Option", Detail);
        ValidCount++;
      } else {
        UnicodeSPrint (Detail, sizeof (Detail), L"%s: (empty)", VarName);
        PostDisplayDetail (L"  Option", Detail);
        InvalidCount++;
      }
    } else {
      UnicodeSPrint (Detail, sizeof (Detail), L"%s: (invalid)", VarName);
      PostDisplayDetail (L"  Option", Detail);
      InvalidCount++;
    }

    if (BootOption != NULL) {
      gBS->FreePool (BootOption);
    }
  }

  if (BootCount > WS_MAX_BOOT_OPTIONS) {
    Truncated = TRUE;
    PostDisplayDetail (L"Boot Order", L"TRUNCATED: additional options not inspected");
  }

  PostDisplayDetailInt (L"Valid Entries", ValidCount);
  PostDisplayDetailInt (L"Invalid Entries", InvalidCount);

  UnicodeSPrint (
    Detail,
    sizeof (Detail),
    L"%lu valid, %lu invalid, %lu volume(s)%s",
    ValidCount,
    InvalidCount,
    FsCount,
    Truncated ? L"; truncated" : L""
    );
  UnicodeSPrint (Record->Detail, sizeof (Record->Detail), L"%s", Detail);

  gBS->FreePool (BootOrder);

  Record->Stage      = PostStageBoot;
  Record->Result     = (InvalidCount > 0 || Truncated) ? PostResultWarning : PostResultPass;
  Record->StatusCode = (InvalidCount > 0) ? EFI_COMPROMISED_DATA :
                       Truncated ? EFI_WARN_STALE_DATA : EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}
