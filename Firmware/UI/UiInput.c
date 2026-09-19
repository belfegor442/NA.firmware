/** @file Shared firmware UI input helpers. */
#include <Uefi.h>
#include <Library/UefiBootServicesTableLib.h>
#include "../UI/UiInput.h"

EFI_STATUS
EFIAPI
UiInputReadKey (
  OUT EFI_INPUT_KEY *Key
  )
{
  if (Key == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (gST == NULL || gST->ConIn == NULL) {
    return EFI_NOT_READY;
  }

  return gST->ConIn->ReadKeyStroke (gST->ConIn, Key);
}

EFI_STATUS
EFIAPI
UiInputWaitKey (
  OUT EFI_INPUT_KEY *Key
  )
{
  EFI_STATUS Status;
  EFI_EVENT Event;
  UINTN Index;

  if (Key == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (gST == NULL || gST->ConIn == NULL || gBS == NULL) {
    return EFI_NOT_READY;
  }

  Event = gST->ConIn->WaitForKey;
  if (Event == NULL) {
    return EFI_NOT_READY;
  }

  Status = gBS->WaitForEvent (1, &Event, &Index);
  if (EFI_ERROR (Status)) {
    return Status;
  }

  return gST->ConIn->ReadKeyStroke (gST->ConIn, Key);
}
