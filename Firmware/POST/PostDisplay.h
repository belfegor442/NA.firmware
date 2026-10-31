/** @file WS.firmware POST display interface. */

#ifndef WS_POST_DISPLAY_H_
#define WS_POST_DISPLAY_H_

#include <Uefi.h>

#include "WsPostManager.h"
#include "PostDiagnosticTypes.h"
#include "../UI/UiSettings.h"

VOID
PostDisplayBanner (
  VOID
  );

VOID
PostDisplaySetPreviousResults (
  IN CONST WS_POST_STAGE_RECORD *Stages OPTIONAL,
  IN UINTN                       StageCount
  );

VOID
PostDisplayStageHeader (
  IN UINT8          StageNumber,
  IN CONST CHAR16   *Name,
  IN UINT8          PostCode
  );

VOID
PostDisplayDetail (
  IN CONST CHAR16   *Label,
  IN CONST CHAR16   *Value
  );

VOID
PostDisplayDetailInt (
  IN CONST CHAR16   *Label,
  IN UINT64         Value
  );

VOID
PostDisplayMemoryMapBegin (
  IN UINTN   DescriptorCount,
  IN UINT64  MaxPhysicalAddress
  );

EFI_STATUS
PostDisplayMemoryMapProgress (
  IN CONST EFI_MEMORY_DESCRIPTOR  *Descriptor,
  IN UINTN                        DescriptorIndex
  );

VOID
PostDisplayMemoryMapEnd (
  IN BOOLEAN  Successful
  );

VOID
PostDisplayStageResult (
  IN UINT8          StageNumber,
  IN UINT8          PostCode,
  IN CONST CHAR16   *Name,
  IN WS_POST_RESULT Result,
  IN UINT64         DurationUs
  );

VOID
PostDisplayResult (
  IN WS_POST_RESULT Result,
  IN UINT64         DurationUs
  );

VOID
PostDisplaySummary (
  IN WS_POST_MANAGER_CONTEXT *Context
  );

VOID
PostDisplayHandoffCountdown (
  IN UINT32 SecondsRemaining,
  IN UINT32 TotalSeconds,
  IN UINT32 AnimationFrame
  );

VOID
PostDisplayCompactSummary (
  IN WS_POST_MANAGER_CONTEXT *Context
  );

VOID
PostDisplaySetupPage (
  IN CONST WS_POST_MANAGER_CONTEXT *Context,
  IN UINTN                         SelectedPage,
  IN CONST WS_UI_SETTINGS          *Settings,
  IN BOOLEAN                       SettingsDirty,
  IN EFI_STATUS                    SettingsStatus
  );

VOID
PostDisplayBiosSetupPage (
  IN CONST WS_POST_MANAGER_CONTEXT *Context,
  IN UINTN                         SelectedPage,
  IN CONST WS_UI_SETTINGS          *Settings,
  IN BOOLEAN                       SettingsDirty,
  IN EFI_STATUS                    SettingsStatus
  );

UINT64
PostGetTimeUs (
  VOID
  );

UINT64
PostDisplayGetAnimationDelayUs (
  VOID
  );

UINT64
PostDisplayGetElapsedTimeUs (
  IN UINT64  TimestampUs
  );

VOID
PostDisplaySetMode (
  IN WS_POST_MODE Mode
  );

VOID
PostDisplayModeSelection (
  IN WS_POST_MODE CurrentMode
  );

VOID
PostDisplayInitialScreen (
  VOID
  );

VOID
PostDisplayDiagnosticHeader (
  IN CONST WS_POST_MANAGER_CONTEXT *Context
  );

VOID
PostDisplayBurnInHeader (
  IN UINT8        CurrentRun,
  IN UINT8        TotalRuns,
  IN CONST CHAR16 *StageName
  );

VOID
PostDisplayBurnInRunResult (
  IN UINT8          Run,
  IN UINT8          Total,
  IN WS_POST_RESULT Result,
  IN UINT64         DurationUs
  );

VOID
PostDisplayBurnInSummary (
  IN CONST WS_POST_BURNIN_RESULT *Result
  );

VOID
PostDisplayErrorScreen (
  IN UINT8          PostCode,
  IN CONST CHAR16   *DeviceName,
  IN WS_POST_RESULT Result,
  IN CONST CHAR16   *Message
  );

VOID
PostDisplayNoiseUpdate (
  IN CONST CHAR16 *Line
  );

VOID
PostDisplayPciInventoryBegin (
  VOID
  );

VOID
PostDisplayPciDevice (
  IN UINTN Segment,
  IN UINTN Bus,
  IN UINTN Device,
  IN UINTN Function,
  IN UINT16 VendorId,
  IN UINT16 DeviceId,
  IN UINT8 BaseClass,
  IN UINT8 SubClass
  );

VOID
PostDisplayPciInventoryEnd (
  IN UINTN DeviceCount,
  IN UINTN ReadErrors
  );

VOID
PostDisplayRecordEvent (
  IN CONST WS_POST_EVENT *Event
  );

EFI_STATUS
EFIAPI
PostDisplayReadNvmeTemperature (
  OUT INT16 *MinimumTemperatureC,
  OUT INT16 *MaximumTemperatureC,
  OUT UINTN *ControllersRead,
  OUT UINTN *ControllersFailed
  );

EFI_STATUS
PostDisplayDashboardHandleKey (
  IN CONST EFI_INPUT_KEY *Key,
  OUT BOOLEAN             *ExitRequested
  );

#endif // WS_POST_DISPLAY_H_
