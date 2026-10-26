/** @file Shared entry point declaration for the POST application. */
#ifndef WS_FIRMWARE_POST_APP_H_
#define WS_FIRMWARE_POST_APP_H_

#include <Uefi.h>

EFI_STATUS
EFIAPI
WSFirmwarePostAppEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  );

EFI_STATUS
EFIAPI
WSFirmwarePostAppAutomaticEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  );

#endif
