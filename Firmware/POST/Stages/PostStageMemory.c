/** @file WS.firmware POST stage module. */
#include <Uefi.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/PrintLib.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/MemoryAllocationLib.h>
#include <IndustryStandard/SmBios.h>
#include <Guid/SmBios.h>
#include <Protocol/BlockIo.h>
#include <Protocol/SimplePointer.h>
#include <Protocol/AbsolutePointer.h>
#include <Protocol/SimpleTextIn.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/PciRootBridgeIo.h>
#include <Protocol/UsbIo.h>
#include <Protocol/Usb2HostController.h>
#include <Protocol/SimpleNetwork.h>
#include <Guid/GlobalVariable.h>
#include <Guid/Acpi.h>
#include "WsPostManager.h"
#include "PostDisplay.h"
#include "PostStages.h"
#include "PostStagesCommon.h"

EFI_STATUS
EFIAPI
PostExecMemory (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  UINT64                  StartUs;
  EFI_STATUS              Status;
  UINTN                   MapSize;
  UINTN                   MapKey;
  UINTN                   DescriptorSize;
  UINT32                  DescriptorVersion;
  EFI_MEMORY_DESCRIPTOR   *Map;
  UINTN                   TotalPages;
  UINTN                   UsablePages;
  UINTN                   ReservedPages;
  UINTN                   AcpiReclaimPages;
  UINTN                   AcpiNvsPages;
  UINTN                   RuntimePages;
  UINTN                   MmioPages;
  UINTN                   LoaderPages;
  UINTN                   BspPages;
  UINTN                   DescriptorCount;
  UINTN                   Index;
  CHAR16                  Buf[32];

  StartUs = PostGetTimeUs ();

  PostDisplayDetail (L"Inspecting memory map", L"...");

  //
  // First call to determine buffer size.
  //
  MapSize  = 0;
  Map      = NULL;
  Status   = gBS->GetMemoryMap (&MapSize, Map, &MapKey, &DescriptorSize, &DescriptorVersion);

  if (Status == EFI_BUFFER_TOO_SMALL) {
    // Leave room for descriptors added between the size query and the
    // second GetMemoryMap call. Two descriptor-sized slots are sufficient
    // for the normal growth case and avoid the previous unit-mixing bug.
    if (DescriptorSize == 0 || DescriptorSize > (MAX_UINTN - MapSize) / 2) {
      Record->Stage      = PostStageMemory;
      Record->Result     = PostResultError;
      Record->StatusCode = EFI_OUT_OF_RESOURCES;
      Record->DurationUs = PostGetTimeUs () - StartUs;
      return EFI_SUCCESS;
    }
    MapSize += 2 * DescriptorSize;
    Status = gBS->AllocatePool (EfiBootServicesData, MapSize, (VOID **)&Map);
    if (EFI_ERROR (Status)) {
      PostDisplayDetail (L"Memory Map", L"ALLOC FAILED");
      Record->Stage      = PostStageMemory;
      Record->Result     = PostResultError;
      Record->StatusCode = Status;
      Record->DurationUs = PostGetTimeUs () - StartUs;
      return EFI_SUCCESS;
    }

    Status = gBS->GetMemoryMap (&MapSize, Map, &MapKey, &DescriptorSize, &DescriptorVersion);
  }

  if (EFI_ERROR (Status)) {
    PostDisplayDetail (L"Memory Map", L"FAILED");
    if (Map != NULL) {
      gBS->FreePool (Map);
    }
    Record->Stage      = PostStageMemory;
    Record->Result     = PostResultError;
    Record->StatusCode = Status;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    return EFI_SUCCESS;
  }

  //
  // Walk the memory map with typed breakdown.
  //
  TotalPages      = 0;
  UsablePages     = 0;
  ReservedPages   = 0;
  AcpiReclaimPages= 0;
  AcpiNvsPages    = 0;
  RuntimePages    = 0;
  MmioPages       = 0;
  LoaderPages     = 0;
  BspPages        = 0;
  DescriptorCount = 0;

  if (Map == NULL || DescriptorSize < sizeof (EFI_MEMORY_DESCRIPTOR) ||
      (MapSize % DescriptorSize) != 0) {
    Status = EFI_COMPROMISED_DATA;
  } else {
    for (Index = 0; Index < (MapSize / DescriptorSize); Index++) {
      EFI_MEMORY_DESCRIPTOR *Desc = (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)Map + (Index * DescriptorSize));
      if (Desc->NumberOfPages > (MAX_UINTN - TotalPages)) {
        Status = EFI_COMPROMISED_DATA;
        break;
      }
      TotalPages += (UINTN)Desc->NumberOfPages;
      DescriptorCount++;

      switch (Desc->Type) {
        case EfiConventionalMemory:
          UsablePages += Desc->NumberOfPages;
          break;
        case EfiReservedMemoryType:
        case EfiMemoryMappedIO:
        case EfiMemoryMappedIOPortSpace:
          ReservedPages += Desc->NumberOfPages;
          break;
        case EfiACPIReclaimMemory:
          AcpiReclaimPages += Desc->NumberOfPages;
          break;
        case EfiACPIMemoryNVS:
          AcpiNvsPages += Desc->NumberOfPages;
          break;
        case EfiRuntimeServicesCode:
        case EfiRuntimeServicesData:
          RuntimePages += Desc->NumberOfPages;
          break;
        case EfiLoaderCode:
        case EfiLoaderData:
          LoaderPages += Desc->NumberOfPages;
          break;
        case EfiBootServicesCode:
        case EfiBootServicesData:
          BspPages += Desc->NumberOfPages;
          break;
        case EfiPalCode:
          MmioPages += Desc->NumberOfPages;
          break;
        default:
          ReservedPages += Desc->NumberOfPages;
          break;
      }
    }
  }

  if (EFI_ERROR (Status)) {
    if (Map != NULL) {
      gBS->FreePool (Map);
    }
    Record->Stage      = PostStageMemory;
    Record->Result     = PostResultError;
    Record->StatusCode = Status;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    return EFI_SUCCESS;
  }

  PostDisplayDetailInt (L"Total Memory (MB)", TotalPages * EFI_PAGE_SIZE / 1024 / 1024);
  PostDisplayDetailInt (L"Usable Memory (MB)", UsablePages * EFI_PAGE_SIZE / 1024 / 1024);
  PostDisplayDetailInt (L"Reserved (MB)", ReservedPages * EFI_PAGE_SIZE / 1024 / 1024);
  PostDisplayDetailInt (L"ACPI Reclaim (KB)", AcpiReclaimPages * EFI_PAGE_SIZE / 1024);
  PostDisplayDetailInt (L"ACPI NVS (KB)", AcpiNvsPages * EFI_PAGE_SIZE / 1024);
  PostDisplayDetailInt (L"Runtime (KB)", RuntimePages * EFI_PAGE_SIZE / 1024);
  PostDisplayDetailInt (L"Loader (KB)", LoaderPages * EFI_PAGE_SIZE / 1024);
  PostDisplayDetailInt (L"Boot Services (KB)", BspPages * EFI_PAGE_SIZE / 1024);
  PostDisplayDetailInt (L"Descriptors", DescriptorCount);
  PostDisplayDetailInt (L"Descriptor Size", DescriptorSize);
  PostDisplayDetailInt (L"Map Key", MapKey);

  //
  // Technical noise: memory map raw data
  //
  {
    CHAR16 Noise[80];
    UnicodeSPrint (Noise, sizeof (Noise),
      L"MEMMAP DESC=%lu SZ=%lu KEY=%lu  TOT=%luMB",
      DescriptorCount, DescriptorSize, MapKey,
      TotalPages * EFI_PAGE_SIZE / 1024 / 1024);
    PostDisplayNoiseUpdate (Noise);
  }

  UnicodeSPrint (
    Buf, sizeof (Buf),
    L"%lu MB total, %lu MB usable",
    TotalPages * EFI_PAGE_SIZE / 1024 / 1024,
    UsablePages * EFI_PAGE_SIZE / 1024 / 1024
    );
  CopyMem (Record->Detail, Buf, sizeof (Record->Detail) - sizeof (CHAR16));
  Record->Detail[(sizeof (Record->Detail) / sizeof (CHAR16)) - 1] = L'\0';

  if (Map != NULL) {
    gBS->FreePool (Map);
  }

  Record->Stage      = PostStageMemory;
  Record->Result     = PostResultPass;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}
