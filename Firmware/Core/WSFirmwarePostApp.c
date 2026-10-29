/** @file
 *  North Assembly POST application.
 *
 *  This runs from BDS at TPL_APPLICATION, after console setup. It owns the
 *  interactive POST flow and returns control to the normal boot order.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/PrintLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Guid/GlobalVariable.h>
#include <Pi/PiFirmwareFile.h>
#include <Pi/PiFirmwareVolume.h>
#include <Protocol/FirmwareVolume2.h>
#include <Protocol/LoadedImage.h>
#include <Protocol/SimpleFileSystem.h>

#include "../POST/PostDiagnostic.h"
#include "../POST/PostDisplay.h"
#include "../POST/PostPersistence.h"
#include "../POST/WsPostManager.h"
#include "../UI/UiInput.h"
#include "../UI/UiRenderer.h"
#include "../UI/UiSettings.h"
#include "WSFirmwarePostApp.h"

STATIC
BOOLEAN
PostAppIsFirmwareVolumeImage (
  IN EFI_HANDLE ImageHandle
  )
{
  EFI_STATUS                     Status;
  EFI_LOADED_IMAGE_PROTOCOL    *LoadedImage;
  EFI_FIRMWARE_VOLUME2_PROTOCOL *FirmwareVolume;
  EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *FileSystem;

  LoadedImage = NULL;
  Status = gBS->HandleProtocol (
                  ImageHandle,
                  &gEfiLoadedImageProtocolGuid,
                  (VOID **)&LoadedImage
                  );
  if (EFI_ERROR (Status) || LoadedImage == NULL ||
      LoadedImage->DeviceHandle == NULL) {
    return FALSE;
  }

  FileSystem = NULL;
  Status = gBS->HandleProtocol (
                  LoadedImage->DeviceHandle,
                  &gEfiSimpleFileSystemProtocolGuid,
                  (VOID **)&FileSystem
                  );
  if (!EFI_ERROR (Status) && FileSystem != NULL) {
    return FALSE;
  }

  FirmwareVolume = NULL;
  Status = gBS->HandleProtocol (
                  LoadedImage->DeviceHandle,
                  &gEfiFirmwareVolume2ProtocolGuid,
                  (VOID **)&FirmwareVolume
                  );
  return (BOOLEAN)(!EFI_ERROR (Status) && FirmwareVolume != NULL);
}

STATIC
VOID
PostAppReportBootNext (
  VOID
  )
{
  EFI_STATUS Status;
  UINTN      DataSize;
  UINT16     BootNext;

  DataSize = sizeof (BootNext);
  Status = gRT->GetVariable (
                  EFI_BOOT_NEXT_VARIABLE_NAME,
                  &gEfiGlobalVariableGuid,
                  NULL,
                  &DataSize,
                  &BootNext
                  );
  if (Status == EFI_NOT_FOUND) {
    DEBUG ((DEBUG_INFO, "[NA] BootNext absent at POST application entry\n"));
  } else if (!EFI_ERROR (Status) && DataSize == sizeof (BootNext)) {
    DEBUG ((DEBUG_WARN, "[NA] BootNext remains set at POST application entry: %04x\n", BootNext));
  } else if (!EFI_ERROR (Status)) {
    DEBUG ((DEBUG_WARN, "[NA] BootNext has an invalid size at POST application entry: %lu\n", DataSize));
  } else {
    DEBUG ((DEBUG_WARN, "[NA] Could not inspect BootNext at POST application entry: %r\n", Status));
  }
}

STATIC
EFI_STATUS
EFIAPI
WSFirmwarePostAppRun (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable,
  IN BOOLEAN           Automatic
  )
{
  EFI_STATUS               Status;
  WS_POST_MANAGER_CONTEXT  PostContext;
  WS_POST_BOOT_POLICY      Policy;
  WS_POST_MODE             PostMode;
  WS_UI_SETTINGS           Settings;
  EFI_STATUS               SettingsLoadStatus;
  EFI_INPUT_KEY            Key;
  BOOLEAN                  ExitRequested;
  UINT64                   WaitStartUs;
  UINT64                   ElapsedUs;
  UINT64                   Remaining100Ns;
  UINT64                   Timeout100Ns;
  UINT32                   RemainingSeconds;
  UINT32                   AnimationFrame;

  (VOID)ImageHandle;
  if (SystemTable == NULL ||
      SystemTable->BootServices == NULL ||
      SystemTable->RuntimeServices == NULL) {
    return EFI_NOT_READY;
  }
  if (SystemTable->ConIn == NULL) {
    DEBUG ((DEBUG_ERROR, "[NA] POST application has no active keyboard input\n"));
    return EFI_ABORTED;
  }

  PostPersistenceSetEnabled (PostAppIsFirmwareVolumeImage (ImageHandle));
  if (PostPersistenceIsEnabled ()) {
    DEBUG ((DEBUG_INFO, "[NA] POST settings and history persistence enabled for firmware-volume image\n"));
  } else {
    DEBUG ((DEBUG_INFO, "[NA] POST settings and history persistence disabled for non-firmware-volume or unknown image source\n"));
  }
  PostAppReportBootNext ();

  Status = UiRendererInitialize ();
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "[NA] POST application has no active GOP framebuffer\n"));
    return EFI_ABORTED;
  }
  SettingsLoadStatus = UiSettingsLoad (&Settings);
  if (EFI_ERROR (SettingsLoadStatus) && SettingsLoadStatus != EFI_NOT_FOUND) {
    DEBUG ((DEBUG_WARN, "[NA] Firmware settings unavailable: %r\n", SettingsLoadStatus));
  }

  PostMode = Automatic
               ? PostModeDiagnostic
               : (WS_POST_MODE)Settings.DefaultPostMode;
  PostDisplayInitialScreen ();
  if (!Automatic) {
    Status = PostDiagnosticSelectMode (PostMode, &PostMode);
    if (EFI_ERROR (Status)) {
      PostMode = PostModeNormal;
    }
  }

  Status = WsPostManagerInitializeMode (PostMode);
  if (EFI_ERROR (Status)) {
    UiRenderPrintf (L"\n  POST initialization failed: %r\n", Status);
    DEBUG ((DEBUG_ERROR, "[NA] POST initialization failed: %r\n", Status));
    return EFI_ABORTED;
  }

  Status = WsPostManagerGetContext (&PostContext);
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "[NA] POST context unavailable: %r\n", Status));
    return EFI_ABORTED;
  }

  PostBootPolicyEvaluate (&PostContext, &Policy);
  PostDisplaySummary (&PostContext);

  Timeout100Ns = Policy.ShouldHalt
                   ? 0
                   : (UINT64)Settings.ContinueSeconds * 10000000ULL;
  WaitStartUs = PostGetTimeUs ();
  AnimationFrame = 0;
  for (;;) {
    Remaining100Ns = Timeout100Ns;
    if (Timeout100Ns != 0) {
      ElapsedUs = PostGetTimeUs () - WaitStartUs;
      if (ElapsedUs >= Timeout100Ns / 10) {
        break;
      }
      Remaining100Ns = Timeout100Ns - (ElapsedUs * 10);
      RemainingSeconds = (UINT32)(
                           (Remaining100Ns + 9999999ULL) / 10000000ULL
                           );
    } else {
      RemainingSeconds = 0;
    }

    PostDisplayHandoffCountdown (
      RemainingSeconds,
      Settings.ContinueSeconds,
      AnimationFrame++
      );
    if (Remaining100Ns > 1000000ULL) {
      Remaining100Ns = 1000000ULL;
    }

    Status = UiInputWaitKeyTimeout (&Key, Remaining100Ns);
    if (Status == EFI_TIMEOUT) {
      continue;
    }
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_WARN, "[NA] POST dashboard input failed: %r\n", Status));
      break;
    }
    if (Policy.ShouldHalt) {
      DEBUG ((DEBUG_WARN, "[NA] Operator continued after a required stage failure\n"));
    }

    Status = PostDisplayDashboardHandleKey (&Key, &ExitRequested);
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_WARN, "[NA] POST dashboard key handler failed: %r\n", Status));
      return Status;
    }
    if (ExitRequested) {
      break;
    }
  }

  // Returning normally lets BDS continue with the configured boot order.
  UiRenderPrintf (L"\n[WS] WS_BOOT_HANDOFF\n");
  DEBUG ((DEBUG_INFO, "[NA] POST handoff to BDS\n"));
  return EFI_SUCCESS;
}

EFI_STATUS
EFIAPI
WSFirmwarePostAppEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  return WSFirmwarePostAppRun (ImageHandle, SystemTable, FALSE);
}

EFI_STATUS
EFIAPI
WSFirmwarePostAppAutomaticEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  return WSFirmwarePostAppRun (ImageHandle, SystemTable, TRUE);
}
