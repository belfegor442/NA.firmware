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
PostExecEntry (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  Record->Stage      = PostStageEntry;
  Record->Result     = PostResultPass;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = 0;
  Record->PostCode   = WS_POST_CODE_ENTRY;
  CopyMem (Record->Detail, L"POST initialized", sizeof (L"POST initialized"));
  return EFI_SUCCESS;
}

/**
  Execute the FIRMWARE stage.

  Validates the UEFI environment and reports firmware information.

  @param[out] Record  Stage record to fill.

  @retval EFI_SUCCESS  Stage completed.
**/
