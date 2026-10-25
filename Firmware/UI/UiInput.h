/** @file Shared firmware UI input helpers. */

#ifndef WS_UI_INPUT_H_
#define WS_UI_INPUT_H_

#include <Uefi.h>

/**
  Reads a key from the UEFI console without waiting.

  @param[out] Key  Receives the key if one is available.

  @retval EFI_SUCCESS             A key was read.
  @retval EFI_INVALID_PARAMETER   Key is NULL.
  @retval EFI_NOT_READY           No console input is available or no key is ready.
**/
EFI_STATUS
EFIAPI
UiInputReadKey (
  OUT EFI_INPUT_KEY *Key
  );

/**
  Waits for a key press indefinitely.

  @param[out] Key  Receives the key that ends the wait.

  @retval EFI_SUCCESS             A key was consumed.
  @retval EFI_INVALID_PARAMETER   Key is NULL.
  @retval EFI_NOT_READY           No console input is available.
**/
EFI_STATUS
EFIAPI
UiInputWaitKey (
  OUT EFI_INPUT_KEY *Key
  );

/**
  Waits for a key press or an optional timeout.

  This helper uses UEFI WaitForEvent and must be called at TPL_APPLICATION.
  The POST application is launched by BDS, so interactive input runs in the
  correct UEFI execution context.

  @param[out] Key           Receives the key that ended the wait.
  @param[in]  Timeout100Ns  Timeout in 100ns units. 0 waits indefinitely.

  @retval EFI_SUCCESS             A key was consumed.
  @retval EFI_TIMEOUT             The timeout elapsed without a key press.
  @retval EFI_INVALID_PARAMETER   Key is NULL.
  @retval EFI_NOT_READY           No console input is available.
  @retval Others                  A UEFI Boot Services operation failed.
**/
EFI_STATUS
EFIAPI
UiInputWaitKeyTimeout (
  OUT EFI_INPUT_KEY *Key,
  IN  UINT64         Timeout100Ns
  );

#endif /* WS_UI_INPUT_H_ */