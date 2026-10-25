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

#define WS_POST_MEMORY_TEST_PAGES  256
#define WS_POST_MEMORY_TEST_PASSES 4

STATIC
UINT32
PostMemoryTestPattern (
  IN UINTN  WordIndex,
  IN UINTN  Pass
  )
{
  switch (Pass) {
    case 0:
      return 0;
    case 1:
      return MAX_UINT32;
    case 2:
      return (UINT32)WordIndex;
    default:
      return ~(UINT32)WordIndex;
  }
}

STATIC
EFI_STATUS
PostMemoryTestScratchPages (
  OUT BOOLEAN  *Mismatch,
  OUT UINTN    *FailedWord
  )
{
  EFI_STATUS            Status;
  EFI_STATUS            FreeStatus;
  EFI_PHYSICAL_ADDRESS  BaseAddress;
  volatile UINT32       *Words;
  UINTN                 WordCount;
  UINTN                 Pass;
  UINTN                 Index;

  if (Mismatch == NULL || FailedWord == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *Mismatch = FALSE;
  *FailedWord = 0;
  BaseAddress = 0;
  Status = gBS->AllocatePages (
                  AllocateAnyPages,
                  EfiBootServicesData,
                  WS_POST_MEMORY_TEST_PAGES,
                  &BaseAddress
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Words = (volatile UINT32 *)(UINTN)BaseAddress;
  WordCount = (WS_POST_MEMORY_TEST_PAGES * EFI_PAGE_SIZE) / sizeof (*Words);

  // Write then verify four complementary/address-based patterns in firmware-
  // allocated RAM. The pages are released on every path after the probe.
  for (Pass = 0; Pass < WS_POST_MEMORY_TEST_PASSES; Pass++) {
    for (Index = 0; Index < WordCount; Index++) {
      Words[Index] = PostMemoryTestPattern (Index, Pass);
    }

    for (Index = 0; Index < WordCount; Index++) {
      if (Words[Index] != PostMemoryTestPattern (Index, Pass)) {
        *Mismatch = TRUE;
        *FailedWord = Index;
        break;
      }
    }

    if (*Mismatch) {
      break;
    }
  }

  FreeStatus = gBS->FreePages (BaseAddress, WS_POST_MEMORY_TEST_PAGES);
  return EFI_ERROR (FreeStatus) ? FreeStatus : EFI_SUCCESS;
}

STATIC
BOOLEAN
PostMemoryAddPages (
  IN OUT UINTN *Total,
  IN UINT64    Pages
  )
{
  if (Total == NULL || Pages > (UINT64)(MAX_UINTN - *Total)) {
    return FALSE;
  }

  *Total += (UINTN)Pages;
  return TRUE;
}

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
  UINTN                   AddressablePages;
  UINTN                   UsablePages;
  UINTN                   ReservedPages;
  UINTN                   AcpiReclaimPages;
  UINTN                   AcpiNvsPages;
  UINTN                   RuntimePages;
  UINTN                   LoaderPages;
  UINTN                   BspPages;
  UINTN                   DescriptorCount;
  UINTN                   Index;
  UINTN                   MapCapacity;
  UINTN                   Attempt;
  EFI_STATUS              ScratchStatus;
  BOOLEAN                 MemoryMismatch;
  BOOLEAN                 MapReady;
  UINTN                   FailedWord;

  StartUs = PostGetTimeUs ();

  if (Record == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  PostDisplayDetail (L"Inspecting memory map", L"...");

  ScratchStatus = PostMemoryTestScratchPages (&MemoryMismatch, &FailedWord);
  if (MemoryMismatch) {
    PostDisplayDetail (L"Scratch RAM test", L"DATA MISMATCH");
  } else if (EFI_ERROR ((EFI_STATUS)ScratchStatus)) {
    PostDisplayDetail (L"Scratch RAM test", L"COULD NOT RUN");
  } else {
    PostDisplayDetail (L"Scratch RAM test", L"1 MB, 4 patterns: PASS");
  }

  //
  // Retry with additional descriptor headroom if the map grows while the
  // buffer is allocated. GetMemoryMap may legitimately return a larger size
  // after AllocatePool adds its own descriptor.
  //
  MapSize = 0;
  MapCapacity = 0;
  Map = NULL;
  DescriptorSize = 0;
  DescriptorVersion = 0;
  Status = EFI_BUFFER_TOO_SMALL;
  MapReady = FALSE;
  for (Attempt = 0; Attempt < 3; Attempt++) {
    MapSize = MapCapacity;
    Status = gBS->GetMemoryMap (&MapSize, Map, &MapKey, &DescriptorSize, &DescriptorVersion);
    if (Status != EFI_BUFFER_TOO_SMALL) {
      MapReady = !EFI_ERROR (Status);
      break;
    }

    if (DescriptorSize == 0 || DescriptorSize > (MAX_UINTN - MapSize) / 2) {
      Status = EFI_OUT_OF_RESOURCES;
      break;
    }

    if (Map != NULL) {
      gBS->FreePool (Map);
      Map = NULL;
    }

    MapCapacity = MapSize + 2 * DescriptorSize;
    Status = gBS->AllocatePool (EfiBootServicesData, MapCapacity, (VOID **)&Map);
    if (EFI_ERROR (Status)) {
      break;
    }
  }

  if (!MapReady && !EFI_ERROR (Status)) {
    Status = EFI_BUFFER_TOO_SMALL;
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
  AddressablePages = 0;
  UsablePages     = 0;
  ReservedPages   = 0;
  AcpiReclaimPages = 0;
  AcpiNvsPages     = 0;
  RuntimePages     = 0;
  LoaderPages      = 0;
  BspPages         = 0;
  DescriptorCount = 0;

  if (Map == NULL || MapSize == 0 || DescriptorVersion != EFI_MEMORY_DESCRIPTOR_VERSION ||
      DescriptorSize < sizeof (EFI_MEMORY_DESCRIPTOR) ||
      (MapSize % DescriptorSize) != 0) {
    Status = EFI_COMPROMISED_DATA;
  } else {
    Status = EFI_SUCCESS;
    for (Index = 0; Index < (MapSize / DescriptorSize); Index++) {
      EFI_MEMORY_DESCRIPTOR *Desc = (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)Map + (Index * DescriptorSize));

      if ((Desc->PhysicalStart & (EFI_PAGE_SIZE - 1)) != 0 ||
          Desc->NumberOfPages > (MAX_UINT64 - Desc->PhysicalStart) / EFI_PAGE_SIZE) {
        Status = EFI_COMPROMISED_DATA;
        break;
      }

      DescriptorCount++;

      switch (Desc->Type) {
        case EfiConventionalMemory:
          if (!PostMemoryAddPages (&UsablePages, Desc->NumberOfPages) ||
              !PostMemoryAddPages (&AddressablePages, Desc->NumberOfPages)) {
            Status = EFI_COMPROMISED_DATA;
          }
          break;
        case EfiReservedMemoryType:
        case EfiMemoryMappedIO:
        case EfiMemoryMappedIOPortSpace:
          if (!PostMemoryAddPages (&ReservedPages, Desc->NumberOfPages)) {
            Status = EFI_COMPROMISED_DATA;
          }
          break;
        case EfiACPIReclaimMemory:
          if (!PostMemoryAddPages (&AcpiReclaimPages, Desc->NumberOfPages) ||
              !PostMemoryAddPages (&AddressablePages, Desc->NumberOfPages)) {
            Status = EFI_COMPROMISED_DATA;
          }
          break;
        case EfiACPIMemoryNVS:
          if (!PostMemoryAddPages (&AcpiNvsPages, Desc->NumberOfPages) ||
              !PostMemoryAddPages (&AddressablePages, Desc->NumberOfPages)) {
            Status = EFI_COMPROMISED_DATA;
          }
          break;
        case EfiRuntimeServicesCode:
        case EfiRuntimeServicesData:
          if (!PostMemoryAddPages (&RuntimePages, Desc->NumberOfPages) ||
              !PostMemoryAddPages (&AddressablePages, Desc->NumberOfPages)) {
            Status = EFI_COMPROMISED_DATA;
          }
          break;
        case EfiLoaderCode:
        case EfiLoaderData:
          if (!PostMemoryAddPages (&LoaderPages, Desc->NumberOfPages) ||
              !PostMemoryAddPages (&AddressablePages, Desc->NumberOfPages)) {
            Status = EFI_COMPROMISED_DATA;
          }
          break;
        case EfiBootServicesCode:
        case EfiBootServicesData:
          if (!PostMemoryAddPages (&BspPages, Desc->NumberOfPages) ||
              !PostMemoryAddPages (&AddressablePages, Desc->NumberOfPages)) {
            Status = EFI_COMPROMISED_DATA;
          }
          break;
        case EfiPalCode:
          if (!PostMemoryAddPages (&AddressablePages, Desc->NumberOfPages)) {
            Status = EFI_COMPROMISED_DATA;
          }
          break;
        default:
          if (!PostMemoryAddPages (&ReservedPages, Desc->NumberOfPages)) {
            Status = EFI_COMPROMISED_DATA;
          }
          break;
      }

      if (EFI_ERROR (Status)) {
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

  // EFI_PAGE_SIZE is 4 KiB. Division avoids overflowing a UINTN in byte math.
  PostDisplayDetailInt (L"Addressable RAM (MB)", AddressablePages / 256);
  PostDisplayDetailInt (L"Conventional RAM (MB)", UsablePages / 256);
  PostDisplayDetailInt (L"Reserved / MMIO (MB)", ReservedPages / 256);
  PostDisplayDetailInt (L"ACPI Reclaim (MB)", AcpiReclaimPages / 256);
  PostDisplayDetailInt (L"ACPI NVS (MB)", AcpiNvsPages / 256);
  PostDisplayDetailInt (L"Runtime (MB)", RuntimePages / 256);
  PostDisplayDetailInt (L"Loader (MB)", LoaderPages / 256);
  PostDisplayDetailInt (L"Boot Services (MB)", BspPages / 256);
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
      AddressablePages / 256);
    PostDisplayNoiseUpdate (Noise);
  }

  UnicodeSPrint (
    Record->Detail, sizeof (Record->Detail),
    L"%lu MB addressable, %lu MB conventional%s",
    AddressablePages / 256,
    UsablePages / 256,
      (!EFI_ERROR (ScratchStatus) && !MemoryMismatch) ? L", 1 MB scratch-tested" : L""
    );

  if (Map != NULL) {
    gBS->FreePool (Map);
  }

  Record->Stage      = PostStageMemory;
  if (MemoryMismatch) {
    UnicodeSPrint (Record->Detail, sizeof (Record->Detail), L"RAM mismatch at word %lu", FailedWord);
    Record->Result = PostResultError;
    Record->StatusCode = EFI_DEVICE_ERROR;
  } else if (EFI_ERROR (ScratchStatus)) {
    UnicodeSPrint (Record->Detail, sizeof (Record->Detail), L"Memory map valid; scratch probe failed: %r", ScratchStatus);
    Record->Result = PostResultWarning;
    Record->StatusCode = (EFI_STATUS)ScratchStatus;
  } else {
    Record->Result = PostResultPass;
    Record->StatusCode = EFI_SUCCESS;
  }
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}
