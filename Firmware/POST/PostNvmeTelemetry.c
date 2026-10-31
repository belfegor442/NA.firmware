/** @file Read-only NVMe SMART telemetry for POST. */

#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include <Library/UefiLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/NvmExpressPassthru.h>
#include <IndustryStandard/Nvme.h>

#include "PostDisplay.h"
#include "PostNvmeTelemetry.h"

STATIC EFI_STATUS mTemperatureStatus = EFI_NOT_READY;
STATIC INT16      mMinimumTemperatureC;
STATIC INT16      mMaximumTemperatureC;
STATIC UINTN      mControllersRead;
STATIC UINTN      mControllersFailed;

STATIC
VOID
PostNvmeTelemetrySetResult (
  IN EFI_STATUS Status,
  IN INT16      MinimumTemperatureC,
  IN INT16      MaximumTemperatureC,
  IN UINTN      ControllersRead,
  IN UINTN      ControllersFailed
  )
{
  mTemperatureStatus = Status;
  mMinimumTemperatureC = MinimumTemperatureC;
  mMaximumTemperatureC = MaximumTemperatureC;
  mControllersRead = ControllersRead;
  mControllersFailed = ControllersFailed;
}

EFI_STATUS
EFIAPI
PostDisplayReadNvmeTemperature (
  OUT INT16 *MinimumTemperatureC,
  OUT INT16 *MaximumTemperatureC,
  OUT UINTN *ControllersRead,
  OUT UINTN *ControllersFailed
  )
{
  EFI_STATUS                                Status;
  EFI_STATUS                                ProbeStatus;
  EFI_HANDLE                                *Handles;
  UINTN                                     HandleCount;
  UINTN                                     Index;
  EFI_NVM_EXPRESS_PASS_THRU_PROTOCOL        *PassThru;
  EFI_NVM_EXPRESS_PASS_THRU_COMMAND_PACKET  Packet;
  EFI_NVM_EXPRESS_COMMAND                   Command;
  EFI_NVM_EXPRESS_COMPLETION                Completion;
  NVME_ADMIN_GET_LOG_PAGE                   GetLogPage;
  NVME_SMART_HEALTH_INFO_LOG                *SmartLog;
  VOID                                      *Allocation;
  VOID                                      *AlignedBuffer;
  UINTN                                     Alignment;
  UINTN                                     AllocationSize;
  UINTN                                     AlignedAddress;
  UINT16                                    TemperatureKelvin;
  INT16                                     TemperatureC;
  BOOLEAN                                   HasTemperature;

  if (MinimumTemperatureC == NULL || MaximumTemperatureC == NULL ||
      ControllersRead == NULL || ControllersFailed == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *MinimumTemperatureC = 0;
  *MaximumTemperatureC = 0;
  *ControllersRead = 0;
  *ControllersFailed = 0;
  Handles = NULL;
  HandleCount = 0;
  HasTemperature = FALSE;

  if (gBS == NULL || gBS->LocateHandleBuffer == NULL ||
      gBS->HandleProtocol == NULL || gBS->AllocatePool == NULL ||
      gBS->FreePool == NULL) {
    Status = EFI_NOT_READY;
    goto Done;
  }

  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiNvmExpressPassThruProtocolGuid,
                  NULL,
                  &HandleCount,
                  &Handles
                  );
  if (EFI_ERROR (Status)) {
    if (Handles != NULL) {
      gBS->FreePool (Handles);
    }
    if (Status == EFI_NOT_FOUND) {
      Status = EFI_NOT_FOUND;
      goto Done;
    }
    goto Done;
  }

  if (HandleCount == 0 || Handles == NULL) {
    if (Handles != NULL) {
      gBS->FreePool (Handles);
    }
    Status = EFI_NOT_FOUND;
    goto Done;
  }

  ProbeStatus = EFI_SUCCESS;
  for (Index = 0; Index < HandleCount; Index++) {
    PassThru = NULL;
    Status = gBS->HandleProtocol (
                    Handles[Index],
                    &gEfiNvmExpressPassThruProtocolGuid,
                    (VOID **)&PassThru
                    );
    if (EFI_ERROR (Status) || PassThru == NULL || PassThru->Mode == NULL ||
        PassThru->PassThru == NULL) {
      (*ControllersFailed)++;
      ProbeStatus = EFI_DEVICE_ERROR;
      continue;
    }

    Alignment = PassThru->Mode->IoAlign;
    if (Alignment == 0) {
      Alignment = 1;
    }
    if (((Alignment & (Alignment - 1)) != 0) ||
        (Alignment - 1) > MAX_UINTN - sizeof (*SmartLog)) {
      (*ControllersFailed)++;
      ProbeStatus = EFI_UNSUPPORTED;
      continue;
    }

    AllocationSize = sizeof (*SmartLog) + Alignment - 1;
    Allocation = NULL;
    Status = gBS->AllocatePool (
                    EfiBootServicesData,
                    AllocationSize,
                    &Allocation
                    );
    if (EFI_ERROR (Status)) {
      (*ControllersFailed)++;
      ProbeStatus = Status;
      continue;
    }

    if ((UINTN)Allocation > MAX_UINTN - (Alignment - 1)) {
      gBS->FreePool (Allocation);
      (*ControllersFailed)++;
      ProbeStatus = EFI_BAD_BUFFER_SIZE;
      continue;
    }

    AlignedAddress = ((UINTN)Allocation + Alignment - 1) & ~(Alignment - 1);
    AlignedBuffer = (VOID *)AlignedAddress;
    SmartLog = (NVME_SMART_HEALTH_INFO_LOG *)AlignedBuffer;
    ZeroMem (SmartLog, sizeof (*SmartLog));
    ZeroMem (&Packet, sizeof (Packet));
    ZeroMem (&Command, sizeof (Command));
    ZeroMem (&Completion, sizeof (Completion));
    ZeroMem (&GetLogPage, sizeof (GetLogPage));

    GetLogPage.Lid = LID_SMART_INFO;
    GetLogPage.Numd = (sizeof (*SmartLog) / sizeof (UINT32)) - 1;
    Command.Cdw0.Opcode = NVME_ADMIN_GET_LOG_PAGE_CMD;
    // SMART / Health Information is controller-wide, not namespace-scoped.
    Command.Nsid = 0xFFFFFFFF;
    Command.Flags = CDW10_VALID;
    CopyMem (&Command.Cdw10, &GetLogPage, sizeof (GetLogPage));
    Packet.TransferBuffer = SmartLog;
    Packet.TransferLength = sizeof (*SmartLog);
    Packet.CommandTimeout = EFI_TIMER_PERIOD_SECONDS (5);
    Packet.QueueType = NVME_ADMIN_QUEUE;
    Packet.NvmeCmd = &Command;
    Packet.NvmeCompletion = &Completion;

    Status = PassThru->PassThru (PassThru, 0, &Packet, NULL);
    if (!EFI_ERROR (Status)) {
      TemperatureKelvin = SmartLog->CompositeTemp;
    }
    gBS->FreePool (Allocation);
    if (EFI_ERROR (Status)) {
      (*ControllersFailed)++;
      ProbeStatus = Status;
      continue;
    }

    if ((TemperatureKelvin == 0) || (TemperatureKelvin == MAX_UINT16)) {
      (*ControllersFailed)++;
      ProbeStatus = EFI_NOT_FOUND;
      continue;
    }

    TemperatureC = (INT16)TemperatureKelvin - 273;
    if (!HasTemperature) {
      *MinimumTemperatureC = TemperatureC;
      *MaximumTemperatureC = TemperatureC;
      HasTemperature = TRUE;
    } else {
      if (TemperatureC < *MinimumTemperatureC) {
        *MinimumTemperatureC = TemperatureC;
      }
      if (TemperatureC > *MaximumTemperatureC) {
        *MaximumTemperatureC = TemperatureC;
      }
    }
    (*ControllersRead)++;
  }

  gBS->FreePool (Handles);
  Status = HasTemperature ? EFI_SUCCESS : ProbeStatus;

Done:
  PostNvmeTelemetrySetResult (
    Status,
    *MinimumTemperatureC,
    *MaximumTemperatureC,
    *ControllersRead,
    *ControllersFailed
    );
  return Status;
}

EFI_STATUS
EFIAPI
PostNvmeTelemetryGetLastResult (
  OUT INT16 *MinimumTemperatureC,
  OUT INT16 *MaximumTemperatureC,
  OUT UINTN *ControllersRead,
  OUT UINTN *ControllersFailed
  )
{
  if (MinimumTemperatureC == NULL || MaximumTemperatureC == NULL ||
      ControllersRead == NULL || ControllersFailed == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *MinimumTemperatureC = mMinimumTemperatureC;
  *MaximumTemperatureC = mMaximumTemperatureC;
  *ControllersRead = mControllersRead;
  *ControllersFailed = mControllersFailed;
  return mTemperatureStatus;
}

VOID
EFIAPI
PostNvmeTelemetryReset (
  VOID
  )
{
  PostNvmeTelemetrySetResult (EFI_NOT_READY, 0, 0, 0, 0);
}
