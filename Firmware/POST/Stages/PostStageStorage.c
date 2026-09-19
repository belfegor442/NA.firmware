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
#include "PostStages.h"
#include "PostStagesCommon.h"

EFI_STATUS
EFIAPI
PostExecStorage (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  UINT64                StartUs;
  EFI_STATUS            Status;
  EFI_BLOCK_IO_PROTOCOL *BlockIo;
  UINTN                 HandleCount;
  EFI_HANDLE            *HandleBuffer;
  UINTN                 Index;
  UINTN                 DeviceCount;
  UINTN                 PresentCount;
  CHAR16                    Detail[80];
  CHAR16                    SizeStr[32];

  StartUs = PostGetTimeUs ();
  HandleBuffer = NULL;

  PostDisplayDetail (L"Detecting storage devices", L"...");

  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiBlockIoProtocolGuid,
                  NULL,
                  &HandleCount,
                  &HandleBuffer
                  );

  if (EFI_ERROR (Status) || HandleCount == 0) {
    PostDisplayDetail (L"Block I/O Devices", L"NONE");
    Record->Stage      = PostStageStorage;
    Record->Result     = PostResultUnavailable;
    Record->StatusCode = EFI_NOT_FOUND;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    if (HandleBuffer != NULL) {
      gBS->FreePool (HandleBuffer);
    }
    return EFI_SUCCESS;
  }

  DeviceCount  = 0;
  PresentCount = 0;

  for (Index = 0; Index < HandleCount; Index++) {
    Status = gBS->HandleProtocol (
                    HandleBuffer[Index],
                    &gEfiBlockIoProtocolGuid,
                    (VOID **)&BlockIo
                    );

    if (!EFI_ERROR (Status) && BlockIo != NULL && BlockIo->Media != NULL) {
      DeviceCount++;

      if (BlockIo->Media->MediaPresent) {
        PresentCount++;

        if (DeviceCount <= 4) {
          UINT64 MediaSize = 0;
          if (BlockIo->Media->BlockSize > 0 &&
              BlockIo->Media->LastBlock < (MAX_UINT64 / BlockIo->Media->BlockSize)) {
            MediaSize = (BlockIo->Media->LastBlock + 1) * BlockIo->Media->BlockSize;
          }

          if (MediaSize >= 1073741824ULL) {
            UnicodeSPrint (SizeStr, sizeof (SizeStr), L"%lu GB", MediaSize / 1073741824ULL);
          } else if (MediaSize >= 1048576ULL) {
            UnicodeSPrint (SizeStr, sizeof (SizeStr), L"%lu MB", MediaSize / 1048576ULL);
          } else {
            UnicodeSPrint (SizeStr, sizeof (SizeStr), L"%lu bytes", MediaSize);
          }

          UnicodeSPrint (
            Detail, sizeof (Detail),
            L"%lu: %s, %s bytes/block, %s, %s%s",
            DeviceCount,
            SizeStr,
            BlockIo->Media->BlockSize,
            BlockIo->Media->RemovableMedia ? L"Removable" : L"Fixed",
            BlockIo->Media->ReadOnly ? L"RO" : L"RW",
            BlockIo->Media->LogicalPartition ? L", Partition" : L""
            );
          PostDisplayDetail (L"  Device", Detail);
        }
      }
    }
  }

  PostDisplayDetailInt (L"Block I/O Devices", DeviceCount);
  PostDisplayDetailInt (L"Media Present", PresentCount);

  //
  // Technical noise: block I/O geometry
  //
  {
    CHAR16 Noise[80];
    UnicodeSPrint (Noise, sizeof (Noise),
      L"BLOCKIO DEV=%lu MEDIA=%lu",
      DeviceCount, PresentCount);
    PostDisplayNoiseUpdate (Noise);
  }

  gBS->FreePool (HandleBuffer);

  Record->Stage      = PostStageStorage;
  Record->Result     = (PresentCount > 0) ? PostResultPass : PostResultUnavailable;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the DISPLAY stage.

  Detects GOP with resolution, pixel format, mode information.

  @param[out] Record  Stage record to fill.

  @retval EFI_SUCCESS  Stage completed.
**/
