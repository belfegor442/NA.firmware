#include <Uefi.h>

#include <Library/BaseMemoryLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>

#include "../POST/PostPersistence.h"
#include "UiSettings.h"

EFI_GUID gWsUiSettingsGuid = {
  0xC4A9B46D,
  0x3D25,
  0x4DA9,
  { 0x91, 0x50, 0xAA, 0x7B, 0x2E, 0x4F, 0x63, 0x18 }
};

STATIC
VOID
UiSettingsSetDefaults (
  OUT WS_UI_SETTINGS *Settings
  )
{
  ZeroMem (Settings, sizeof (*Settings));

  Settings->Revision        = WS_UI_SETTINGS_REVISION;
  Settings->DefaultPostMode = 3;

  // Allow unattended POST runs to continue without waiting indefinitely.
  Settings->ContinueSeconds = 10;
}

STATIC
BOOLEAN
UiSettingsIsValid (
  IN CONST WS_UI_SETTINGS *Settings
  )
{
  if (Settings == NULL) {
    return FALSE;
  }

  return (BOOLEAN)(
           Settings->Revision == WS_UI_SETTINGS_REVISION &&
           Settings->DefaultPostMode < 4 &&
           Settings->ContinueSeconds <= 60 &&
           Settings->Reserved[0] == 0 &&
           Settings->Reserved[1] == 0
           );
}

EFI_STATUS
EFIAPI
UiSettingsLoad (
  OUT WS_UI_SETTINGS *Settings
  )
{
  EFI_STATUS      Status;
  UINTN           Size;
  WS_UI_SETTINGS  Stored;

  if (Settings == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  UiSettingsSetDefaults (Settings);

  if (gRT == NULL || gRT->GetVariable == NULL) {
    return EFI_NOT_READY;
  }

  ZeroMem (&Stored, sizeof (Stored));
  Size = sizeof (Stored);

  Status = gRT->GetVariable (
                  WS_UI_SETTINGS_VARIABLE,
                  &gWsUiSettingsGuid,
                  NULL,
                  &Size,
                  &Stored
                  );

  if (EFI_ERROR (Status)) {
    return Status;
  }

  if (Size != sizeof (Stored) || !UiSettingsIsValid (&Stored)) {
    return EFI_COMPROMISED_DATA;
  }

  CopyMem (Settings, &Stored, sizeof (*Settings));

  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
UiSettingsSave (
  IN CONST WS_UI_SETTINGS *Settings
  )
{
  if (!PostPersistenceIsEnabled ()) {
    return EFI_WRITE_PROTECTED;
  }

  if (!UiSettingsIsValid (Settings)) {
    return EFI_INVALID_PARAMETER;
  }

  if (gRT == NULL || gRT->SetVariable == NULL) {
    return EFI_NOT_READY;
  }

  return gRT->SetVariable (
                WS_UI_SETTINGS_VARIABLE,
                &gWsUiSettingsGuid,
                EFI_VARIABLE_NON_VOLATILE |
                EFI_VARIABLE_BOOTSERVICE_ACCESS |
                EFI_VARIABLE_RUNTIME_ACCESS,
                sizeof (*Settings),
                (VOID *)Settings
                );
}