/** @file PCI enumeration using firmware-produced PCI I/O handles. */
#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/PrintLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Protocol/PciIo.h>
#include "WsPostManager.h"
#include "PostDisplay.h"
#include "PostStages.h"

EFI_STATUS
EFIAPI
PostExecPci (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  EFI_STATUS           Status;
  EFI_STATUS           ReadStatus;
  UINT64               StartUs;
  UINTN                HandleCount;
  UINTN                Index;
  UINTN                DeviceCount;
  UINTN                BridgeCount;
  UINTN                ReadErrors;
  UINTN                SegmentNumber;
  UINTN                BusNumber;
  UINTN                DeviceNumber;
  UINTN                FunctionNumber;
  EFI_HANDLE           *Handles;
  EFI_PCI_IO_PROTOCOL  *PciIo;
  UINT16               VendorId;
  UINT16               DeviceId;
  UINT8                ClassInfo[3];
  CHAR16               Detail[WS_POST_DETAIL_MAX];

  if (Record == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  StartUs = PostGetTimeUs ();
  Handles = NULL;
  HandleCount = 0;
  DeviceCount = 0;
  BridgeCount = 0;
  ReadErrors = 0;

  PostDisplayDetail (L"Enumerating PCI devices", L"... ");
  PostDisplayPciInventoryBegin ();
  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiPciIoProtocolGuid,
                  NULL,
                  &HandleCount,
                  &Handles
                  );
  if (Status == EFI_NOT_FOUND || (!EFI_ERROR (Status) && HandleCount == 0)) {
    PostDisplayPciInventoryEnd (0, 0);
    Record->Stage      = PostStagePci;
    Record->Result     = PostResultUnavailable;
    Record->StatusCode = EFI_NOT_FOUND;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    UnicodeSPrint (
      Record->Detail,
      sizeof (Record->Detail),
      L"No PCI I/O handles are installed"
      );
    return EFI_SUCCESS;
  }

  if (EFI_ERROR (Status) || Handles == NULL) {
    if (Handles != NULL) {
      FreePool (Handles);
    }
    Record->Stage = PostStagePci;
    Record->Result = PostResultWarning;
    Record->StatusCode = EFI_ERROR (Status) ? Status : EFI_COMPROMISED_DATA;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    UnicodeSPrint (Record->Detail, sizeof (Record->Detail), L"PCI enumeration failed: %r", Record->StatusCode);
    PostDisplayPciInventoryEnd (0, 1);
    return EFI_SUCCESS;
  }

  for (Index = 0; Index < HandleCount; Index++) {
    PciIo = NULL;
    Status = gBS->HandleProtocol (
                    Handles[Index],
                    &gEfiPciIoProtocolGuid,
                    (VOID **)&PciIo
                    );
    if (EFI_ERROR (Status) || PciIo == NULL || PciIo->Pci.Read == NULL) {
      ReadErrors++;
      continue;
    }

    VendorId = 0xFFFF;
    ReadStatus = PciIo->Pci.Read (
                              PciIo,
                              EfiPciIoWidthUint16,
                              0,
                              1,
                              &VendorId
                              );
    if (EFI_ERROR (ReadStatus)) {
      ReadErrors++;
      continue;
    }
    if (VendorId == 0xFFFF) {
      continue;
    }

    DeviceId = 0xFFFF;
    ReadStatus = PciIo->Pci.Read (
                              PciIo,
                              EfiPciIoWidthUint16,
                              0x02,
                              1,
                              &DeviceId
                              );
    if (EFI_ERROR (ReadStatus) || DeviceId == 0xFFFF) {
      ReadErrors++;
      continue;
    }

    ZeroMem (ClassInfo, sizeof (ClassInfo));
    ReadStatus = PciIo->Pci.Read (
                              PciIo,
                              EfiPciIoWidthUint8,
                              0x09,
                              sizeof (ClassInfo),
                              ClassInfo
                              );
    if (EFI_ERROR (ReadStatus)) {
      ReadErrors++;
      continue;
    }

    DeviceCount++;
    if (ClassInfo[2] == 0x06 && ClassInfo[1] == 0x04) {
      BridgeCount++;
    }

    if (PciIo->GetLocation == NULL) {
      ReadErrors++;
      continue;
    }

    Status = PciIo->GetLocation (
                      PciIo,
                      &SegmentNumber,
                      &BusNumber,
                      &DeviceNumber,
                      &FunctionNumber
                      );
    if (EFI_ERROR (Status)) {
      ReadErrors++;
      continue;
    }

    PostDisplayPciDevice (
      SegmentNumber,
      BusNumber,
      DeviceNumber,
      FunctionNumber,
      VendorId,
      DeviceId,
      ClassInfo[2],
      ClassInfo[1]
      );
  }

  FreePool (Handles);
  PostDisplayPciInventoryEnd (DeviceCount, ReadErrors);

  UnicodeSPrint (
    Detail,
    sizeof (Detail),
    L"%lu devices, %lu PCI bridges, %lu read error(s)",
    DeviceCount,
    BridgeCount,
    ReadErrors
    );
  UnicodeSPrint (Record->Detail, sizeof (Record->Detail), L"%s", Detail);
  PostDisplayDetail (L"PCI devices", Detail);

  Record->Stage      = PostStagePci;
  Record->Result     = (ReadErrors > 0) ? PostResultWarning :
                       (DeviceCount > 0) ? PostResultPass : PostResultUnavailable;
  Record->StatusCode = (ReadErrors > 0) ? EFI_DEVICE_ERROR :
                       (DeviceCount > 0) ? EFI_SUCCESS : EFI_NOT_FOUND;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}
