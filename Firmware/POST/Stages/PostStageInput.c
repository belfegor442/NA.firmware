/** @file Check UEFI console input and pointer protocols. */
#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/PrintLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Protocol/SimplePointer.h>
#include <Protocol/AbsolutePointer.h>
#include "WsPostManager.h"
#include "PostDisplay.h"
#include "PostStages.h"

STATIC
EFI_STATUS
PostInputCountProtocol (
  IN  EFI_GUID *ProtocolGuid,
  OUT UINTN    *Count
  )
{
  EFI_STATUS Status;
  EFI_HANDLE *Handles;

  if (ProtocolGuid == NULL || Count == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  Handles = NULL;
  *Count = 0;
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

  return gBS->FreePool (Handles);
}

EFI_STATUS
EFIAPI
PostExecInput (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  UINT64  StartUs;
  UINTN   PointerCount;
  UINTN   SimplePointerCount;
  UINTN   AbsolutePointerCount;
  BOOLEAN ConsoleInputReady;
  EFI_STATUS Status;
  EFI_STATUS AbsoluteStatus;
  CHAR16  Detail[WS_POST_DETAIL_MAX];

  if (Record == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  StartUs = PostGetTimeUs ();

  ConsoleInputReady = (gST != NULL && gST->ConIn != NULL &&
                       gST->ConIn->ReadKeyStroke != NULL &&
                       gST->ConIn->WaitForKey != NULL);
  SimplePointerCount = 0;
  AbsolutePointerCount = 0;
  Status = PostInputCountProtocol (&gEfiSimplePointerProtocolGuid, &SimplePointerCount);
  AbsoluteStatus = PostInputCountProtocol (&gEfiAbsolutePointerProtocolGuid, &AbsolutePointerCount);

  if (Status == EFI_SUCCESS && EFI_ERROR (AbsoluteStatus)) {
    Status = AbsoluteStatus;
  }
  if (AbsolutePointerCount > MAX_UINTN - SimplePointerCount) {
    Status = EFI_COMPROMISED_DATA;
    PointerCount = 0;
  } else {
    PointerCount = SimplePointerCount + AbsolutePointerCount;
  }

  UnicodeSPrint (
    Detail,
    sizeof (Detail),
    L"UEFI console input %s, %lu pointer device(s)",
    ConsoleInputReady ? L"available" : L"not available",
    PointerCount
    );
  UnicodeSPrint (Record->Detail, sizeof (Record->Detail), L"%s", Detail);
  PostDisplayDetail (L"Input", Detail);

  Record->Stage      = PostStageInput;
  Record->Result     = EFI_ERROR (Status) ? PostResultWarning :
                       ConsoleInputReady ? PostResultPass : PostResultUnavailable;
  Record->StatusCode = EFI_ERROR (Status) ? Status :
                       ConsoleInputReady ? EFI_SUCCESS : EFI_NOT_READY;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}
