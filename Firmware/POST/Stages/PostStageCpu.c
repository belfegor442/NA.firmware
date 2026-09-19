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
#include "PostStages.h"
#include "PostStagesCommon.h"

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
