/** @file
 *  POST Stage Implementations
 *
 *  Each stage performs real detection/checks when possible.
 *  Results are honest: UNAVAILABLE if hardware/driver not present,
 *  SKIPPED if intentionally not run, never false PASS.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/PrintLib.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <IndustryStandard/SmBios.h>
#include <Guid/SmBios.h>
#include <Protocol/BlockIo.h>
#include <Protocol/SimplePointer.h>
#include <Protocol/AbsolutePointer.h>
#include <Protocol/GraphicsOutput.h>
#include <Protocol/PciRootBridgeIo.h>
#include <Guid/GlobalVariable.h>

#include "WsPostManager.h"
#include "PostStages.h"

///
/// ACPI Table GUID (RSDP). Manually defined to avoid include issues.
///
STATIC EFI_GUID  mAcpiTableGuid = { 0x8868E874, 0xE3F5, 0x11D3, { 0xBF, 0x21, 0x00, 0x80, 0xC7, 0x3C, 0x88, 0x81 } };

/**
  Execute the POST ENTRY stage.

  Records that POST has started. Trivially passes.

  @param[out] Record  Stage record to fill.

  @retval EFI_SUCCESS  Stage completed.
**/
EFI_STATUS
EFIAPI
PostExecEntry (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  Record->Stage      = PostStageEntry;
  Record->Result     = PostResultPass;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = 0;
  return EFI_SUCCESS;
}

