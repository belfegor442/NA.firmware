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
PostExecUsb (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  UINT64  StartUs;
  EFI_STATUS  Status;
  UINTN   HcCount;
  UINTN   DevCount;
  UINTN   HandleCount;
  EFI_HANDLE  *HandleBuffer;
  CHAR16  Detail[80];

  StartUs = PostGetTimeUs ();

  PostDisplayDetail (L"Enumerating USB devices", L"...");

  HcCount  = 0;
  DevCount = 0;
  HandleBuffer = NULL;

  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiUsb2HcProtocolGuid,
                  NULL,
                  &HandleCount,
                  &HandleBuffer
                  );
  if (!EFI_ERROR (Status) && HandleBuffer != NULL) {
    HcCount = HandleCount;
    FreePool (HandleBuffer);
    HandleBuffer = NULL;
  }

  HandleCount = 0;
  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiUsbIoProtocolGuid,
                  NULL,
                  &HandleCount,
                  &HandleBuffer
                  );
  if (!EFI_ERROR (Status) && HandleBuffer != NULL) {
    DevCount = HandleCount;
    FreePool (HandleBuffer);
    HandleBuffer = NULL;
  }

  UnicodeSPrint (Detail, sizeof (Detail),
    L"%lu HC, %lu devices", HcCount, DevCount);
  CopyMem (Record->Detail, Detail, sizeof (Record->Detail) - sizeof (CHAR16));
  Record->Detail[(sizeof (Record->Detail) / sizeof (CHAR16)) - 1] = L'\0';

  PostDisplayDetail (L"USB Host Controllers", Detail);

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
  Record->Result     = (HcCount > 0 || DevCount > 0) ? PostResultPass : PostResultUnavailable;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the NETWORK stage.

  Detects network interfaces using Simple Network Protocol.

  @param[out] Record  Stage record to fill.

  @retval EFI_SUCCESS  Stage completed.
**/
