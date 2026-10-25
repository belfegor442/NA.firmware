/** @file POST display event bridge interface. */

#ifndef WS_POST_DISPLAY_EVENTS_H_
#define WS_POST_DISPLAY_EVENTS_H_

#include <Uefi.h>

EFI_STATUS
EFIAPI
PostDisplayRegisterEventHandler (
  VOID
  );

EFI_STATUS
EFIAPI
PostDisplayUnregisterEventHandler (
  VOID
  );

#endif