/**
  Execute the FIRMWARE stage.

  Validates the UEFI environment: System Table, Boot Services,
  Runtime Services, and Configuration Tables.

  @param[out] Record  Stage record to fill.

  @retval EFI_SUCCESS  Stage completed.
**/
EFI_STATUS
EFIAPI
PostExecFirmware (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  UINT64       StartUs;
  WS_POST_RESULT Result;
  EFI_STATUS   Status;

  StartUs = PostGetTimeUs ();
  Result  = PostResultPass;
  Status  = EFI_SUCCESS;

  PostDisplayDetail (L"Checking UEFI environment", L"...");

  //
  // System Table
  //
  if (gST == NULL) {
    PostDisplayDetail (L"System Table", L"NULL");
    Result = PostResultError;
  } else {
    PostDisplayDetail (L"System Table", L"OK");
  }

  //
  // Boot Services
  //
  if (gBS == NULL) {
    PostDisplayDetail (L"Boot Services", L"NULL");
    Result = PostResultError;
  } else {
    PostDisplayDetail (L"Boot Services", L"OK");
  }

  //
  // Runtime Services
  //
  if (gRT == NULL) {
    PostDisplayDetail (L"Runtime Services", L"NULL");
    Result = PostResultError;
  } else {
    PostDisplayDetail (L"Runtime Services", L"OK");
  }

  //
  // Configuration Tables
  //
  if (gST != NULL && gST->ConfigurationTable != NULL && gST->NumberOfTableEntries > 0) {
    PostDisplayDetailInt (L"Configuration Tables", gST->NumberOfTableEntries);
  } else {
    PostDisplayDetail (L"Configuration Tables", L"NONE");
    if (Result == PostResultPass) {
      Result = PostResultWarning;
    }
  }

  Record->Stage      = PostStageFirmware;
  Record->Result     = Result;
  Record->StatusCode = Status;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the CPU stage.

  Uses CPUID to detect processor vendor, family, model, and
  logical processor count.

  @param[out] Record  Stage record to fill.

  @retval EFI_SUCCESS  Stage completed.
**/
EFI_STATUS
EFIAPI
PostExecCpu (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  UINT64  StartUs;
  UINT32  Eax;
  UINT32  Ebx;
  UINT32  Ecx;
  UINT32  Edx;
  CHAR8   Vendor[13];
  CHAR16  VendorW[13];
  UINT32  Index;
  UINT32  Family;
  UINT32  Model;
  UINT32  Stepping;
  UINT32  MaxLeaf;
  UINT32  LogicalCpus;

  StartUs = PostGetTimeUs ();

  PostDisplayDetail (L"Detecting processor", L"...");

  //
  // CPUID leaf 0: Vendor string
  //
  AsmCpuid (0, &MaxLeaf, &Ebx, &Ecx, &Edx);
  CopyMem (&Vendor[0], &Ebx, 4);
  CopyMem (&Vendor[4], &Edx, 4);
  CopyMem (&Vendor[8], &Ecx, 4);
  Vendor[12] = '\0';

  for (Index = 0; Vendor[Index] != '\0'; Index++) {
    VendorW[Index] = (CHAR16)Vendor[Index];
  }
  VendorW[Index] = L'\0';
  PostDisplayDetail (L"Vendor", VendorW);

  //
  // CPUID leaf 1: Family, Model, Stepping, Logical CPUs
  //
  AsmCpuid (1, &Eax, &Ebx, &Ecx, &Edx);

  Stepping = Eax & 0xF;
  Model    = (Eax >> 4) & 0xF;
  Family   = (Eax >> 8) & 0xF;

  if (Family == 0x0F) {
    Family += (Eax >> 20) & 0xFF;
  }

  if (Family == 0x06 || Family == 0x0F) {
    Model += ((Eax >> 16) & 0xF) << 4;
  }

  PostDisplayDetailInt (L"Family", Family);
  PostDisplayDetailInt (L"Model", Model);
  PostDisplayDetailInt (L"Stepping", Stepping);

  //
  // Logical processors from EBX[23:16]
  //
  LogicalCpus = (Ebx >> 16) & 0xFF;
  if (LogicalCpus == 0) {
    LogicalCpus = 1;
  }

  PostDisplayDetailInt (L"Logical CPUs", LogicalCpus);

  Record->Stage      = PostStageCpu;
  Record->Result     = PostResultPass;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the MEMORY stage.

  Uses GetMemoryMap() to inspect installed and available memory.

  @param[out] Record  Stage record to fill.

  @retval EFI_SUCCESS  Stage completed.
**/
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
  UINTN                   DescriptorCount;
  UINTN                   Index;

  StartUs = PostGetTimeUs ();

  PostDisplayDetail (L"Inspecting memory map", L"...");

  //
  // First call to determine buffer size
  //
  MapSize  = 0;
  Map      = NULL;
  Status   = gBS->GetMemoryMap (&MapSize, Map, &MapKey, &DescriptorSize, &DescriptorVersion);

  if (Status == EFI_BUFFER_TOO_SMALL) {
    //
    // Allocate buffer and retry
    //
    MapSize += EFI_SIZE_TO_PAGES (DescriptorSize) * DescriptorSize;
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
  // Walk the memory map to sum installed pages
  //
  TotalPages      = 0;
  DescriptorCount = 0;
  if (Map != NULL) {
    for (Index = 0; Index < (MapSize / DescriptorSize); Index++) {
      EFI_MEMORY_DESCRIPTOR *Desc = (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)Map + (Index * DescriptorSize));
      TotalPages += Desc->NumberOfPages;
      DescriptorCount++;
    }
  }

  PostDisplayDetailInt (L"Total Memory (MB)", TotalPages * EFI_PAGE_SIZE / 1024 / 1024);
  PostDisplayDetailInt (L"Memory Descriptors", DescriptorCount);

  if (Map != NULL) {
    gBS->FreePool (Map);
  }

  Record->Stage      = PostStageMemory;
  Record->Result     = PostResultPass;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the PLATFORM stage.

  Checks for SMBIOS and ACPI tables, then extracts key SMBIOS data:
  BIOS info (Type 0), System info (Type 1), Processor info (Type 4),
  and Memory info (Type 17).

  @param[out] Record  Stage record to fill.

  @retval EFI_SUCCESS  Stage completed.
**/
EFI_STATUS
EFIAPI
PostExecPlatform (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  UINT64       StartUs;
  WS_POST_RESULT Result;
  UINTN        Index;
  BOOLEAN      FoundSmbios;
  BOOLEAN      FoundAcpi;
  VOID         *SmbiosTable;
  SMBIOS_TABLE *Smbios;
  SMBIOS_STRUCTURE *Hdr;
  UINT8        *StrPtr;
  UINT8        StrIndex;
  CHAR16       Buf[64];
  BOOLEAN      Done;

  StartUs     = PostGetTimeUs ();
  Result      = PostResultPass;
  FoundSmbios = FALSE;
  FoundAcpi   = FALSE;
  SmbiosTable = NULL;
  Smbios      = NULL;

  PostDisplayDetail (L"Checking platform data", L"...");

  if (gST == NULL || gST->ConfigurationTable == NULL) {
    PostDisplayDetail (L"Configuration Tables", L"NONE");
    Record->Stage      = PostStagePlatform;
    Record->Result     = PostResultUnavailable;
    Record->StatusCode = EFI_NOT_FOUND;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    return EFI_SUCCESS;
  }

  for (Index = 0; Index < gST->NumberOfTableEntries; Index++) {
    if (CompareGuid (&gST->ConfigurationTable[Index].VendorGuid, &gEfiSmbiosTableGuid)) {
      FoundSmbios = TRUE;
      SmbiosTable = gST->ConfigurationTable[Index].VendorTable;
    }

    if (CompareGuid (&gST->ConfigurationTable[Index].VendorGuid, &mAcpiTableGuid)) {
      FoundAcpi = TRUE;
    }
  }

  if (FoundSmbios) {
    PostDisplayDetail (L"SMBIOS", L"FOUND");
    Smbios = (SMBIOS_TABLE *)SmbiosTable;
  } else {
    PostDisplayDetail (L"SMBIOS", L"NOT FOUND");
    Result = PostResultWarning;
  }

  if (FoundAcpi) {
    PostDisplayDetail (L"ACPI", L"FOUND");
  } else {
    PostDisplayDetail (L"ACPI", L"NOT FOUND");
    if (Result == PostResultPass) {
      Result = PostResultWarning;
    }
  }

  //
  // Extract SMBIOS data if available.
  //
  if (Smbios != NULL && Smbios->EntryPointLength > 0) {
    //
    // Walk SMBIOS structures to find Type 0 (BIOS), Type 1 (System),
    // Type 4 (Processor), Type 17 (Memory Device).
    //
    Hdr = (SMBIOS_STRUCTURE *)(UINTN)(Smbios->TableAddress);
    if (Hdr != NULL) {
      BOOLEAN FoundBios = FALSE;
      BOOLEAN FoundSys  = FALSE;
      BOOLEAN FoundCpu  = FALSE;
      BOOLEAN FoundMem  = FALSE;

      while (Hdr->Type != 127) {
        //
        // Get pointer to string area (immediately after formatted portion).
        //
        StrPtr = (UINT8 *)Hdr + Hdr->Length;

        switch (Hdr->Type) {
          case 0: {
            //
            // BIOS Information (Type 0)
            //
            SMBIOS_TABLE_TYPE0 *Bios = (SMBIOS_TABLE_TYPE0 *)Hdr;
            PostDisplayDetailInt (L"BIOS Size", (Bios->BiosSize + 1) * 64);
            StrIndex = Bios->Vendor;
            if (StrIndex > 0) {
              // Skip to the Nth string
              UINT8 *p = StrPtr;
              while (StrIndex > 1 && *p != 0) {
                if (*(p + 1) == 0) { StrIndex--; p++; }
                p++;
              }
              if (StrIndex == 1) {
                AsciiStrToUnicodeStr ((CONST CHAR8 *)p, Buf);
                PostDisplayDetail (L"BIOS Vendor", Buf);
              }
            }
            StrIndex = Bios->Version;
            if (StrIndex > 0) {
              UINT8 *p = StrPtr;
              while (StrIndex > 1 && *p != 0) {
                if (*(p + 1) == 0) { StrIndex--; p++; }
                p++;
              }
              if (StrIndex == 1) {
                AsciiStrToUnicodeStr ((CONST CHAR8 *)p, Buf);
                PostDisplayDetail (L"BIOS Version", Buf);
              }
            }
            FoundBios = TRUE;
            break;
          }

          case 1: {
            //
            // System Information (Type 1)
            //
            SMBIOS_TABLE_TYPE1 *Sys = (SMBIOS_TABLE_TYPE1 *)Hdr;
            StrIndex = Sys->Manufacturer;
            if (StrIndex > 0) {
              UINT8 *p = StrPtr;
              while (StrIndex > 1 && *p != 0) {
                if (*(p + 1) == 0) { StrIndex--; p++; }
                p++;
              }
              if (StrIndex == 1) {
                AsciiStrToUnicodeStr ((CONST CHAR8 *)p, Buf);
                PostDisplayDetail (L"Manufacturer", Buf);
              }
            }
            StrIndex = Sys->ProductName;
            if (StrIndex > 0) {
              UINT8 *p = StrPtr;
              while (StrIndex > 1 && *p != 0) {
                if (*(p + 1) == 0) { StrIndex--; p++; }
                p++;
              }
              if (StrIndex == 1) {
                AsciiStrToUnicodeStr ((CONST CHAR8 *)p, Buf);
                PostDisplayDetail (L"Product Name", Buf);
              }
            }
            FoundSys = TRUE;
            break;
          }

          case 4: {
            //
            // Processor Information (Type 4)
            //
            SMBIOS_TABLE_TYPE4 *Proc = (SMBIOS_TABLE_TYPE4 *)Hdr;
            StrIndex = Proc->ProcessorVersion;
            if (StrIndex > 0) {
              UINT8 *p = StrPtr;
              while (StrIndex > 1 && *p != 0) {
                if (*(p + 1) == 0) { StrIndex--; p++; }
                p++;
              }
              if (StrIndex == 1) {
                AsciiStrToUnicodeStr ((CONST CHAR8 *)p, Buf);
                PostDisplayDetail (L"CPU Model", Buf);
              }
            }
            if (Proc->CurrentSpeed > 0) {
              PostDisplayDetailInt (L"CPU Speed (MHz)", Proc->CurrentSpeed);
            }
            PostDisplayDetailInt (L"CPU Cores", Proc->CoreCount);
            FoundCpu = TRUE;
            break;
          }

          case 17: {
            //
            // Memory Device (Type 17)
            //
            SMBIOS_TABLE_TYPE17 *Mem = (SMBIOS_TABLE_TYPE17 *)Hdr;
            if (Mem->Size > 0 && Mem->Size != 0x7FFF) {
              UINT64 SizeMB = Mem->Size;
              if (Mem->Size == 0xFFFF) {
                PostDisplayDetail (L"Memory", L"Extended");
              } else if (Mem->Size == 0x7FFE) {
                PostDisplayDetail (L"Memory", L"Unknown (Assembled)");
              } else {
                UnicodeSPrint (Buf, sizeof (Buf), L"%lu MB", SizeMB);
                PostDisplayDetail (L"Memory Slot", Buf);
              }
            }
            StrIndex = Mem->DeviceLocator;
            if (StrIndex > 0) {
              UINT8 *p = StrPtr;
              while (StrIndex > 1 && *p != 0) {
                if (*(p + 1) == 0) { StrIndex--; p++; }
                p++;
              }
              if (StrIndex == 1) {
                AsciiStrToUnicodeStr ((CONST CHAR8 *)p, Buf);
                PostDisplayDetail (L"Memory Locator", Buf);
              }
            }
            FoundMem = TRUE;
            break;
          }

          default:
            break;
        }

        //
        // Advance to next structure (skip strings).
        //
        while (*StrPtr != 0 || *(StrPtr + 1) != 0) {
          StrPtr++;
        }
        StrPtr += 2;
        Hdr = (SMBIOS_STRUCTURE *)StrPtr;

        //
        // Sanity check: don't walk past the table.
        //
        if ((UINTN)Hdr >= ((UINTN)Smbios->TableAddress + Smbios->TableLength)) {
          break;
        }
      }

      if (!FoundSys && !FoundBios) {
        PostDisplayDetail (L"SMBIOS Data", L"Empty");
      }
    }
  }

  Record->Stage      = PostStagePlatform;
  Record->Result     = Result;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the PCI stage.

  Attempts to locate PCI Root Bridge IO and enumerate devices.

  @param[out] Record  Stage record to fill.

  @retval EFI_SUCCESS  Stage completed.
**/
EFI_STATUS
EFIAPI
PostExecPci (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  UINT64                    StartUs;
  EFI_STATUS                Status;
  EFI_PCI_ROOT_BRIDGE_IO_PROTOCOL  *PciRootBridge;
  UINTN                     Segment;
  UINTN                     Bus;
  UINTN                     Device;
  UINTN                     Function;
  UINT16                    VendorId;
  UINT16                    DeviceId;
  UINTN                     DeviceCount;

  StartUs = PostGetTimeUs ();

  PostDisplayDetail (L"Enumerating PCI devices", L"...");

  //
  // Locate PCI Root Bridge IO protocol
  //
  Status = gBS->LocateProtocol (
                  &gEfiPciRootBridgeIoProtocolGuid,
                  NULL,
                  (VOID **)&PciRootBridge
                  );

  if (EFI_ERROR (Status)) {
    PostDisplayDetail (L"PCI Root Bridge", L"NOT FOUND");
    Record->Stage      = PostStagePci;
    Record->Result     = PostResultUnavailable;
    Record->StatusCode = Status;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    return EFI_SUCCESS;
  }

  PostDisplayDetail (L"PCI Root Bridge", L"FOUND");

  //
  // Enumerate PCI devices using configuration space access
  //
  DeviceCount = 0;

  for (Segment = 0; Segment < 1; Segment++) {
    for (Bus = 0; Bus < 256; Bus++) {
      for (Device = 0; Device < 32; Device++) {
        for (Function = 0; Function < 8; Function++) {
          VendorId = 0xFFFF;
          PciRootBridge->Pci.Read (
                              PciRootBridge,
                              EfiPciWidthUint16,
                              (Bus << 20) | (Device << 15) | (Function << 12) | 0,
                              1,
                              &VendorId
                              );

          if (VendorId == 0xFFFF) {
            if (Function == 0) {
              break;
            }
            continue;
          }

          DeviceId = 0xFFFF;
          PciRootBridge->Pci.Read (
                              PciRootBridge,
                              EfiPciWidthUint16,
                              (Bus << 20) | (Device << 15) | (Function << 12) | 2,
                              1,
                              &DeviceId
                              );

          if (DeviceCount < 4) {
            CHAR16  Detail[64];
            UnicodeSPrint (
              Detail,
              sizeof (Detail),
              L"B%02x D%02x F%02x: %04x:%04x",
              Bus,
              Device,
              Function,
              VendorId,
              DeviceId
              );
            PostDisplayDetail (L"  Device", Detail);
          }

          DeviceCount++;

          if (Function == 0) {
            //
            // Check header type to determine if multi-function
            //
            UINT8  HeaderType;
            PciRootBridge->Pci.Read (
                                PciRootBridge,
                                EfiPciWidthUint8,
                                (Bus << 20) | (Device << 15) | (Function << 12) | 0x0E,
                                1,
                                &HeaderType
                                );
            if ((HeaderType & 0x80) == 0) {
              break;
            }
          }
        }
      }
    }
  }

  PostDisplayDetailInt (L"PCI Devices Found", DeviceCount);

  Record->Stage      = PostStagePci;
  Record->Result     = (DeviceCount > 0) ? PostResultPass : PostResultWarning;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the STORAGE stage.

  Locates Block I/O protocols and counts storage devices.

  @param[out] Record  Stage record to fill.

  @retval EFI_SUCCESS  Stage completed.
**/
EFI_STATUS
EFIAPI
PostExecStorage (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  UINT64                StartUs;
  EFI_STATUS            Status;
  EFI_BLOCK_IO_PROTOCOL *BlockIo;
  UINTN                 HandleCount;
  EFI_HANDLE            *HandleBuffer;
  UINTN                 Index;
  UINTN                 DeviceCount;

  StartUs = PostGetTimeUs ();

  PostDisplayDetail (L"Detecting storage devices", L"...");

  //
  // Find all handles that support Block I/O
  //
  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiBlockIoProtocolGuid,
                  NULL,
                  &HandleCount,
                  &HandleBuffer
                  );

  if (EFI_ERROR (Status) || HandleCount == 0) {
    PostDisplayDetail (L"Block I/O Devices", L"NONE");
    Record->Stage      = PostStageStorage;
    Record->Result     = PostResultUnavailable;
    Record->StatusCode = EFI_NOT_FOUND;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    if (HandleBuffer != NULL) {
      gBS->FreePool (HandleBuffer);
    }
    return EFI_SUCCESS;
  }

  DeviceCount = 0;
  for (Index = 0; Index < HandleCount; Index++) {
    Status = gBS->HandleProtocol (
                    HandleBuffer[Index],
                    &gEfiBlockIoProtocolGuid,
                    (VOID **)&BlockIo
                    );

    if (!EFI_ERROR (Status) && BlockIo != NULL) {
      if (BlockIo->Media != NULL && BlockIo->Media->MediaPresent) {
        DeviceCount++;
      }
    }
  }

  PostDisplayDetailInt (L"Block I/O Devices", DeviceCount);

  gBS->FreePool (HandleBuffer);

  Record->Stage      = PostStageStorage;
  Record->Result     = (DeviceCount > 0) ? PostResultPass : PostResultUnavailable;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the DISPLAY stage.

  Locates Graphics Output Protocol and reports display information.

  @param[out] Record  Stage record to fill.

  @retval EFI_SUCCESS  Stage completed.
**/
EFI_STATUS
EFIAPI
PostExecDisplay (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  UINT64                      StartUs;
  EFI_STATUS                  Status;
  EFI_GRAPHICS_OUTPUT_PROTOCOL *Gop;
  CHAR16                      ResStr[32];

  StartUs = PostGetTimeUs ();

  PostDisplayDetail (L"Detecting display", L"...");

  Status = gBS->LocateProtocol (
                  &gEfiGraphicsOutputProtocolGuid,
                  NULL,
                  (VOID **)&Gop
                  );

  if (EFI_ERROR (Status) || Gop == NULL) {
    PostDisplayDetail (L"Graphics Output", L"NOT FOUND");
    Record->Stage      = PostStageDisplay;
    Record->Result     = PostResultUnavailable;
    Record->StatusCode = Status;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    return EFI_SUCCESS;
  }

  PostDisplayDetail (L"Graphics Output", L"FOUND");

  if (Gop->Mode != NULL) {
    UnicodeSPrint (
      ResStr,
      sizeof (ResStr),
      L"%ux%u",
      Gop->Mode->Info->HorizontalResolution,
      Gop->Mode->Info->VerticalResolution
      );
    PostDisplayDetail (L"Resolution", ResStr);
    PostDisplayDetailInt (L"Frame Buffer", Gop->Mode->FrameBufferBase);
  }

  Record->Stage      = PostStageDisplay;
  Record->Result     = PostResultPass;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the INPUT stage.

  Detects Simple Pointer and Absolute Pointer protocols.

  @param[out] Record  Stage record to fill.

  @retval EFI_SUCCESS  Stage completed.
**/
EFI_STATUS
EFIAPI
PostExecInput (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  UINT64  StartUs;
  EFI_STATUS  Status;
  EFI_SIMPLE_POINTER_PROTOCOL *SimplePtr;
  EFI_ABSOLUTE_POINTER_PROTOCOL *AbsPtr;

  StartUs = PostGetTimeUs ();

  PostDisplayDetail (L"Detecting input devices", L"...");

  SimplePtr = NULL;
  AbsPtr    = NULL;

  Status = gBS->LocateProtocol (
                  &gEfiSimplePointerProtocolGuid,
                  NULL,
                  (VOID **)&SimplePtr
                  );

  if (!EFI_ERROR (Status) && SimplePtr != NULL) {
    PostDisplayDetail (L"Simple Pointer", L"FOUND");
  } else {
    PostDisplayDetail (L"Simple Pointer", L"NOT FOUND");
  }

  Status = gBS->LocateProtocol (
                  &gEfiAbsolutePointerProtocolGuid,
                  NULL,
                  (VOID **)&AbsPtr
                  );

  if (!EFI_ERROR (Status) && AbsPtr != NULL) {
    PostDisplayDetail (L"Absolute Pointer", L"FOUND");
  } else {
    PostDisplayDetail (L"Absolute Pointer", L"NOT FOUND");
  }

  if (SimplePtr == NULL && AbsPtr == NULL) {
    Record->Stage      = PostStageInput;
    Record->Result     = PostResultSkipped;
    Record->StatusCode = EFI_NOT_FOUND;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    return EFI_SUCCESS;
  }

  Record->Stage      = PostStageInput;
  Record->Result     = PostResultPass;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the BOOT stage.

  Inspects BootOrder and Boot#### variables for diagnostic purposes.
  Does not modify any boot variables.

  @param[out] Record  Stage record to fill.

  @retval EFI_SUCCESS  Stage completed.
**/
EFI_STATUS
EFIAPI
PostExecBoot (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  UINT64              StartUs;
  EFI_STATUS          Status;
  UINTN               VarSize;
  UINT16              *BootOrder;
  UINTN               BootCount;
  UINTN               Index;
  CHAR16              VarName[16];
  EFI_GUID            EfiGlobalVariable = EFI_GLOBAL_VARIABLE;
  UINT8               *BootOption;
  UINTN               OptionSize;
  CHAR16              Detail[64];

  StartUs = PostGetTimeUs ();

  PostDisplayDetail (L"Inspecting boot options", L"...");

  //
  // Read BootOrder
  //
  VarSize  = 0;
  BootOrder = NULL;
  Status = gRT->GetVariable (
                  L"BootOrder",
                  &EfiGlobalVariable,
                  NULL,
                  &VarSize,
                  NULL
                  );

  if (Status == EFI_BUFFER_TOO_SMALL) {
    Status = gBS->AllocatePool (EfiBootServicesData, VarSize, (VOID **)&BootOrder);
    if (EFI_ERROR (Status)) {
      PostDisplayDetail (L"BootOrder", L"ALLOC FAILED");
      Record->Stage      = PostStageBoot;
      Record->Result     = PostResultError;
      Record->StatusCode = Status;
      Record->DurationUs = PostGetTimeUs () - StartUs;
      return EFI_SUCCESS;
    }

    Status = gRT->GetVariable (
                    L"BootOrder",
                    &EfiGlobalVariable,
                    NULL,
                    &VarSize,
                    BootOrder
                    );
  }

  if (EFI_ERROR (Status) || BootOrder == NULL) {
    PostDisplayDetail (L"BootOrder", L"NONE");
    Record->Stage      = PostStageBoot;
    Record->Result     = PostResultWarning;
    Record->StatusCode = Status;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    return EFI_SUCCESS;
  }

  BootCount = VarSize / sizeof (UINT16);
  PostDisplayDetailInt (L"Boot Options", BootCount);

  //
  // List first few boot options (read-only, diagnostic only)
  //
  for (Index = 0; Index < BootCount && Index < 4; Index++) {
    UnicodeSPrint (VarName, sizeof (VarName), L"Boot%04X", BootOrder[Index]);

    OptionSize = 0;
    BootOption = NULL;
    Status = gRT->GetVariable (
                    VarName,
                    &EfiGlobalVariable,
                    NULL,
                    &OptionSize,
                    NULL
                    );

    if (Status == EFI_BUFFER_TOO_SMALL) {
      Status = gBS->AllocatePool (EfiBootServicesData, OptionSize, (VOID **)&BootOption);
      if (!EFI_ERROR (Status)) {
        Status = gRT->GetVariable (
                        VarName,
                        &EfiGlobalVariable,
                        NULL,
                        &OptionSize,
                        BootOption
                        );
      }
    }

    if (!EFI_ERROR (Status) && BootOption != NULL) {
      //
      // Boot option attribute is at offset 0, description starts at offset 8
      //
      UINT32 Attributes;
      CopyMem (&Attributes, BootOption, sizeof (UINT32));

      UnicodeSPrint (
        Detail,
        sizeof (Detail),
        L"%s: attr=%08x",
        VarName,
        Attributes
        );
      PostDisplayDetail (L"  Option", Detail);
      gBS->FreePool (BootOption);
    }
  }

  gBS->FreePool (BootOrder);

  Record->Stage      = PostStageBoot;
  Record->Result     = PostResultPass;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the POST COMPLETE stage.

  Trivially completes the POST sequence.

  @param[out] Record  Stage record to fill.

  @retval EFI_SUCCESS  Stage completed.
**/
EFI_STATUS
EFIAPI
PostExecComplete (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  Record->Stage      = PostStageComplete;
  Record->Result     = PostResultPass;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = 0;
  return EFI_SUCCESS;
}
