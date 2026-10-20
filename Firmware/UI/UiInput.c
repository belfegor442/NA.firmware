/** @file Shared firmware UI input helpers. */
#include <Uefi.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/BaseMemoryLib.h>
#include "UiInput.h"

///
/// Polling granularity for UiInputWaitKeyTimeout, in microseconds.
///
#define WS_INPUT_POLL_SLICE_US  100000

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
UiInputWaitKeyTimeout (
  OUT EFI_INPUT_KEY *Key,
  IN  UINT64        Timeout100Ns
  )
{
  UINT64      Remaining;
  UINT64      SliceNs;
  EFI_STATUS  Status;

  if (Key == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (gST == NULL || gST->ConIn == NULL || gBS == NULL) {
    return EFI_NOT_READY;
  }

  ZeroMem (Key, sizeof (*Key));

  if (gST->ConIn->WaitForKey == NULL) {
    return EFI_NOT_READY;
  }

  Remaining = Timeout100Ns;
  SliceNs   = (UINT64)WS_INPUT_POLL_SLICE_US * 10;

  for (;;) {
    Status = gST->ConIn->ReadKeyStroke (gST->ConIn, Key);
    if (!EFI_ERROR (Status)) {
      return EFI_SUCCESS;
    }

    if (Timeout100Ns == 0) {
      gBS->Stall (WS_INPUT_POLL_SLICE_US);
      continue;
    }

    if (Remaining <= SliceNs) {
      return EFI_TIMEOUT;
    }

    Remaining -= SliceNs;
    gBS->Stall (WS_INPUT_POLL_SLICE_US);
  }
}

EFI_STATUS
EFIAPI
UiInputWaitKey (
  OUT EFI_INPUT_KEY *Key
  )
{
  return UiInputWaitKeyTimeout (Key, 0);
}
