#ifndef WS_UI_SETTINGS_H_
#define WS_UI_SETTINGS_H_

#include <Uefi.h>

#define WS_UI_SETTINGS_REVISION  1
#define WS_UI_SETTINGS_VARIABLE  L"WS_FirmwareSettings"

typedef struct {
  UINT32 Revision;
  UINT8  DefaultPostMode;
  UINT8  ContinueSeconds;
  UINT8  Reserved[2];
} WS_UI_SETTINGS;

extern EFI_GUID gWsUiSettingsGuid;

EFI_STATUS
EFIAPI
UiSettingsLoad (
  OUT WS_UI_SETTINGS *Settings
  );

EFI_STATUS
EFIAPI
UiSettingsSave (
  IN CONST WS_UI_SETTINGS *Settings
  );

#endif // WS_UI_SETTINGS_H_