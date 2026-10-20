/** @file Shared firmware UI input helpers. */
#ifndef WS_UI_INPUT_H_
#define WS_UI_INPUT_H_

#include <Uefi.h>

EFI_STATUS
EFIAPI
UiInputReadKey (
  OUT EFI_INPUT_KEY *Key
  );

EFI_STATUS
EFIAPI
UiInputWaitKey (
  OUT EFI_INPUT_KEY *Key
  );

/**
  Wait for a key press or an optional timeout.

  gBS->WaitForEvent() may only be called at TPL_APPLICATION, but POST runs
  from the EndOfDxe notification at TPL_CALLBACK. This helper therefore polls
  ReadKeyStroke and Stall, which are legal at any TPL.

  @param[out] Key         Receives the key that ended the wait.
  @param[in]  Timeout100Ns Timeout in 100ns units. 0 waits indefinitely.

  @retval EFI_SUCCESS  A key was consumed.
  @retval EFI_TIMEOUT  The timeout elapsed without a key press.
  @retval EFI_INVALID_PARAMETER  Key is NULL.
  @retval EFI_NOT_READY  No console input is available.
**/
EFI_STATUS
EFIAPI
UiInputWaitKeyTimeout (
  OUT EFI_INPUT_KEY *Key,
  IN  UINT64        Timeout100Ns
  );

#endif
