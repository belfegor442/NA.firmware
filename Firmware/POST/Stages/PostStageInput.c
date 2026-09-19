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

STATIC EFI_GUID mEfiSimpleTextInputProtocolGuid = EFI_SIMPLE_TEXT_INPUT_PROTOCOL_GUID;

EFI_STATUS
EFIAPI
PostExecInput (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  UINT64  StartUs;
  EFI_STATUS  Status;
  EFI_SIMPLE_TEXT_INPUT_PROTOCOL *TextIn;
  EFI_SIMPLE_POINTER_PROTOCOL *SimplePtr;
  EFI_ABSOLUTE_POINTER_PROTOCOL *AbsPtr;
  UINTN   DeviceCount;
  CHAR16  Detail[64];

  StartUs = PostGetTimeUs ();

  PostDisplayDetail (L"Detecting input devices", L"...");

  TextIn   = NULL;
  SimplePtr = NULL;
  AbsPtr    = NULL;
  DeviceCount = 0;

  //
  // Keyboard (Simple Text Input)
  //
  Status = gBS->LocateProtocol (
                  &mEfiSimpleTextInputProtocolGuid,
                  NULL,
                  (VOID **)&TextIn
                  );
  if (!EFI_ERROR (Status) && TextIn != NULL) {
    PostDisplayDetail (L"Keyboard", L"PRESENT");
    DeviceCount++;
  } else {
    PostDisplayDetail (L"Keyboard", L"NOT FOUND");
  }

  //
  // Simple Pointer
  //
  Status = gBS->LocateProtocol (
                  &gEfiSimplePointerProtocolGuid,
                  NULL,
                  (VOID **)&SimplePtr
                  );
  if (!EFI_ERROR (Status) && SimplePtr != NULL) {
    PostDisplayDetail (L"Simple Pointer", L"PRESENT");
    DeviceCount++;
  } else {
    PostDisplayDetail (L"Simple Pointer", L"NOT FOUND");
  }

  //
  // Absolute Pointer
  //
  Status = gBS->LocateProtocol (
                  &gEfiAbsolutePointerProtocolGuid,
                  NULL,
                  (VOID **)&AbsPtr
                  );
  if (!EFI_ERROR (Status) && AbsPtr != NULL) {
    PostDisplayDetail (L"Absolute Pointer", L"PRESENT");
    DeviceCount++;
  } else {
    PostDisplayDetail (L"Absolute Pointer", L"NOT FOUND");
  }

  UnicodeSPrint (Detail, sizeof (Detail), L"%lu input devices found", DeviceCount);
  CopyMem (Record->Detail, Detail, sizeof (Record->Detail) - sizeof (CHAR16));
  Record->Detail[(sizeof (Record->Detail) / sizeof (CHAR16)) - 1] = L'\0';

  //
  // Technical noise: HID enumeration
  //
  {
    CHAR16 Noise[80];
    UnicodeSPrint (Noise, sizeof (Noise),
      L"HID KEY=%s PTR=%s ABS=%s",
      TextIn != NULL ? L"1" : L"0",
      SimplePtr != NULL ? L"1" : L"0",
      AbsPtr != NULL ? L"1" : L"0");
    PostDisplayNoiseUpdate (Noise);
  }

  Record->Stage      = PostStageInput;
  Record->Result     = (DeviceCount > 0) ? PostResultPass : PostResultUnavailable;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the USB stage.

  Enumerates USB host controllers and attached devices.

  @param[out] Record  Stage record to fill.

  @retval EFI_SUCCESS  Stage completed.
**/
