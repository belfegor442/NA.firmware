/** @file Shared UEFI console input helpers. */
#include <Uefi.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/BaseMemoryLib.h>
#include "UiInput.h"

EFI_STATUS
EFIAPI
UiInputReadKey (
  OUT EFI_INPUT_KEY *Key
  )
{
  if (Key == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (gST == NULL || gST->ConIn == NULL ||
      gST->ConIn->ReadKeyStroke == NULL) {
    return EFI_NOT_READY;
  }

  return gST->ConIn->ReadKeyStroke (gST->ConIn, Key);
}

EFI_STATUS
EFIAPI
UiInputWaitKeyTimeout (
  OUT EFI_INPUT_KEY *Key,
  IN  UINT64         Timeout100Ns
  )
{
  EFI_STATUS Status;
  EFI_EVENT  TimerEvent;
  EFI_EVENT  Events[2];
  UINTN      EventCount;
  UINTN      EventIndex;

  if (Key == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  ZeroMem (Key, sizeof (*Key));

  if (gST == NULL || gST->ConIn == NULL ||
      gST->ConIn->ReadKeyStroke == NULL ||
      gST->ConIn->WaitForKey == NULL || gBS == NULL ||
      gBS->WaitForEvent == NULL || gBS->CreateEvent == NULL ||
      gBS->SetTimer == NULL || gBS->CloseEvent == NULL) {
    return EFI_NOT_READY;
  }

  TimerEvent = NULL;
  Events[0] = gST->ConIn->WaitForKey;
  EventCount = 1;

  if (Timeout100Ns != 0) {
    Status = gBS->CreateEvent (
                    EVT_TIMER,
                    TPL_APPLICATION,
                    NULL,
                    NULL,
                    &TimerEvent
                    );
    if (EFI_ERROR (Status)) {
      return Status;
    }

    Status = gBS->SetTimer (
                    TimerEvent,
                    TimerRelative,
                    Timeout100Ns
                    );
    if (EFI_ERROR (Status)) {
      gBS->CloseEvent (TimerEvent);
      return Status;
    }

    Events[1] = TimerEvent;
    EventCount = 2;
  }

  for (;;) {
    Status = gBS->WaitForEvent (
                    EventCount,
                    Events,
                    &EventIndex
                    );
    if (EFI_ERROR (Status)) {
      break;
    }

    if (EventCount == 2 && EventIndex == 1) {
      Status = EFI_TIMEOUT;
      break;
    }

    Status = gST->ConIn->ReadKeyStroke (gST->ConIn, Key);
    if (Status != EFI_NOT_READY) {
      break;
    }
  }

  if (TimerEvent != NULL) {
    (VOID)gBS->SetTimer (TimerEvent, TimerCancel, 0);
    (VOID)gBS->CloseEvent (TimerEvent);
  }

  return Status;
}

EFI_STATUS
EFIAPI
UiInputWaitKey (
  OUT EFI_INPUT_KEY *Key
  )
{
  return UiInputWaitKeyTimeout (Key, 0);
}