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
PostExecNetwork (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  UINT64  StartUs;
  EFI_STATUS  Status;
  UINTN   HandleCount;
  EFI_HANDLE  *HandleBuffer;
  UINTN   Index;
  UINTN   NicCount;
  EFI_SIMPLE_NETWORK_PROTOCOL *Snp;
  UINT8   *Mac;
  CHAR16 Detail[80];

  StartUs = PostGetTimeUs ();

  NicCount     = 0;
  HandleBuffer = NULL;
  HandleCount = 0;

  if (Record == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  PostDisplayDetail (L"Detecting network interfaces", L"...");

  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiSimpleNetworkProtocolGuid,
                  NULL,
                  &HandleCount,
                  &HandleBuffer
                  );
  if (Status == EFI_NOT_FOUND || (!EFI_ERROR (Status) && HandleCount == 0)) {
    PostDisplayDetail (L"Network", L"NOT FOUND");
    UnicodeSPrint (Detail, sizeof (Detail), L"0 NICs");
    UnicodeSPrint (Record->Detail, sizeof (Record->Detail), L"%s", Detail);
    Record->Stage      = PostStageNetwork;
    Record->Result     = PostResultUnavailable;
    Record->StatusCode = EFI_NOT_FOUND;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    return EFI_SUCCESS;
  }

  if (EFI_ERROR (Status) || HandleBuffer == NULL) {
    if (HandleBuffer != NULL) {
      gBS->FreePool (HandleBuffer);
    }
    Record->Stage = PostStageNetwork;
    Record->Result = PostResultWarning;
    Record->StatusCode = EFI_ERROR (Status) ? Status : EFI_COMPROMISED_DATA;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    UnicodeSPrint (Record->Detail, sizeof (Record->Detail), L"Network enumeration failed: %r", Record->StatusCode);
    return EFI_SUCCESS;
  }

  {
    UINTN FailedHandles;
    FailedHandles = 0;

    for (Index = 0; Index < HandleCount; Index++) {
      Snp = NULL;
      Status = gBS->HandleProtocol (
                      HandleBuffer[Index],
                      &gEfiSimpleNetworkProtocolGuid,
                      (VOID **)&Snp
                      );
      if (!EFI_ERROR (Status) && Snp != NULL && Snp->Mode != NULL) {
        Mac = NULL;
        if (Snp->Mode->HwAddressSize == 6) {
          Mac = Snp->Mode->CurrentAddress.Addr;
        }

        if (Mac != NULL) {
          UnicodeSPrint (Detail, sizeof (Detail),
            L"NIC %lu: %02X:%02X:%02X:%02X:%02X:%02X",
            NicCount,
            Mac[0], Mac[1], Mac[2], Mac[3], Mac[4], Mac[5]);
        } else {
          UnicodeSPrint (Detail, sizeof (Detail), L"NIC %lu detected", NicCount);
        }
        PostDisplayDetail (Detail, L"");
        NicCount++;
      } else {
        FailedHandles++;
      }
    }

    gBS->FreePool (HandleBuffer);

    UnicodeSPrint (Detail, sizeof (Detail), L"%lu NICs found, %lu invalid handle(s)", NicCount, FailedHandles);
    UnicodeSPrint (Record->Detail, sizeof (Record->Detail), L"%s", Detail);
    PostDisplayDetail (L"Network result", Detail);

    // Technical noise: network interface.
    {
      CHAR16 Noise[80];
      UnicodeSPrint (Noise, sizeof (Noise), L"NET NIC=%lu", NicCount);
      PostDisplayNoiseUpdate (Noise);
    }

    Record->Stage      = PostStageNetwork;
    Record->Result     = (FailedHandles > 0) ? PostResultWarning :
                         (NicCount > 0) ? PostResultPass : PostResultUnavailable;
    Record->StatusCode = (FailedHandles > 0) ? EFI_DEVICE_ERROR :
                         (NicCount > 0) ? EFI_SUCCESS : EFI_NOT_FOUND;
    Record->DurationUs = PostGetTimeUs () - StartUs;
  }
  return EFI_SUCCESS;
}
