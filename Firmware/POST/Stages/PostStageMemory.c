/** @file WS.firmware POST stage module. */
#include <Uefi.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/PrintLib.h>
#include <Library/DebugLib.h>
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

#define WS_POST_MEMORY_TEST_PAGES             256
#define WS_POST_MEMORY_DIAGNOSTIC_TEST_PAGES  16384
#define WS_POST_MEMORY_TEST_PASSES             4
#define WS_POST_MEMORY_DIAGNOSTIC_TEST_PASSES  8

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
    case 3:
      return ~(UINT32)WordIndex;
    case 4:
      return (WordIndex & 1) ? 0x55555555U : 0xAAAAAAAAU;
    case 5:
      return (WordIndex & 1) ? 0xAAAAAAAAU : 0x55555555U;
    case 6:
      return (UINT32)1U << (WordIndex & 31);
    default:
      return ~((UINT32)1U << (WordIndex & 31));
  }
}

STATIC
EFI_STATUS
PostMemoryTestScratchPages (
  IN  UINTN    PageCount,
  IN  UINTN    PassCount,
  OUT BOOLEAN  *Mismatch,
  OUT UINTN    *FailedWord,
  OUT UINT32   *ExpectedValue,
  OUT UINT32   *ActualValue,
  OUT EFI_PHYSICAL_ADDRESS  *FailedAddress
  )
{
  EFI_STATUS            Status;
  EFI_STATUS            FreeStatus;
  EFI_PHYSICAL_ADDRESS  BaseAddress;
  volatile UINT32       *Words;
  UINTN                 WordCount;
  UINTN                 ProgressStep;
  UINTN                 ProgressBoundary;
  UINTN                 Pass;
  UINTN                 Index;
  UINT32                Percent;
  CHAR16                Progress[80];

  if (PageCount == 0 || PassCount == 0 ||
      Mismatch == NULL || FailedWord == NULL ||
      ExpectedValue == NULL || ActualValue == NULL ||
      FailedAddress == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *Mismatch = FALSE;
  *FailedWord = 0;
  *ExpectedValue = 0;
  *ActualValue = 0;
  *FailedAddress = 0;
  BaseAddress = 0;
  Status = gBS->AllocatePages (
                  AllocateAnyPages,
                  EfiBootServicesData,
                  PageCount,
                  &BaseAddress
                  );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Words = (volatile UINT32 *)(UINTN)BaseAddress;
  WordCount = (PageCount * EFI_PAGE_SIZE) / sizeof (*Words);
  ProgressStep = (WordCount / 4) + ((WordCount % 4) != 0);

  // Test only allocated boot-services RAM and release it after the probe.
  for (Pass = 0; Pass < PassCount; Pass++) {
    UnicodeSPrint (
      Progress,
      sizeof (Progress),
      L"Pattern %lu/%lu: WRITE 000%%",
      Pass + 1,
      PassCount
      );
    PostDisplayDetail (L"Memory stress", Progress);

    ProgressBoundary = ProgressStep;
    for (Index = 0; Index < WordCount; Index++) {
      Words[Index] = PostMemoryTestPattern (Index, Pass);
      if (((Index + 1) >= ProgressBoundary) ||
          ((Index + 1) == WordCount)) {
        Percent = (UINT32)(((Index + 1) * 100) / WordCount);
        UnicodeSPrint (
          Progress,
          sizeof (Progress),
          L"Pattern %lu/%lu: WRITE %03u%%",
          Pass + 1,
          PassCount,
          Percent
          );
        PostDisplayDetail (L"Memory stress", Progress);
        ProgressBoundary += ProgressStep;
      }
    }

    UnicodeSPrint (
      Progress,
      sizeof (Progress),
      L"Pattern %lu/%lu: VERIFY 000%%",
      Pass + 1,
      PassCount
      );
    PostDisplayDetail (L"Memory stress", Progress);

    ProgressBoundary = ProgressStep;
    for (Index = 0; Index < WordCount; Index++) {
      if (Words[Index] != PostMemoryTestPattern (Index, Pass)) {
        *Mismatch = TRUE;
        *FailedWord = Index;
        *ExpectedValue = PostMemoryTestPattern (Index, Pass);
        *ActualValue = Words[Index];
        *FailedAddress = BaseAddress + (Index * sizeof (*Words));
        break;
      }
      if (((Index + 1) >= ProgressBoundary) ||
          ((Index + 1) == WordCount)) {
        Percent = (UINT32)(((Index + 1) * 100) / WordCount);
        UnicodeSPrint (
          Progress,
          sizeof (Progress),
          L"Pattern %lu/%lu: VERIFY %03u%%",
          Pass + 1,
          PassCount,
          Percent
          );
        PostDisplayDetail (L"Memory stress", Progress);
        ProgressBoundary += ProgressStep;
      }
    }

    if (*Mismatch) {
      break;
    }
  }

  FreeStatus = gBS->FreePages (BaseAddress, PageCount);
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
  UINT32                  ExpectedValue;
  UINT32                  ActualValue;
  EFI_PHYSICAL_ADDRESS    FailedAddress;
  UINTN                   ScratchPages;
  UINTN                   ScratchPasses;
  UINTN                   ScratchMegabytes;
  WS_POST_MODE             Mode;
  UINT64                  MaxPhysicalAddress;
  UINT64                  RegionEnd;
  BOOLEAN                 MapProgressStarted;

  StartUs = PostGetTimeUs ();

  if (Record == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  PostDisplayDetail (L"Inspecting memory map", L"...");

  ScratchPages = WS_POST_MEMORY_TEST_PAGES;
  ScratchPasses = WS_POST_MEMORY_TEST_PASSES;
  Status = WsPostManagerGetMode (&Mode);
  if (!EFI_ERROR (Status) &&
      (Mode == PostModeExtended || Mode == PostModeDiagnostic)) {
    ScratchPages = WS_POST_MEMORY_DIAGNOSTIC_TEST_PAGES;
    ScratchPasses = WS_POST_MEMORY_DIAGNOSTIC_TEST_PASSES;
  }
  ScratchMegabytes = (ScratchPages * EFI_PAGE_SIZE) / (1024 * 1024);
  DEBUG ((
    DEBUG_INFO,
    "[NA] RAM scratch test starting: %u MiB, %u patterns\n",
    ScratchMegabytes,
    ScratchPasses
    ));
  ScratchStatus = PostMemoryTestScratchPages (
                    ScratchPages,
                    ScratchPasses,
                    &MemoryMismatch,
                    &FailedWord,
                    &ExpectedValue,
                    &ActualValue,
                    &FailedAddress
                    );
  if (MemoryMismatch) {
    DEBUG ((
      DEBUG_ERROR,
      "[NA] RAM scratch mismatch: address=0x%016lx expected=0x%08x actual=0x%08x\n",
      FailedAddress,
      ExpectedValue,
      ActualValue
      ));
    UnicodeSPrint (
      Record->Detail,
      sizeof (Record->Detail),
      L"RAM mismatch at offset 0x%016lx: expected 0x%08x, got 0x%08x",
      FailedAddress,
      ExpectedValue,
      ActualValue
      );
    PostDisplayDetail (L"Scratch RAM test", Record->Detail);
  } else if (EFI_ERROR ((EFI_STATUS)ScratchStatus)) {
    DEBUG ((
      DEBUG_WARN,
      "[NA] RAM scratch test could not run: %r\n",
      ScratchStatus
      ));
    PostDisplayDetail (L"Scratch RAM test", L"COULD NOT RUN");
  } else {
    DEBUG ((DEBUG_INFO, "[NA] RAM scratch test passed\n"));
    UnicodeSPrint (
      Record->Detail,
      sizeof (Record->Detail),
      L"%lu MB scratch RAM, %lu patterns: PASS",
      ScratchMegabytes,
      ScratchPasses
      );
    PostDisplayDetail (L"Scratch RAM test", Record->Detail);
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
  MaxPhysicalAddress = 0;
  MapProgressStarted = FALSE;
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
          (Desc->NumberOfPages == 0) ||
          Desc->NumberOfPages > (MAX_UINT64 - Desc->PhysicalStart) / EFI_PAGE_SIZE) {
        Status = EFI_COMPROMISED_DATA;
        break;
      }

      RegionEnd = Desc->PhysicalStart + (Desc->NumberOfPages * EFI_PAGE_SIZE);
      if (RegionEnd > MaxPhysicalAddress) {
        MaxPhysicalAddress = RegionEnd;
      }
    }

    if (!EFI_ERROR (Status)) {
      PostDisplayMemoryMapBegin (
        MapSize / DescriptorSize,
        MaxPhysicalAddress
        );
      MapProgressStarted = TRUE;
    }

    for (Index = 0;
         !EFI_ERROR (Status) && (Index < (MapSize / DescriptorSize));
         Index++) {
      EFI_MEMORY_DESCRIPTOR *Desc = (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)Map + (Index * DescriptorSize));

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

      Status = PostDisplayMemoryMapProgress (Desc, Index);
      if (EFI_ERROR (Status)) {
        break;
      }
    }
  }

  if (EFI_ERROR (Status)) {
    if (MapProgressStarted) {
      PostDisplayMemoryMapEnd (FALSE);
    }
    if (Map != NULL) {
      gBS->FreePool (Map);
    }
    Record->Stage      = PostStageMemory;
    Record->Result     = PostResultError;
    Record->StatusCode = Status;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    return EFI_SUCCESS;
  }

  if (MapProgressStarted) {
    PostDisplayMemoryMapEnd (TRUE);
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
      (!EFI_ERROR (ScratchStatus) && !MemoryMismatch) ? L", scratch RAM tested" : L""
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
