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
PostExecPci (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  UINT64                    StartUs;
  EFI_STATUS                Status;
  EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL  *PciRootBridge;
  UINTN                     Segment;
  UINTN                     Bus;
  UINTN                     Device;
  UINTN                     Function;
  UINT16                    VendorId;
  UINT16                    DeviceId;
  UINT8                     ClassCode;
  UINT8                     SubClass;
  UINT8                     ProgIf;
  UINT8                     HeaderType;
  UINTN                     DeviceCount;
  UINTN                     BridgeCount;
  CHAR16                    Detail[80];

  StartUs = PostGetTimeUs ();

  PostDisplayDetail (L"Enumerating PCI devices", L"...");

  Status = gBS->LocateProtocol (
                  &gEfiPciRootBridgeIoProtocolGuid,
                  NULL,
                  (VOID **)&PciRootBridge
                  );

  if (EFI_ERROR (Status)) {
    PostDisplayDetail (L"PCI Root Bridge", L"NOT FOUND");
    Record->Stage      = PostStagePci;
    Record->Result     = PostResultUnavailable;
    Record->StatusCode = Status;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    return EFI_SUCCESS;
  }

  PostDisplayDetail (L"PCI Root Bridge", L"FOUND");

  DeviceCount  = 0;
  BridgeCount  = 0;

  for (Segment = 0; Segment < 1; Segment++) {
    for (Bus = 0; Bus < 256; Bus++) {
      for (Device = 0; Device < 32; Device++) {
        for (Function = 0; Function < 8; Function++) {
          VendorId = 0xFFFF;
          PciRootBridge->Pci.Read (
                              PciRootBridge,
                              EfiPciWidthUint16,
                              (Bus << 20) | (Device << 15) | (Function << 12) | 0,
                              1,
                              &VendorId
                              );

          if (VendorId == 0xFFFF) {
            if (Function == 0) {
              break;
            }
            continue;
          }

          //
          // Read Device ID.
          //
          DeviceId = 0xFFFF;
          PciRootBridge->Pci.Read (
                              PciRootBridge,
                              EfiPciWidthUint16,
                              (Bus << 20) | (Device << 15) | (Function << 12) | 2,
                              1,
                              &DeviceId
                              );

          //
          // Read Class Code, Subclass, Prog IF.
          //
          ClassCode = 0;
          SubClass  = 0;
          ProgIf    = 0;
          PciRootBridge->Pci.Read (
                              PciRootBridge,
                              EfiPciWidthUint8,
                              (Bus << 20) | (Device << 15) | (Function << 12) | 0x0A,
                              1,
                              &ClassCode
                              );
          PciRootBridge->Pci.Read (
                              PciRootBridge,
                              EfiPciWidthUint8,
                              (Bus << 20) | (Device << 15) | (Function << 12) | 0x0B,
                              1,
                              &SubClass
                              );
          PciRootBridge->Pci.Read (
                              PciRootBridge,
                              EfiPciWidthUint8,
                              (Bus << 20) | (Device << 15) | (Function << 12) | 0x0C,
                              1,
                              &ProgIf
                              );

          //
          // Display device info.
          //
          if (DeviceCount < 12) {
            UnicodeSPrint (
              Detail, sizeof (Detail),
              L"%02X:%02X.%X %02X:%02X [%02X%02X%02X]",
              Bus, Device, Function,
              VendorId, DeviceId,
              ClassCode, SubClass, ProgIf
              );
            PostDisplayDetail (L"  Device", Detail);
          }

          DeviceCount++;

          //
          // Check header type for multi-function and bridge detection.
          //
          HeaderType = 0;
          if (Function == 0) {
            PciRootBridge->Pci.Read (
                                PciRootBridge,
                                EfiPciWidthUint8,
                                (Bus << 20) | (Device << 15) | (Function << 12) | 0x0E,
                                1,
                                &HeaderType
                                );
            if ((HeaderType & 0x80) == 0) {
              break;
            }
          }

          //
          // Detect PCI-to-PCI bridge (Class 0x04, SubClass 0x00 or 0x01).
          //
          if (ClassCode == 0x06 && SubClass == 0x04) {
            BridgeCount++;
          }
        }
      }
    }
  }

  PostDisplayDetailInt (L"PCI Devices", DeviceCount);
  PostDisplayDetailInt (L"PCI Bridges", BridgeCount);

  //
  // Technical noise: PCI enumeration
  //
  {
    CHAR16 Noise[80];
    UnicodeSPrint (Noise, sizeof (Noise),
      L"PCI DEV=%lu BRG=%lu  SEG=0",
      DeviceCount, BridgeCount);
    PostDisplayNoiseUpdate (Noise);
  }

  UnicodeSPrint (
    Detail, sizeof (Detail),
    L"%lu devices, %lu bridges",
    DeviceCount, BridgeCount
    );
  CopyMem (Record->Detail, Detail, sizeof (Record->Detail) - sizeof (CHAR16));
  Record->Detail[(sizeof (Record->Detail) / sizeof (CHAR16)) - 1] = L'\0';

  Record->Stage      = PostStagePci;
  Record->Result     = (DeviceCount > 0) ? PostResultPass : PostResultWarning;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the STORAGE stage.

  Detects block I/O devices with media information.

  @param[out] Record  Stage record to fill.

  @retval EFI_SUCCESS  Stage completed.
**/
