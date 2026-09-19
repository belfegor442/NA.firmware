/** @file WS.firmware POST stage module. */
#include <Uefi.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/PrintLib.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/MemoryAllocationLib.h>
#include <IndustryStandard/SmBios.h>
#include <Guid/SmBios.h>
#include <Protocol/BlockIo.h>
#include <Protocol/SimplePointer.h>
#include <Protocol/AbsolutePointer.h>
#include <Protocol/SimpleTextIn.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/PciRootBridgeIo.h>
#include <Protocol/UsbIo.h>
#include <Protocol/Usb2HostController.h>
#include <Protocol/SimpleNetwork.h>
#include <Guid/GlobalVariable.h>
#include <Guid/Acpi.h>
#include "WsPostManager.h"
#include "PostDisplay.h"
#include "PostStages.h"
#include "PostStagesCommon.h"

EFI_STATUS
EFIAPI
PostExecBoot (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  UINT64              StartUs;
  EFI_STATUS          Status;
  UINTN               VarSize;
  UINT16              *BootOrder;
  UINTN               BootCount;
  UINTN               Index;
  UINTN               ValidCount;
  UINTN               InvalidCount;
  CHAR16              VarName[16];
  EFI_GUID            EfiGlobalVariable = EFI_GLOBAL_VARIABLE;
  UINT8               *BootOption;
  UINTN               OptionSize;
  CHAR16              Detail[80];
  CHAR16              DescBuf[64];

  StartUs = PostGetTimeUs ();

  PostDisplayDetail (L"Inspecting boot options", L"...");

  //
  // Read BootOrder
  //
  VarSize   = 0;
  BootOrder = NULL;
  Status = gRT->GetVariable (
                  L"BootOrder",
                  &EfiGlobalVariable,
                  NULL,
                  &VarSize,
                  NULL
                  );

  if (Status == EFI_BUFFER_TOO_SMALL) {
    Status = gBS->AllocatePool (EfiBootServicesData, VarSize, (VOID **)&BootOrder);
    if (EFI_ERROR (Status)) {
      PostDisplayDetail (L"BootOrder", L"ALLOC FAILED");
      Record->Stage      = PostStageBoot;
      Record->Result     = PostResultError;
      Record->StatusCode = Status;
      Record->DurationUs = PostGetTimeUs () - StartUs;
      return EFI_SUCCESS;
    }

    Status = gRT->GetVariable (
                    L"BootOrder",
                    &EfiGlobalVariable,
                    NULL,
                    &VarSize,
                    BootOrder
                    );
  }

  if (EFI_ERROR (Status) || BootOrder == NULL) {
    PostDisplayDetail (L"BootOrder", L"NONE");
    Record->Stage      = PostStageBoot;
    Record->Result     = PostResultWarning;
    Record->StatusCode = Status;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    return EFI_SUCCESS;
  }

  if (VarSize == 0 || (VarSize % sizeof (UINT16)) != 0) {
    gBS->FreePool (BootOrder);
    Record->Stage      = PostStageBoot;
    Record->Result     = PostResultError;
    Record->StatusCode = EFI_COMPROMISED_DATA;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    return EFI_SUCCESS;
  }

  BootCount  = VarSize / sizeof (UINT16);
  ValidCount = 0;
  InvalidCount = 0;

  //
  // Display BootOrder.
  //
  {
    CHAR16  OrderStr[64];
    UINTN   Pos = 0;
    for (Index = 0; Index < BootCount && Pos < 60; Index++) {
      Pos += UnicodeSPrint (OrderStr + Pos, sizeof (OrderStr) - Pos * sizeof (CHAR16),
        L"%s%04X", Index > 0 ? L"," : L"", BootOrder[Index]);
    }
    PostDisplayDetail (L"Boot Order", OrderStr);
  }

  PostDisplayDetailInt (L"Boot Options", BootCount);

  //
  // List and validate boot options (read-only).
  //
  for (Index = 0; Index < BootCount && Index < 8; Index++) {
    UnicodeSPrint (VarName, sizeof (VarName), L"Boot%04X", BootOrder[Index]);

    OptionSize = 0;
    BootOption = NULL;
    Status = gRT->GetVariable (
                    VarName,
                    &EfiGlobalVariable,
                    NULL,
                    &OptionSize,
                    NULL
                    );

    if (Status == EFI_BUFFER_TOO_SMALL) {
      Status = gBS->AllocatePool (EfiBootServicesData, OptionSize, (VOID **)&BootOption);
      if (!EFI_ERROR (Status)) {
        Status = gRT->GetVariable (
                        VarName,
                        &EfiGlobalVariable,
                        NULL,
                        &OptionSize,
                        BootOption
                        );
      }
    }

    if (!EFI_ERROR (Status) && BootOption != NULL && OptionSize >= 6) {
      //
      // Extract description from BOOT#### variable.
      // Format: UINT32 Attributes, UINT16 FilePathSize, ..., CHAR16 Description[]
      //
      UINT16  FilePathSize;
      CopyMem (&FilePathSize, BootOption + 4, sizeof (UINT16));

      if ((FilePathSize % sizeof (CHAR16)) == 0 && 6 + FilePathSize < OptionSize) {
        //
        // Description starts after attributes + filepathsize + filepath.
        //
        CHAR16 *Desc = (CHAR16 *)(BootOption + 6 + FilePathSize);
        UINTN   DescMax = (OptionSize - 6 - FilePathSize) / sizeof (CHAR16);
        UINTN   DescLen = 0;

        while (DescLen < DescMax && Desc[DescLen] != L'\0') {
          DescLen++;
        }

        if (DescLen > 0 && DescLen < 64) {
          CopyMem (DescBuf, Desc, DescLen * sizeof (CHAR16));
          DescBuf[DescLen] = L'\0';
          UnicodeSPrint (Detail, sizeof (Detail), L"%s: %s", VarName, DescBuf);
          PostDisplayDetail (L"  Option", Detail);
          ValidCount++;
        } else {
          UnicodeSPrint (Detail, sizeof (Detail), L"%s: (empty)", VarName);
          PostDisplayDetail (L"  Option", Detail);
          InvalidCount++;
        }
      } else {
        UnicodeSPrint (Detail, sizeof (Detail), L"%s: (corrupt)", VarName);
        PostDisplayDetail (L"  Option", Detail);
        InvalidCount++;
      }
      gBS->FreePool (BootOption);
    } else {
      UnicodeSPrint (Detail, sizeof (Detail), L"%s: (invalid)", VarName);
      PostDisplayDetail (L"  Option", Detail);
      InvalidCount++;
      if (BootOption != NULL) {
        gBS->FreePool (BootOption);
      }
    }
  }

  PostDisplayDetailInt (L"Valid Entries", ValidCount);
  PostDisplayDetailInt (L"Invalid Entries", InvalidCount);

  //
  // Technical noise: boot manager
  //
  {
    CHAR16 Noise[80];
    UnicodeSPrint (Noise, sizeof (Noise),
      L"BOOT ORDER=%lu  VALID=%lu INV=%lu",
      BootCount, ValidCount, InvalidCount);
    PostDisplayNoiseUpdate (Noise);
  }

  UnicodeSPrint (
    Detail, sizeof (Detail),
    L"%lu valid, %lu invalid",
    ValidCount, InvalidCount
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

/**
  Execute the POST COMPLETE stage.

  @param[out] Record  Stage record to fill.

  @retval EFI_SUCCESS  Stage completed.
**/
