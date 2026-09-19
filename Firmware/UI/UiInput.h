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

#endif
