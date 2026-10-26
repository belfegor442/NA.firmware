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
  UINTN                 FailedDevices;
  EFI_STATUS            TemperatureStatus;
  INT16                 MinimumTemperatureC;
  INT16                 MaximumTemperatureC;
  UINTN                 TemperatureControllers;
  UINTN                 FailedTemperatureControllers;
  CHAR16                Detail[80];
  CHAR16                SizeStr[32];

  StartUs = PostGetTimeUs ();
  HandleBuffer = NULL;
  HandleCount = 0;
  DeviceCount = 0;
  PresentCount = 0;
  FailedDevices = 0;
  MinimumTemperatureC = 0;
  MaximumTemperatureC = 0;
  TemperatureControllers = 0;
  FailedTemperatureControllers = 0;

  if (Record == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  PostDisplayDetail (L"Detecting storage devices", L"...");
  TemperatureStatus = PostDisplayReadNvmeTemperature (
                        &MinimumTemperatureC,
                        &MaximumTemperatureC,
                        &TemperatureControllers,
                        &FailedTemperatureControllers
                        );
  if (!EFI_ERROR (TemperatureStatus)) {
    UnicodeSPrint (
      Detail,
      sizeof (Detail),
      L"NVMe composite temperature: %d-%d C (%u controllers)",
      MinimumTemperatureC,
      MaximumTemperatureC,
      TemperatureControllers
      );
  } else {
    UnicodeSPrint (
      Detail,
      sizeof (Detail),
      L"NVMe temperature unavailable: %r",
      TemperatureStatus
      );
  }
  PostDisplayDetail (L"Storage temperature", Detail);

  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiBlockIoProtocolGuid,
                  NULL,
                  &HandleCount,
                  &HandleBuffer
                  );

  if (Status == EFI_NOT_FOUND || (!EFI_ERROR (Status) && HandleCount == 0)) {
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

  if (EFI_ERROR (Status) || HandleBuffer == NULL) {
    if (HandleBuffer != NULL) {
      gBS->FreePool (HandleBuffer);
    }
    Record->Stage = PostStageStorage;
    Record->Result = PostResultWarning;
    Record->StatusCode = EFI_ERROR (Status) ? Status : EFI_COMPROMISED_DATA;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    UnicodeSPrint (Record->Detail, sizeof (Record->Detail), L"Block I/O enumeration failed: %r", Record->StatusCode);
    return EFI_SUCCESS;
  }

  for (Index = 0; Index < HandleCount; Index++) {
    BlockIo = NULL;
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
          } else {
            FailedDevices++;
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
            L"%lu: %s, %u bytes/block, %s, %s%s",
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
    } else {
      FailedDevices++;
    }
  }

  PostDisplayDetailInt (L"Block I/O Devices", DeviceCount);
  PostDisplayDetailInt (L"Media Present", PresentCount);
  PostDisplayDetailInt (L"Enumeration Errors", FailedDevices);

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
  Record->Result     = (FailedDevices > 0) ? PostResultWarning :
                       (PresentCount > 0) ? PostResultPass : PostResultUnavailable;
  Record->StatusCode = (FailedDevices > 0) ? EFI_DEVICE_ERROR :
                       (PresentCount > 0) ? EFI_SUCCESS : EFI_NOT_FOUND;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}
