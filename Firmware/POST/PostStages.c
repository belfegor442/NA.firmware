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
#include "PostStages.h"

///
/// ACPI Table GUID (RSDP).
///
STATIC EFI_GUID  mAcpiTableGuid = { 0x8868E874, 0xE3F5, 0x11D3, { 0xBF, 0x21, 0x00, 0x80, 0xC7, 0x3C, 0x88, 0x81 } };

STATIC EFI_GUID  mEfiSimpleTextInputProtocolGuid = EFI_SIMPLE_TEXT_INPUT_PROTOCOL_GUID;

/**
  Extract the Nth SMBIOS string from the string area.

  @param[in]  StringArea  Pointer to the start of the string area.
  @param[in]  StringNum   1-based string number to extract.
  @param[out] Buffer      Buffer to receive the converted string.
  @param[in]  BufSize     Size of Buffer in CHAR16.

  @retval TRUE   String extracted successfully.
  @retval FALSE  String not found or out of range.
**/
STATIC
BOOLEAN
PostSmbiosGetString (
  IN  UINT8   *StringArea,
  IN  UINT8   StringNum,
  OUT CHAR16  *Buffer,
  IN  UINTN   BufSize,
  IN  UINTN   StringAreaSize
  )
{
  UINT8  *Current;
  UINT8  Num;
  UINTN  Len;

  if (StringArea == NULL || StringNum == 0 || Buffer == NULL || BufSize == 0 || StringAreaSize == 0) {
    return FALSE;
  }

  Current = StringArea;
  Num = 1;

  while (Num < StringNum) {
    if ((UINTN)(Current - StringArea) >= StringAreaSize ||
        StringAreaSize - (UINTN)(Current - StringArea) < 2) {
      return FALSE;
    }
    while ((UINTN)(Current - StringArea) < StringAreaSize && *Current != 0) {
      Current++;
    }
    if ((UINTN)(Current - StringArea) >= StringAreaSize) {
      return FALSE;
    }
    Current++;
    Num++;
  }

  if ((UINTN)(Current - StringArea) >= StringAreaSize || *Current == 0) {
    return FALSE;
  }

  // Bounded ASCII to Unicode conversion.
  Len = 0;
  while (Len < StringAreaSize - (UINTN)(Current - StringArea) &&
         Current[Len] != 0) {
    Len++;
  }
  if (Len == StringAreaSize - (UINTN)(Current - StringArea)) {
    return FALSE;
  }
  if (Len >= BufSize) {
    Len = BufSize - 1;
  }
  for (Num = 0; Num < Len; Num++) {
    Buffer[Num] = (CHAR16)Current[Num];
  }
  Buffer[Num] = L'\0';
  return TRUE;
}

/**
  Convert a CHAR8 vendor string to CHAR16.

  @param[in]  Source  ASCII source string.
  @param[out] Dest    Unicode destination buffer.
  @param[in]  MaxLen  Maximum characters to convert.
**/
STATIC
VOID
PostAsciiToUnicode (
  IN  CONST CHAR8 *Source,
  OUT CHAR16      *Dest,
  IN  UINTN       MaxLen
  )
{
  UINTN  Index;

  if (Source == NULL || Dest == NULL || MaxLen == 0) {
    return;
  }

  for (Index = 0; Index < MaxLen && Source[Index] != '\0'; Index++) {
    Dest[Index] = (CHAR16)Source[Index];
  }
  Dest[Index] = L'\0';
}

