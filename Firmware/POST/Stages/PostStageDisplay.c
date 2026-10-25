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
PostExecDisplay (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  UINT64                      StartUs;
  EFI_STATUS                  Status;
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop;
  CHAR16                      ResStr[32];
  CHAR16                      Detail[80];

  StartUs = PostGetTimeUs ();

  if (Record == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  PostDisplayDetail (L"Detecting display", L"...");

  Gop = NULL;
  Status = gBS->LocateProtocol (
                  &gEfiGraphicsOutputProtocolGuid,
                  NULL,
                  (VOID **)&Gop
                  );

  if (EFI_ERROR (Status) || Gop == NULL) {
    if (!EFI_ERROR (Status)) {
      Status = EFI_COMPROMISED_DATA;
    }
    PostDisplayDetail (L"Graphics Output", L"NOT FOUND");
    Record->Stage      = PostStageDisplay;
    Record->Result     = (Status == EFI_NOT_FOUND) ? PostResultUnavailable : PostResultWarning;
    Record->StatusCode = Status;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    return EFI_SUCCESS;
  }

  PostDisplayDetail (L"Graphics Output", L"FOUND");

  if (Gop->Mode != NULL && Gop->Mode->Info != NULL &&
      Gop->Mode->SizeOfInfo >= sizeof (EFI_GRAPHICS_OUTPUT_MODE_INFORMATION) &&
      Gop->Mode->Mode < Gop->Mode->MaxMode &&
      Gop->Mode->Info->HorizontalResolution > 0 &&
      Gop->Mode->Info->VerticalResolution > 0) {
    UnicodeSPrint (
      ResStr, sizeof (ResStr),
      L"%ux%u",
      Gop->Mode->Info->HorizontalResolution,
      Gop->Mode->Info->VerticalResolution
      );
    PostDisplayDetail (L"Resolution", ResStr);
    PostDisplayDetailInt (L"Current Mode", Gop->Mode->Mode);
    PostDisplayDetailInt (L"Max Mode", Gop->Mode->MaxMode);
    PostDisplayDetailInt (L"Frame Buffer Base", Gop->Mode->FrameBufferBase);

    //
    // Pixel format.
    //
    switch (Gop->Mode->Info->PixelFormat) {
      case PixelRedGreenBlueReserved8BitPerColor:
        PostDisplayDetail (L"Pixel Format", L"RGB888");
        break;
      case PixelBlueGreenRedReserved8BitPerColor:
        PostDisplayDetail (L"Pixel Format", L"BGRx8888");
        break;
      case PixelBitMask:
        PostDisplayDetail (L"Pixel Format", L"BitMask");
        break;
      case PixelBltOnly:
        PostDisplayDetail (L"Pixel Format", L"BltOnly");
        break;
      default:
        PostDisplayDetail (L"Pixel Format", L"Unknown");
        break;
    }

    UnicodeSPrint (
      Detail, sizeof (Detail),
      L"%ux%u, %u modes",
      Gop->Mode->Info->HorizontalResolution,
      Gop->Mode->Info->VerticalResolution,
      Gop->Mode->MaxMode
      );
    UnicodeSPrint (Record->Detail, sizeof (Record->Detail), L"%s", Detail);

    //
    // Technical noise: GOP framebuffer
    //
    {
      CHAR16 Noise[80];
      UnicodeSPrint (Noise, sizeof (Noise),
        L"GOP %ux%u  FB=0x%lX  MODE=%lu/%lu",
        Gop->Mode->Info->HorizontalResolution,
        Gop->Mode->Info->VerticalResolution,
        Gop->Mode->FrameBufferBase,
        Gop->Mode->Mode, Gop->Mode->MaxMode);
      PostDisplayNoiseUpdate (Noise);
    }
  }

  Record->Stage      = PostStageDisplay;
  Record->Result     = (Gop->Mode != NULL && Gop->Mode->Info != NULL &&
                        Gop->Mode->SizeOfInfo >= sizeof (EFI_GRAPHICS_OUTPUT_MODE_INFORMATION) &&
                        Gop->Mode->Mode < Gop->Mode->MaxMode &&
                        Gop->Mode->Info->HorizontalResolution > 0 &&
                        Gop->Mode->Info->VerticalResolution > 0) ? PostResultPass : PostResultWarning;
  Record->StatusCode = (Record->Result == PostResultPass) ? EFI_SUCCESS : EFI_NOT_READY;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}
