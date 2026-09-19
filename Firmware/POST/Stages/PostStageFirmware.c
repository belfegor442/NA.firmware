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
PostExecFirmware (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  UINT64       StartUs;
  WS_POST_RESULT Result;
  EFI_STATUS   Status;
  STATIC CHAR16       Buf[32];

  StartUs = PostGetTimeUs ();
  Result  = PostResultPass;
  Status  = EFI_SUCCESS;

  PostDisplayDetail (L"Checking UEFI environment", L"...");

  //
  // System Table
  //
  if (gST == NULL) {
    PostDisplayDetail (L"System Table", L"NULL");
    Result = PostResultError;
    Status = EFI_UNSUPPORTED;
  } else {
    PostDisplayDetail (L"System Table", L"OK");

    //
    // Firmware vendor and revision.
    //
    if (gST->FirmwareVendor != NULL) {
      PostAsciiToUnicode ((CONST CHAR8 *)gST->FirmwareVendor, Buf, 32);
      PostDisplayDetail (L"UEFI Vendor", Buf);
    }

    PostDisplayDetailInt (L"UEFI Revision",
      (gST->Hdr.Revision >> 16) * 100 + (gST->Hdr.Revision & 0xFFFF));
  }

  //
  // Boot Services
  //
  if (gBS == NULL) {
    PostDisplayDetail (L"Boot Services", L"NULL");
    Result = PostResultError;
  } else {
    PostDisplayDetail (L"Boot Services", L"OK");
  }

  //
  // Runtime Services
  //
  if (gRT == NULL) {
    PostDisplayDetail (L"Runtime Services", L"NULL");
    Result = PostResultError;
  } else {
    PostDisplayDetail (L"Runtime Services", L"OK");
  }

  //
  // Configuration Tables
  //
  if (gST != NULL && gST->ConfigurationTable != NULL && gST->NumberOfTableEntries > 0) {
    PostDisplayDetailInt (L"Configuration Tables", gST->NumberOfTableEntries);
  } else {
    PostDisplayDetail (L"Configuration Tables", L"NONE");
    if (Result == PostResultPass) {
      Result = PostResultWarning;
    }
  }

  //
  // Technical noise: UEFI environment
  //
  {
    CHAR16 Noise[80];
    UINT32 Rev = gST != NULL ? gST->Hdr.Revision : 0;
    UINTN  CfgCount = gST != NULL ? gST->NumberOfTableEntries : 0;
    UnicodeSPrint (Noise, sizeof (Noise),
      L"UEFI REV 0x%04X  CFG=%lu  ST=0x%lX",
      Rev, CfgCount, (UINT64)(UINTN)gST);
    PostDisplayNoiseUpdate (Noise);
  }

  Record->Stage      = PostStageFirmware;
  Record->Result     = Result;
  Record->StatusCode = Status;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the CPU stage.

  Detects processor vendor, brand string, family, model, stepping,
  logical processors, and feature flags.

  @param[out] Record  Stage record to fill.

  @retval EFI_SUCCESS  Stage completed.
**/