/**
  Execute the POST ENTRY stage.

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
  Record->PostCode   = WS_POST_CODE_ENTRY;
  CopyMem (Record->Detail, L"POST initialized", sizeof (L"POST initialized"));
  return EFI_SUCCESS;
}

/**
  Execute the FIRMWARE stage.

  Validates the UEFI environment and reports firmware information.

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
  STATIC CHAR16       Buf[32];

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
    Status = EFI_UNSUPPORTED;
  } else {
    PostDisplayDetail (L"System Table", L"OK");

    //
    // Firmware vendor and revision.
    //
    if (gST->FirmwareVendor != NULL) {
      PostAsciiToUnicode ((CONST CHAR8 *)gST->FirmwareVendor, Buf, 32);
      PostDisplayDetail (L"UEFI Vendor", Buf);
    }

    PostDisplayDetailInt (L"UEFI Revision",
      (gST->Hdr.Revision >> 16) * 100 + (gST->Hdr.Revision & 0xFFFF));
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

  //
  // Technical noise: UEFI environment
  //
  {
    CHAR16 Noise[80];
    UINT32 Rev = gST != NULL ? gST->Hdr.Revision : 0;
    UINTN  CfgCount = gST != NULL ? gST->NumberOfTableEntries : 0;
    UnicodeSPrint (Noise, sizeof (Noise),
      L"UEFI REV 0x%04X  CFG=%lu  ST=0x%lX",
      Rev, CfgCount, (UINT64)(UINTN)gST);
    PostDisplayNoiseUpdate (Noise);
  }

  Record->Stage      = PostStageFirmware;
  Record->Result     = Result;
  Record->StatusCode = Status;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the CPU stage.

  Detects processor vendor, brand string, family, model, stepping,
  logical processors, and feature flags.

  @param[out] Record  Stage record to fill.

  @retval EFI_SUCCESS  Stage completed.
**/
EFI_STATUS
EFIAPI
PostExecCpu (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  STATIC CHAR16  BrandW[48];
  STATIC CHAR16  VendorW[16];
  STATIC CHAR8   Brand[48];
  STATIC CHAR16  Detail[WS_POST_DETAIL_MAX];
  UINT64  StartUs;
  UINT32  Eax;
  UINT32  Ebx;
  UINT32  Ecx;
  UINT32  Edx;
  CHAR8   Vendor[13];
  UINT32  Family;
  UINT32  Model;
  UINT32  Stepping;
  UINT32  MaxLeaf;
  UINT32  MaxExtendedLeaf;
  UINT32  LogicalCpus;
  UINT32  BrandIndex;
  BOOLEAN HasLongMode;
  BOOLEAN HasNx;
  BOOLEAN HasSse;
  BOOLEAN HasSse2;
  BOOLEAN HasSse3;
  BOOLEAN HasSsse3;
  BOOLEAN HasSse41;
  BOOLEAN HasSse42;
  BOOLEAN HasAvx;
  BOOLEAN HasAvx2;
  BOOLEAN HasApic;

  StartUs = PostGetTimeUs ();

  PostDisplayDetail (L"Detecting processor", L"...");

  //
  // CPUID leaf 0: Vendor string
  //
  AsmCpuid (0, &MaxLeaf, &Ebx, &Ecx, &Edx);
  AsmCpuid (0x80000000, &MaxExtendedLeaf, NULL, NULL, NULL);
  CopyMem (&Vendor[0], &Ebx, 4);
  CopyMem (&Vendor[4], &Edx, 4);
  CopyMem (&Vendor[8], &Ecx, 4);
  Vendor[12] = '\0';

  PostAsciiToUnicode (Vendor, VendorW, 13);
  PostDisplayDetail (L"Vendor", VendorW);

  //
  // CPUID leaf 0x80000002-0x80000004: Brand string (if supported)
  //
  ZeroMem (Brand, sizeof (Brand));
  if (MaxExtendedLeaf >= 0x80000004) {
    AsmCpuid (0x80000002, (UINT32 *)&Brand[0],  (UINT32 *)&Brand[4],  (UINT32 *)&Brand[8],  (UINT32 *)&Brand[12]);
    AsmCpuid (0x80000003, (UINT32 *)&Brand[16], (UINT32 *)&Brand[20], (UINT32 *)&Brand[24], (UINT32 *)&Brand[28]);
    AsmCpuid (0x80000004, (UINT32 *)&Brand[32], (UINT32 *)&Brand[36], (UINT32 *)&Brand[40], (UINT32 *)&Brand[44]);
    Brand[47] = '\0';
    PostAsciiToUnicode (Brand, BrandW, 48);
    PostDisplayDetail (L"Brand", BrandW);
  }

  //
  // CPUID leaf 1: Family, Model, Stepping, Logical CPUs, Features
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

  //
  // Brand index from EAX[31:24] (leaf 1)
  //
  BrandIndex = (Eax >> 24) & 0xFF;
  if (BrandIndex > 0) {
    PostDisplayDetailInt (L"Brand Index", BrandIndex);
  }

  //
  // Feature detection from ECX and EDX of leaf 1.
  //
  HasApic   = (Edx >> 9) & 1;
  HasSse    = (Edx >> 25) & 1;
  HasSse2   = (Edx >> 26) & 1;
  HasSse3   = (Ecx >> 0) & 1;
  HasSsse3  = (Ecx >> 9) & 1;
  HasSse41  = (Ecx >> 19) & 1;
  HasSse42  = (Ecx >> 20) & 1;
  HasAvx    = (Ecx >> 28) & 1;
  HasNx     = FALSE;

  PostDisplayDetail (L"APIC",         HasApic   ? L"YES" : L"NO");
  PostDisplayDetail (L"SSE",          HasSse    ? L"YES" : L"NO");
  PostDisplayDetail (L"SSE2",         HasSse2   ? L"YES" : L"NO");
  PostDisplayDetail (L"SSE3",         HasSse3   ? L"YES" : L"NO");
  PostDisplayDetail (L"SSSE3",        HasSsse3  ? L"YES" : L"NO");
  PostDisplayDetail (L"SSE4.1",       HasSse41  ? L"YES" : L"NO");
  PostDisplayDetail (L"SSE4.2",       HasSse42  ? L"YES" : L"NO");
  PostDisplayDetail (L"AVX",          HasAvx    ? L"YES" : L"NO");
  PostDisplayDetail (L"NX (Execute Disable)", HasNx ? L"YES" : L"NO");

  //
  // CPUID extended leaf 0x80000001: NX and long-mode support.
  //
  HasLongMode = FALSE;
  if (MaxExtendedLeaf >= 0x80000001) {
    AsmCpuid (0x80000001, &Eax, &Ebx, &Ecx, &Edx);
    HasNx       = (Edx >> 20) & 1;
    HasLongMode = (Edx >> 29) & 1;
    PostDisplayDetail (L"NX (Execute Disable)", HasNx ? L"YES" : L"NO");
    PostDisplayDetail (L"Long Mode (64-bit)", HasLongMode ? L"YES" : L"NO");
  }

  //
  // CPUID leaf 7: AVX2 support
  //
  HasAvx2 = FALSE;
  if (MaxLeaf >= 7) {
    AsmCpuidEx (7, 0, NULL, &Ebx, NULL, NULL);
    HasAvx2 = (Ebx >> 5) & 1;
    PostDisplayDetail (L"AVX2", HasAvx2 ? L"YES" : L"NO");
  }

  //
  // Build summary detail string.
  //
  UnicodeSPrint (
    Detail, sizeof (Detail),
    L"%a, Family %u Model %u Stepping %u, %u logical CPUs",
    Vendor, Family, Model, Stepping, LogicalCpus
    );
  CopyMem (Record->Detail, Detail, sizeof (Record->Detail) - sizeof (CHAR16));
  Record->Detail[(sizeof (Record->Detail) / sizeof (CHAR16)) - 1] = L'\0';

  //
  // Technical noise: CPUID registers
  //
  {
    CHAR16 Noise[80];
    UINT32 MLeaf = 0;
    AsmCpuid (0, &MLeaf, NULL, NULL, NULL);
    UnicodeSPrint (Noise, sizeof (Noise),
      L"CPUID MAX=0x%04X  V=%a  F=%u M=%u S=%u",
      MLeaf, Vendor, Family, Model, Stepping);
    PostDisplayNoiseUpdate (Noise);
  }

  Record->Stage      = PostStageCpu;
  Record->Result     = PostResultPass;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the MEMORY stage.

  Analyzes the EFI memory map with typed breakdown.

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

  if (Map != NULL && DescriptorSize >= sizeof (EFI_MEMORY_DESCRIPTOR)) {
    for (Index = 0; Index < (MapSize / DescriptorSize); Index++) {
      EFI_MEMORY_DESCRIPTOR *Desc = (EFI_MEMORY_DESCRIPTOR *)((UINT8 *)Map + (Index * DescriptorSize));
      TotalPages += Desc->NumberOfPages;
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

/**
  Execute the PLATFORM stage.

  Checks for SMBIOS and ACPI tables, extracts system information.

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
  SMBIOS_TABLE_ENTRY_POINT *Smbios;
  SMBIOS_STRUCTURE *Hdr;
  UINT8        *StrPtr;
  CHAR16       Buf[32];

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
      Smbios = (SMBIOS_TABLE_ENTRY_POINT *)SmbiosTable;
    }
    if (CompareGuid (&gST->ConfigurationTable[Index].VendorGuid, &mAcpiTableGuid)) {
      FoundAcpi = TRUE;
    }
  }

  PostDisplayDetail (L"SMBIOS", FoundSmbios ? L"PRESENT" : L"NOT FOUND");
  PostDisplayDetail (L"ACPI", FoundAcpi ? L"PRESENT" : L"NOT FOUND");

  if (!FoundSmbios || !FoundAcpi) {
    Result = PostResultWarning;
  }

  //
  // Extract SMBIOS data if available.
  //
  if (Smbios != NULL && Smbios->EntryPointLength > 0 &&
      Smbios->TableAddress != 0 && Smbios->TableLength > 0) {
    Hdr = (SMBIOS_STRUCTURE *)(UINTN)(Smbios->TableAddress);
    if (Hdr != NULL) {
      BOOLEAN FoundBios = FALSE;
      BOOLEAN FoundSys  = FALSE;
      UINT8   *TableEnd;

      TableEnd = (UINT8 *)(UINTN)(Smbios->TableAddress) + Smbios->TableLength;

      while ((UINT8 *)Hdr < TableEnd) {
        if ((UINTN)(TableEnd - (UINT8 *)Hdr) < sizeof (SMBIOS_STRUCTURE) ||
            Hdr->Length < sizeof (SMBIOS_STRUCTURE) ||
            (UINT8 *)Hdr + Hdr->Length > TableEnd) {
          break;
        }
        if (Hdr->Type == 127) {
          break;
        }
        StrPtr = (UINT8 *)Hdr + Hdr->Length;

        switch (Hdr->Type) {
          case 0: {
            SMBIOS_TABLE_TYPE0 *Bios = (SMBIOS_TABLE_TYPE0 *)Hdr;
            PostDisplayDetailInt (L"BIOS Size", (Bios->BiosSize + 1) * 64);
            if (PostSmbiosGetString (StrPtr, Bios->Vendor, Buf, ARRAY_SIZE (Buf), (UINTN)(TableEnd - StrPtr))) {
              PostDisplayDetail (L"BIOS Vendor", Buf);
            }
            if (PostSmbiosGetString (StrPtr, Bios->BiosVersion, Buf, ARRAY_SIZE (Buf), (UINTN)(TableEnd - StrPtr))) {
              PostDisplayDetail (L"BIOS Version", Buf);
            }
            if (PostSmbiosGetString (StrPtr, Bios->BiosReleaseDate, Buf, ARRAY_SIZE (Buf), (UINTN)(TableEnd - StrPtr))) {
              PostDisplayDetail (L"BIOS Release", Buf);
            }
            FoundBios = TRUE;
            break;
          }

          case 1: {
            SMBIOS_TABLE_TYPE1 *Sys = (SMBIOS_TABLE_TYPE1 *)Hdr;
            if (PostSmbiosGetString (StrPtr, Sys->Manufacturer, Buf, ARRAY_SIZE (Buf), (UINTN)(TableEnd - StrPtr))) {
              PostDisplayDetail (L"Manufacturer", Buf);
            }
            if (PostSmbiosGetString (StrPtr, Sys->ProductName, Buf, ARRAY_SIZE (Buf), (UINTN)(TableEnd - StrPtr))) {
              PostDisplayDetail (L"Product Name", Buf);
            }
            if (PostSmbiosGetString (StrPtr, Sys->Version, Buf, ARRAY_SIZE (Buf), (UINTN)(TableEnd - StrPtr))) {
              PostDisplayDetail (L"System Version", Buf);
            }
            if (PostSmbiosGetString (StrPtr, Sys->SerialNumber, Buf, ARRAY_SIZE (Buf), (UINTN)(TableEnd - StrPtr))) {
              PostDisplayDetail (L"Serial Number", Buf);
            }
            //
            // UUID display.
            //
            {
              UINT32 *Uuid32 = (UINT32 *)&Sys->Uuid;
              UnicodeSPrint (
                Buf, sizeof (Buf),
                L"%08X-%04X-%04X-%04X-%04X%08X",
                Uuid32[0], Uuid32[1], Uuid32[2],
                (Uuid32[3] >> 16) & 0xFFFF, Uuid32[3] & 0xFFFF,
                Uuid32[4]
                );
              PostDisplayDetail (L"UUID", Buf);
            }
            FoundSys = TRUE;
            break;
          }

          case 2: {
            SMBIOS_TABLE_TYPE2 *Board = (SMBIOS_TABLE_TYPE2 *)Hdr;
            if (PostSmbiosGetString (StrPtr, Board->Manufacturer, Buf, ARRAY_SIZE (Buf), (UINTN)(TableEnd - StrPtr))) {
              PostDisplayDetail (L"Board Manufacturer", Buf);
            }
            if (PostSmbiosGetString (StrPtr, Board->ProductName, Buf, ARRAY_SIZE (Buf), (UINTN)(TableEnd - StrPtr))) {
              PostDisplayDetail (L"Board Product", Buf);
            }
            break;
          }

          case 4: {
            SMBIOS_TABLE_TYPE4 *Proc = (SMBIOS_TABLE_TYPE4 *)Hdr;
            if (PostSmbiosGetString (StrPtr, Proc->ProcessorVersion, Buf, ARRAY_SIZE (Buf), (UINTN)(TableEnd - StrPtr))) {
              PostDisplayDetail (L"SMBIOS CPU", Buf);
            }
            if (Proc->CurrentSpeed > 0) {
              PostDisplayDetailInt (L"CPU Speed (MHz)", Proc->CurrentSpeed);
            }
            PostDisplayDetailInt (L"CPU Cores", Proc->CoreCount);
            break;
          }

          case 17: {
            SMBIOS_TABLE_TYPE17 *Mem = (SMBIOS_TABLE_TYPE17 *)Hdr;
            if (Mem->Size > 0 && Mem->Size != 0x7FFF) {
              if (Mem->Size == 0xFFFF) {
                PostDisplayDetail (L"Memory", L"Extended");
              } else if (Mem->Size == 0x7FFE) {
                PostDisplayDetail (L"Memory", L"Unknown (Assembled)");
              } else {
                UnicodeSPrint (Buf, sizeof (Buf), L"%lu MB", (UINT64)Mem->Size);
                PostDisplayDetail (L"Memory Slot", Buf);
              }
            }
            if (PostSmbiosGetString (StrPtr, Mem->DeviceLocator, Buf, ARRAY_SIZE (Buf), (UINTN)(TableEnd - StrPtr))) {
              PostDisplayDetail (L"Memory Locator", Buf);
            }
            break;
          }

          default:
            break;
        }

        //
        // Advance to next structure (skip strings).
        //
        while ((StrPtr + 1) < TableEnd && (*StrPtr != 0 || *(StrPtr + 1) != 0)) {
          StrPtr++;
        }
        if ((StrPtr + 1) < TableEnd) {
          StrPtr += 2;
        } else {
          break;
        }
        Hdr = (SMBIOS_STRUCTURE *)StrPtr;
      }
    }
  }

  //
  // Technical noise: platform configuration tables
  //
  {
    CHAR16 Noise[80];
    UnicodeSPrint (Noise, sizeof (Noise),
      L"SMBIOS=%s ACPI=%s  CFG=%lu",
      FoundSmbios ? L"OK" : L"NO",
      FoundAcpi ? L"OK" : L"NO",
      gST != NULL ? gST->NumberOfTableEntries : 0);
    PostDisplayNoiseUpdate (Noise);
  }

  Record->Stage      = PostStagePlatform;
  Record->Result     = Result;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the PCI stage.

  Enumerates PCI devices with class code, subclass, prog IF detection.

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
  UINT8                     ClassCode;
  UINT8                     SubClass;
  UINT8                     ProgIf;
  UINT8                     HeaderType;
  UINTN                     DeviceCount;
  UINTN                     BridgeCount;
  CHAR16                    Detail[80];

  StartUs = PostGetTimeUs ();

  PostDisplayDetail (L"Enumerating PCI devices", L"...");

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

  DeviceCount  = 0;
  BridgeCount  = 0;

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

          //
          // Read Device ID.
          //
          DeviceId = 0xFFFF;
          PciRootBridge->Pci.Read (
                              PciRootBridge,
                              EfiPciWidthUint16,
                              (Bus << 20) | (Device << 15) | (Function << 12) | 2,
                              1,
                              &DeviceId
                              );

          //
          // Read Class Code, Subclass, Prog IF.
          //
          ClassCode = 0;
          SubClass  = 0;
          ProgIf    = 0;
          PciRootBridge->Pci.Read (
                              PciRootBridge,
                              EfiPciWidthUint8,
                              (Bus << 20) | (Device << 15) | (Function << 12) | 0x0A,
                              1,
                              &ClassCode
                              );
          PciRootBridge->Pci.Read (
                              PciRootBridge,
                              EfiPciWidthUint8,
                              (Bus << 20) | (Device << 15) | (Function << 12) | 0x0B,
                              1,
                              &SubClass
                              );
          PciRootBridge->Pci.Read (
                              PciRootBridge,
                              EfiPciWidthUint8,
                              (Bus << 20) | (Device << 15) | (Function << 12) | 0x0C,
                              1,
                              &ProgIf
                              );

          //
          // Display device info.
          //
          if (DeviceCount < 12) {
            UnicodeSPrint (
              Detail, sizeof (Detail),
              L"%02X:%02X.%X %02X:%02X [%02X%02X%02X]",
              Bus, Device, Function,
              VendorId, DeviceId,
              ClassCode, SubClass, ProgIf
              );
            PostDisplayDetail (L"  Device", Detail);
          }

          DeviceCount++;

          //
          // Check header type for multi-function and bridge detection.
          //
          HeaderType = 0;
          if (Function == 0) {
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

          //
          // Detect PCI-to-PCI bridge (Class 0x04, SubClass 0x00 or 0x01).
          //
          if (ClassCode == 0x06 && SubClass == 0x04) {
            BridgeCount++;
          }
        }
      }
    }
  }

  PostDisplayDetailInt (L"PCI Devices", DeviceCount);
  PostDisplayDetailInt (L"PCI Bridges", BridgeCount);

  //
  // Technical noise: PCI enumeration
  //
  {
    CHAR16 Noise[80];
    UnicodeSPrint (Noise, sizeof (Noise),
      L"PCI DEV=%lu BRG=%lu  SEG=0",
      DeviceCount, BridgeCount);
    PostDisplayNoiseUpdate (Noise);
  }

  UnicodeSPrint (
    Detail, sizeof (Detail),
    L"%lu devices, %lu bridges",
    DeviceCount, BridgeCount
    );
  CopyMem (Record->Detail, Detail, sizeof (Record->Detail) - sizeof (CHAR16));
  Record->Detail[(sizeof (Record->Detail) / sizeof (CHAR16)) - 1] = L'\0';

  Record->Stage      = PostStagePci;
  Record->Result     = (DeviceCount > 0) ? PostResultPass : PostResultWarning;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the STORAGE stage.

  Detects block I/O devices with media information.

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
  UINTN                 PresentCount;
  CHAR16                    Detail[80];
  CHAR16                    SizeStr[32];

  StartUs = PostGetTimeUs ();

  PostDisplayDetail (L"Detecting storage devices", L"...");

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

  DeviceCount  = 0;
  PresentCount = 0;

  for (Index = 0; Index < HandleCount; Index++) {
    Status = gBS->HandleProtocol (
                    HandleBuffer[Index],
                    &gEfiBlockIoProtocolGuid,
                    (VOID **)&BlockIo
                    );

    if (!EFI_ERROR (Status) && BlockIo != NULL && BlockIo->Media != NULL) {
      DeviceCount++;

      if (BlockIo->Media->MediaPresent) {
        PresentCount++;

        if (DeviceCount <= 4) {
          UINT64 MediaSize = 0;
          if (BlockIo->Media->LastBlock > 0 && BlockIo->Media->BlockSize > 0) {
            MediaSize = (BlockIo->Media->LastBlock + 1) * BlockIo->Media->BlockSize;
          }

          if (MediaSize >= 1073741824ULL) {
            UnicodeSPrint (SizeStr, sizeof (SizeStr), L"%lu GB", MediaSize / 1073741824ULL);
          } else if (MediaSize >= 1048576ULL) {
            UnicodeSPrint (SizeStr, sizeof (SizeStr), L"%lu MB", MediaSize / 1048576ULL);
          } else {
            UnicodeSPrint (SizeStr, sizeof (SizeStr), L"%lu bytes", MediaSize);
          }

          UnicodeSPrint (
            Detail, sizeof (Detail),
            L"%lu: %s, %s bytes/block, %s, %s%s",
            DeviceCount,
            SizeStr,
            BlockIo->Media->BlockSize,
            BlockIo->Media->RemovableMedia ? L"Removable" : L"Fixed",
            BlockIo->Media->ReadOnly ? L"RO" : L"RW",
            BlockIo->Media->LogicalPartition ? L", Partition" : L""
            );
          PostDisplayDetail (L"  Device", Detail);
        }
      }
    }
  }

  PostDisplayDetailInt (L"Block I/O Devices", DeviceCount);
  PostDisplayDetailInt (L"Media Present", PresentCount);

  //
  // Technical noise: block I/O geometry
  //
  {
    CHAR16 Noise[80];
    UnicodeSPrint (Noise, sizeof (Noise),
      L"BLOCKIO DEV=%lu MEDIA=%lu",
      DeviceCount, PresentCount);
    PostDisplayNoiseUpdate (Noise);
  }

  gBS->FreePool (HandleBuffer);

  Record->Stage      = PostStageStorage;
  Record->Result     = (PresentCount > 0) ? PostResultPass : PostResultUnavailable;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the DISPLAY stage.

  Detects GOP with resolution, pixel format, mode information.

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
  CHAR16                      Detail[80];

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

  if (Gop->Mode != NULL && Gop->Mode->Info != NULL) {
    UnicodeSPrint (
      ResStr, sizeof (ResStr),
      L"%ux%u",
      Gop->Mode->Info->HorizontalResolution,
      Gop->Mode->Info->VerticalResolution
      );
    PostDisplayDetail (L"Resolution", ResStr);
    PostDisplayDetailInt (L"Current Mode", Gop->Mode->Mode);
    PostDisplayDetailInt (L"Max Mode", Gop->Mode->MaxMode);
    PostDisplayDetailInt (L"Frame Buffer Base", Gop->Mode->FrameBufferBase);

    //
    // Pixel format.
    //
    switch (Gop->Mode->Info->PixelFormat) {
      case PixelRedGreenBlueReserved8BitPerColor:
        PostDisplayDetail (L"Pixel Format", L"RGB888");
        break;
      case PixelBlueGreenRedReserved8BitPerColor:
        PostDisplayDetail (L"Pixel Format", L"BGRx8888");
        break;
      case PixelBitMask:
        PostDisplayDetail (L"Pixel Format", L"BitMask");
        break;
      case PixelBltOnly:
        PostDisplayDetail (L"Pixel Format", L"BltOnly");
        break;
      default:
        PostDisplayDetail (L"Pixel Format", L"Unknown");
        break;
    }

    UnicodeSPrint (
      Detail, sizeof (Detail),
      L"%ux%u, %u modes",
      Gop->Mode->Info->HorizontalResolution,
      Gop->Mode->Info->VerticalResolution,
      Gop->Mode->MaxMode
      );
    CopyMem (Record->Detail, Detail, sizeof (Record->Detail) - sizeof (CHAR16));
    Record->Detail[(sizeof (Record->Detail) / sizeof (CHAR16)) - 1] = L'\0';

    //
    // Technical noise: GOP framebuffer
    //
    {
      CHAR16 Noise[80];
      UnicodeSPrint (Noise, sizeof (Noise),
        L"GOP %ux%u  FB=0x%lX  MODE=%lu/%lu",
        Gop->Mode->Info->HorizontalResolution,
        Gop->Mode->Info->VerticalResolution,
        Gop->Mode->FrameBufferBase,
        Gop->Mode->Mode, Gop->Mode->MaxMode);
      PostDisplayNoiseUpdate (Noise);
    }
  }

  Record->Stage      = PostStageDisplay;
  Record->Result     = PostResultPass;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the INPUT stage.

  Detects keyboard, simple pointer, and absolute pointer.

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
  EFI_SIMPLE_TEXT_INPUT_PROTOCOL *TextIn;
  EFI_SIMPLE_POINTER_PROTOCOL *SimplePtr;
  EFI_ABSOLUTE_POINTER_PROTOCOL *AbsPtr;
  UINTN   DeviceCount;
  CHAR16  Detail[64];

  StartUs = PostGetTimeUs ();

  PostDisplayDetail (L"Detecting input devices", L"...");

  TextIn   = NULL;
  SimplePtr = NULL;
  AbsPtr    = NULL;
  DeviceCount = 0;

  //
  // Keyboard (Simple Text Input)
  //
  Status = gBS->LocateProtocol (
                  &mEfiSimpleTextInputProtocolGuid,
                  NULL,
                  (VOID **)&TextIn
                  );
  if (!EFI_ERROR (Status) && TextIn != NULL) {
    PostDisplayDetail (L"Keyboard", L"PRESENT");
    DeviceCount++;
  } else {
    PostDisplayDetail (L"Keyboard", L"NOT FOUND");
  }

  //
  // Simple Pointer
  //
  Status = gBS->LocateProtocol (
                  &gEfiSimplePointerProtocolGuid,
                  NULL,
                  (VOID **)&SimplePtr
                  );
  if (!EFI_ERROR (Status) && SimplePtr != NULL) {
    PostDisplayDetail (L"Simple Pointer", L"PRESENT");
    DeviceCount++;
  } else {
    PostDisplayDetail (L"Simple Pointer", L"NOT FOUND");
  }

  //
  // Absolute Pointer
  //
  Status = gBS->LocateProtocol (
                  &gEfiAbsolutePointerProtocolGuid,
                  NULL,
                  (VOID **)&AbsPtr
                  );
  if (!EFI_ERROR (Status) && AbsPtr != NULL) {
    PostDisplayDetail (L"Absolute Pointer", L"PRESENT");
    DeviceCount++;
  } else {
    PostDisplayDetail (L"Absolute Pointer", L"NOT FOUND");
  }

  UnicodeSPrint (Detail, sizeof (Detail), L"%lu input devices found", DeviceCount);
  CopyMem (Record->Detail, Detail, sizeof (Record->Detail) - sizeof (CHAR16));
  Record->Detail[(sizeof (Record->Detail) / sizeof (CHAR16)) - 1] = L'\0';

  //
  // Technical noise: HID enumeration
  //
  {
    CHAR16 Noise[80];
    UnicodeSPrint (Noise, sizeof (Noise),
      L"HID KEY=%s PTR=%s ABS=%s",
      TextIn != NULL ? L"1" : L"0",
      SimplePtr != NULL ? L"1" : L"0",
      AbsPtr != NULL ? L"1" : L"0");
    PostDisplayNoiseUpdate (Noise);
  }

  Record->Stage      = PostStageInput;
  Record->Result     = (DeviceCount > 0) ? PostResultPass : PostResultUnavailable;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the USB stage.

  Enumerates USB host controllers and attached devices.

  @param[out] Record  Stage record to fill.

  @retval EFI_SUCCESS  Stage completed.
**/
EFI_STATUS
EFIAPI
PostExecUsb (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  UINT64  StartUs;
  EFI_STATUS  Status;
  UINTN   HcCount;
  UINTN   DevCount;
  UINTN   HandleCount;
  EFI_HANDLE  *HandleBuffer;
  CHAR16  Detail[80];

  StartUs = PostGetTimeUs ();

  PostDisplayDetail (L"Enumerating USB devices", L"...");

  HcCount  = 0;
  DevCount = 0;
  HandleBuffer = NULL;

  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiUsb2HcProtocolGuid,
                  NULL,
                  &HandleCount,
                  &HandleBuffer
                  );
  if (!EFI_ERROR (Status) && HandleBuffer != NULL) {
    HcCount = HandleCount;
    FreePool (HandleBuffer);
    HandleBuffer = NULL;
  }

  HandleCount = 0;
  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiUsbIoProtocolGuid,
                  NULL,
                  &HandleCount,
                  &HandleBuffer
                  );
  if (!EFI_ERROR (Status) && HandleBuffer != NULL) {
    DevCount = HandleCount;
    FreePool (HandleBuffer);
    HandleBuffer = NULL;
  }

  UnicodeSPrint (Detail, sizeof (Detail),
    L"%lu HC, %lu devices", HcCount, DevCount);
  CopyMem (Record->Detail, Detail, sizeof (Record->Detail) - sizeof (CHAR16));
  Record->Detail[(sizeof (Record->Detail) / sizeof (CHAR16)) - 1] = L'\0';

  PostDisplayDetail (L"USB Host Controllers", Detail);

  //
  // Technical noise: USB enumeration
  //
  {
    CHAR16 Noise[80];
    UnicodeSPrint (Noise, sizeof (Noise),
      L"USB HC=%lu DEV=%lu", HcCount, DevCount);
    PostDisplayNoiseUpdate (Noise);
  }

  Record->Stage      = PostStageUsb;
  Record->Result     = (HcCount > 0 || DevCount > 0) ? PostResultPass : PostResultUnavailable;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the NETWORK stage.

  Detects network interfaces using Simple Network Protocol.

  @param[out] Record  Stage record to fill.

  @retval EFI_SUCCESS  Stage completed.
**/
EFI_STATUS
EFIAPI
PostExecNetwork (
  OUT WS_POST_STAGE_RECORD *Record
  )
{
  UINT64  StartUs;
  EFI_STATUS  Status;
  UINTN   HandleCount;
  EFI_HANDLE  *HandleBuffer;
  UINTN   Index;
  UINTN   NicCount;
  EFI_SIMPLE_NETWORK_PROTOCOL *Snp;
  UINT8   *Mac;
  STATIC CHAR16 Detail[80];

  StartUs = PostGetTimeUs ();

  PostDisplayDetail (L"Detecting network interfaces", L"...");

  NicCount     = 0;
  HandleBuffer = NULL;

  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiSimpleNetworkProtocolGuid,
                  NULL,
                  &HandleCount,
                  &HandleBuffer
                  );
  if (EFI_ERROR (Status) || HandleBuffer == NULL) {
    PostDisplayDetail (L"Network", L"NOT FOUND");
    UnicodeSPrint (Detail, sizeof (Detail), L"0 NICs");
    CopyMem (Record->Detail, Detail, sizeof (Record->Detail) - sizeof (CHAR16));
    Record->Detail[(sizeof (Record->Detail) / sizeof (CHAR16)) - 1] = L'\0';
    Record->Stage      = PostStageNetwork;
    Record->Result     = PostResultUnavailable;
    Record->StatusCode = EFI_NOT_FOUND;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    return EFI_SUCCESS;
  }

  for (Index = 0; Index < HandleCount; Index++) {
    Snp = NULL;
    Status = gBS->HandleProtocol (
                    HandleBuffer[Index],
                    &gEfiSimpleNetworkProtocolGuid,
                    (VOID **)&Snp
                    );
    if (!EFI_ERROR (Status) && Snp != NULL && Snp->Mode != NULL) {
      Mac = NULL;
      if (Snp->Mode->HwAddressSize == 6) {
        Mac = Snp->Mode->CurrentAddress.Addr;
      }

      if (Mac != NULL) {
        UnicodeSPrint (Detail, sizeof (Detail),
          L"NIC %lu: %02X:%02X:%02X:%02X:%02X:%02X",
          NicCount,
          Mac[0], Mac[1], Mac[2], Mac[3], Mac[4], Mac[5]);
      } else {
        UnicodeSPrint (Detail, sizeof (Detail), L"NIC %lu detected", NicCount);
      }
      PostDisplayDetail (Detail, L"");
      NicCount++;
    }
  }

  FreePool (HandleBuffer);

  UnicodeSPrint (Detail, sizeof (Detail), L"%lu NICs found", NicCount);
  CopyMem (Record->Detail, Detail, sizeof (Record->Detail) - sizeof (CHAR16));
  Record->Detail[(sizeof (Record->Detail) / sizeof (CHAR16)) - 1] = L'\0';

  //
  // Technical noise: network interface
  //
  {
    CHAR16 Noise[80];
    UnicodeSPrint (Noise, sizeof (Noise),
      L"NET NIC=%lu",
      NicCount);
    PostDisplayNoiseUpdate (Noise);
  }

  Record->Stage      = PostStageNetwork;
  Record->Result     = (NicCount > 0) ? PostResultPass : PostResultUnavailable;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the BOOT stage.

  Inspects BootOrder and Boot#### variables for diagnostic purposes.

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
  UINTN               ValidCount;
  UINTN               InvalidCount;
  CHAR16              VarName[16];
  EFI_GUID            EfiGlobalVariable = EFI_GLOBAL_VARIABLE;
  UINT8               *BootOption;
  UINTN               OptionSize;
  CHAR16              Detail[80];
  CHAR16              DescBuf[64];

  StartUs = PostGetTimeUs ();

  PostDisplayDetail (L"Inspecting boot options", L"...");

  //
  // Read BootOrder
  //
  VarSize   = 0;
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

  if (VarSize == 0 || (VarSize % sizeof (UINT16)) != 0) {
    gBS->FreePool (BootOrder);
    Record->Stage      = PostStageBoot;
    Record->Result     = PostResultError;
    Record->StatusCode = EFI_COMPROMISED_DATA;
    Record->DurationUs = PostGetTimeUs () - StartUs;
    return EFI_SUCCESS;
  }

  BootCount  = VarSize / sizeof (UINT16);
  ValidCount = 0;
  InvalidCount = 0;

  //
  // Display BootOrder.
  //
  {
    CHAR16  OrderStr[64];
    UINTN   Pos = 0;
    for (Index = 0; Index < BootCount && Pos < 60; Index++) {
      Pos += UnicodeSPrint (OrderStr + Pos, sizeof (OrderStr) - Pos * sizeof (CHAR16),
        L"%s%04X", Index > 0 ? L"," : L"", BootOrder[Index]);
    }
    PostDisplayDetail (L"Boot Order", OrderStr);
  }

  PostDisplayDetailInt (L"Boot Options", BootCount);

  //
  // List and validate boot options (read-only).
  //
  for (Index = 0; Index < BootCount && Index < 8; Index++) {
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

    if (!EFI_ERROR (Status) && BootOption != NULL && OptionSize >= 6) {
      //
      // Extract description from BOOT#### variable.
      // Format: UINT32 Attributes, UINT16 FilePathSize, ..., CHAR16 Description[]
      //
      UINT16  FilePathSize;
      CopyMem (&FilePathSize, BootOption + 4, sizeof (UINT16));

      if (6 + FilePathSize < OptionSize) {
        //
        // Description starts after attributes + filepathsize + filepath.
        //
        CHAR16 *Desc = (CHAR16 *)(BootOption + 6 + FilePathSize);
        UINTN   DescMax = (OptionSize - 6 - FilePathSize) / sizeof (CHAR16);
        UINTN   DescLen = 0;

        while (DescLen < DescMax && Desc[DescLen] != L'\0') {
          DescLen++;
        }

        if (DescLen > 0 && DescLen < 64) {
          CopyMem (DescBuf, Desc, DescLen * sizeof (CHAR16));
          DescBuf[DescLen] = L'\0';
          UnicodeSPrint (Detail, sizeof (Detail), L"%s: %s", VarName, DescBuf);
          PostDisplayDetail (L"  Option", Detail);
          ValidCount++;
        } else {
          UnicodeSPrint (Detail, sizeof (Detail), L"%s: (empty)", VarName);
          PostDisplayDetail (L"  Option", Detail);
          InvalidCount++;
        }
      } else {
        UnicodeSPrint (Detail, sizeof (Detail), L"%s: (corrupt)", VarName);
        PostDisplayDetail (L"  Option", Detail);
        InvalidCount++;
      }
      gBS->FreePool (BootOption);
    } else {
      UnicodeSPrint (Detail, sizeof (Detail), L"%s: (invalid)", VarName);
      PostDisplayDetail (L"  Option", Detail);
      InvalidCount++;
      if (BootOption != NULL) {
        gBS->FreePool (BootOption);
      }
    }
  }

  PostDisplayDetailInt (L"Valid Entries", ValidCount);
  PostDisplayDetailInt (L"Invalid Entries", InvalidCount);

  //
  // Technical noise: boot manager
  //
  {
    CHAR16 Noise[80];
    UnicodeSPrint (Noise, sizeof (Noise),
      L"BOOT ORDER=%lu  VALID=%lu INV=%lu",
      BootCount, ValidCount, InvalidCount);
    PostDisplayNoiseUpdate (Noise);
  }

  UnicodeSPrint (
    Detail, sizeof (Detail),
    L"%lu valid, %lu invalid",
    ValidCount, InvalidCount
    );
  CopyMem (Record->Detail, Detail, sizeof (Record->Detail) - sizeof (CHAR16));
  Record->Detail[(sizeof (Record->Detail) / sizeof (CHAR16)) - 1] = L'\0';

  gBS->FreePool (BootOrder);

  Record->Stage      = PostStageBoot;
  Record->Result     = PostResultPass;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}

/**
  Execute the POST COMPLETE stage.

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
  Record->PostCode   = WS_POST_CODE_COMPLETE;
  CopyMem (Record->Detail, L"POST complete", sizeof (L"POST complete"));
  return EFI_SUCCESS;
}
