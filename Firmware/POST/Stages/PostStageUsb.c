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

STATIC
EFI_STATUS
PostUsbCountHandles (
  IN  EFI_GUID  *ProtocolGuid,
  OUT UINTN     *Count
  )
{
  EFI_STATUS Status;
  EFI_HANDLE *Handles;

  if (ProtocolGuid == NULL || Count == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *Count = 0;
  Handles = NULL;
  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  ProtocolGuid,
                  NULL,
                  Count,
                  &Handles
                  );
  if (Status == EFI_NOT_FOUND) {
    *Count = 0;
    return EFI_SUCCESS;
  }
  if (EFI_ERROR (Status)) {
    return Status;
  }
  if (Handles == NULL) {
    return (*Count == 0) ? EFI_SUCCESS : EFI_COMPROMISED_DATA;
  }

  Status = gBS->FreePool (Handles);
  return Status;
}
EFI_STATUS
EFIAPI
PostExecUsb (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  UINT64  StartUs;
  EFI_STATUS  Status;
  UINTN   HcCount;
  UINTN   DevCount;
  EFI_STATUS HcStatus;
  EFI_STATUS DevStatus;
  CHAR16  Detail[80];

  StartUs = PostGetTimeUs ();

  HcCount  = 0;
  DevCount = 0;
  if (Record == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  PostDisplayDetail (L"Enumerating USB devices", L"...");

  HcStatus = PostUsbCountHandles (&gEfiUsb2HcProtocolGuid, &HcCount);
  DevStatus = PostUsbCountHandles (&gEfiUsbIoProtocolGuid, &DevCount);
  Status = EFI_ERROR (HcStatus) ? HcStatus : DevStatus;

  UnicodeSPrint (Detail, sizeof (Detail),
    L"%lu HC, %lu devices", HcCount, DevCount);
  UnicodeSPrint (Record->Detail, sizeof (Record->Detail), L"%s", Detail);

  PostDisplayDetail (L"USB Host Controllers", Detail);
  if (EFI_ERROR (Status)) {
    PostDisplayDetail (L"USB enumeration", L"PARTIAL / FAILED");
  }

  //
  // Technical noise: USB enumeration
  //
  {
    CHAR16 Noise[80];
    UnicodeSPrint (Noise, sizeof (Noise),
      L"USB HC=%lu DEV=%lu", HcCount, DevCount);
    PostDisplayNoiseUpdate (Noise);
  }

  Record->Stage      = PostStageUsb;
  Record->Result     = EFI_ERROR (Status) ? PostResultWarning :
                       (HcCount > 0 || DevCount > 0) ? PostResultPass : PostResultUnavailable;
  Record->StatusCode = EFI_ERROR (Status) ? Status :
                       (HcCount > 0 || DevCount > 0) ? EFI_SUCCESS : EFI_NOT_FOUND;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}
