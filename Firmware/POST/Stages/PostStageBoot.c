/** @file WS.firmware POST stage module. */
#include <Uefi.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/PrintLib.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/SimpleFileSystem.h>
#include <Guid/GlobalVariable.h>
#include "WsPostManager.h"
#include "PostDisplay.h"
#include "PostStages.h"
#include "PostStagesCommon.h"

///
/// Maximum BOOT#### entries inspected.
///
#define WS_MAX_BOOT_OPTIONS  8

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

  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiSimpleFileSystemProtocolGuid,
                  NULL,
                  &HandleCount,
                  &HandleBuffer
                  );
  if (EFI_ERROR (Status) || HandleBuffer == NULL) {
    return EFI_SUCCESS;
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
  EFI_GUID   EfiGlobalVariable = EFI_GLOBAL_VARIABLE;

  *BootOrder  = NULL;
  *BootCount  = 0;
  *Present    = FALSE;

  VarSize = 0;
  Status  = gRT->GetVariable (L"BootOrder", &EfiGlobalVariable, NULL, &VarSize, NULL);
  if (Status != EFI_BUFFER_TOO_SMALL) {
    return EFI_SUCCESS;
  }

  Status = gBS->AllocatePool (EfiBootServicesData, VarSize, (VOID **)BootOrder);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Status = gRT->GetVariable (L"BootOrder", &EfiGlobalVariable, NULL, &VarSize, *BootOrder);
  if (EFI_ERROR (Status)) {
    gBS->FreePool (*BootOrder);
    *BootOrder = NULL;
    return EFI_SUCCESS;
  }

  if (VarSize == 0 || (VarSize % sizeof (UINT16)) != 0) {
    gBS->FreePool (*BootOrder);
    *BootOrder = NULL;
    return EFI_COMPROMISED_DATA;
  }

  *BootCount = VarSize / sizeof (UINT16);
  *Present   = TRUE;
  return EFI_SUCCESS;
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
  CONST CHAR16 *Desc;
  UINTN   DescMax;
  UINTN   DescLen;

  Description[0] = L'\0';

  if (BootOption == NULL || OptionSize < 6 || DescChars < 2) {
    return FALSE;
  }

  CopyMem (&FilePathSize, BootOption + 4, sizeof (UINT16));
  if ((FilePathSize % sizeof (CHAR16)) != 0 || 6 + FilePathSize > OptionSize) {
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
  while (DescLen < DescMax && Desc[DescLen] != L'\0') {
    DescLen++;
  }

  if (DescLen == 0 || DescLen >= DescChars) {
    return FALSE;
  }

  CopyMem (Description, Desc, DescLen * sizeof (CHAR16));
  Description[DescLen] = L'\0';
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
  CHAR16     VarName[16];
  CHAR16     Detail[80];
  CHAR16     DescBuf[64];
  EFI_GUID   EfiGlobalVariable = EFI_GLOBAL_VARIABLE;

  StartUs     = PostGetTimeUs ();
  BootOrder   = NULL;
  BootCount   = 0;
  OrderPresent = FALSE;
  FsCount     = 0;
  ValidCount  = 0;
  InvalidCount = 0;

  PostDisplayDetail (L"Inspecting boot configuration", L"...");

  PostBootCountFilesystems (&FsCount);
  PostDisplayDetailInt (L"Bootable Volumes", FsCount);

  Status = PostBootReadOrder (&BootOrder, &BootCount, &OrderPresent);
  if (Status == EFI_COMPROMISED_DATA) {
    Record->Stage      = PostStageBoot;
    Record->Result     = PostResultError;
    Record->StatusCode = EFI_COMPROMISED_DATA;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    return EFI_SUCCESS;
  }
  if (EFI_ERROR (Status)) {
    Record->Stage      = PostStageBoot;
    Record->Result     = PostResultError;
    Record->StatusCode = Status;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    return EFI_SUCCESS;
  }

  if (!OrderPresent) {
    //
    // POST runs at EndOfDxe, before BDS has enumerated boot options. Absence of
    // BootOrder here is normal on a freshly provisioned platform, not a fault.
    //
    PostDisplayDetail (L"Boot Order", L"NOT YET ENUMERATED");
    UnicodeSPrint (Detail, sizeof (Detail), L"%lu bootable volume(s)", FsCount);
    CopyMem (Record->Detail, Detail, sizeof (Record->Detail) - sizeof (CHAR16));
    Record->Detail[(sizeof (Record->Detail) / sizeof (CHAR16)) - 1] = L'\0';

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

  PostDisplayDetailInt (L"Valid Entries", ValidCount);
  PostDisplayDetailInt (L"Invalid Entries", InvalidCount);

  UnicodeSPrint (
    Detail,
    sizeof (Detail),
    L"%lu valid, %lu invalid, %lu volume(s)",
    ValidCount,
    InvalidCount,
    FsCount
    );
  CopyMem (Record->Detail, Detail, sizeof (Record->Detail) - sizeof (CHAR16));
  Record->Detail[(sizeof (Record->Detail) / sizeof (CHAR16)) - 1] = L'\0';

  gBS->FreePool (BootOrder);

  Record->Stage      = PostStageBoot;
  Record->Result     = (InvalidCount > 0) ? PostResultWarning : PostResultPass;
  Record->StatusCode = (InvalidCount > 0) ? EFI_COMPROMISED_DATA : EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}
