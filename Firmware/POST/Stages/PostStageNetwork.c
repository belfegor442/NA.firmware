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
  STATIC CHAR16 Detail[80];

  StartUs = PostGetTimeUs ();

  PostDisplayDetail (L"Detecting network interfaces", L"...");

  NicCount     = 0;
  HandleBuffer = NULL;

  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiSimpleNetworkProtocolGuid,
                  NULL,
                  &HandleCount,
                  &HandleBuffer
                  );
  if (EFI_ERROR (Status) || HandleBuffer == NULL) {
    PostDisplayDetail (L"Network", L"NOT FOUND");
    UnicodeSPrint (Detail, sizeof (Detail), L"0 NICs");
    CopyMem (Record->Detail, Detail, sizeof (Record->Detail) - sizeof (CHAR16));
    Record->Detail[(sizeof (Record->Detail) / sizeof (CHAR16)) - 1] = L'\0';
    Record->Stage      = PostStageNetwork;
    Record->Result     = PostResultUnavailable;
    Record->StatusCode = EFI_NOT_FOUND;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    return EFI_SUCCESS;
  }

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
    }
  }

  FreePool (HandleBuffer);

  UnicodeSPrint (Detail, sizeof (Detail), L"%lu NICs found", NicCount);
  CopyMem (Record->Detail, Detail, sizeof (Record->Detail) - sizeof (CHAR16));
  Record->Detail[(sizeof (Record->Detail) / sizeof (CHAR16)) - 1] = L'\0';

  //
  // Technical noise: network interface
  //
  {
    CHAR16 Noise[80];
    UnicodeSPrint (Noise, sizeof (Noise),
      L"NET NIC=%lu",
      NicCount);
    PostDisplayNoiseUpdate (Noise);
  }

  Record->Stage      = PostStageNetwork;
  Record->Result     = (NicCount > 0) ? PostResultPass : PostResultUnavailable;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the BOOT stage.

  Inspects BootOrder and Boot#### variables for diagnostic purposes.

  @param[out] Record  Stage record to fill.

  @retval EFI_SUCCESS  Stage completed.
**/
