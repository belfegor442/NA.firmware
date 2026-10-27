/** @file WS.firmware NVMe telemetry interface. */

#ifndef WS_POST_NVME_TELEMETRY_H_
#define WS_POST_NVME_TELEMETRY_H_

#include <Uefi.h>

EFI_STATUS
EFIAPI
PostNvmeTelemetryGetLastResult (
  OUT INT16 *MinimumTemperatureC,
  OUT INT16 *MaximumTemperatureC,
  OUT UINTN *ControllersRead,
  OUT UINTN *ControllersFailed
  );

VOID
EFIAPI
PostNvmeTelemetryReset (
  VOID
  );

#endif
