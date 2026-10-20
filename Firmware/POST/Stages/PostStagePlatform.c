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

STATIC EFI_GUID mAcpiTableGuid = { 0x8868E874, 0xE3F5, 0x11D3, { 0xBF, 0x21, 0x00, 0x80, 0xC7, 0x3C, 0x88, 0x81 } };

///
/// Human-readable platform identity, resolved from SMBIOS type 1 at runtime.
///
STATIC CHAR16 mPlatformName[64] = L"Unknown Platform";

CONST CHAR16 *
PostPlatformGetName (
  VOID
  )
{
  return mPlatformName;
}

/**
  Locate the SMBIOS entry point in the UEFI configuration tables.

  @param[out] Smbios  Receives the entry point when found.

  @retval TRUE   SMBIOS entry point found and usable.
  @retval FALSE  SMBIOS unavailable.
**/
STATIC
BOOLEAN
PostPlatformLocateSmbios (
  OUT SMBIOS_TABLE_ENTRY_POINT **Smbios
  )
{
  UINTN Index;

  *Smbios = NULL;

  if (gST == NULL || gST->ConfigurationTable == NULL) {
    return FALSE;
  }

  for (Index = 0; Index < gST->NumberOfTableEntries; Index++) {
    if (CompareGuid (&gST->ConfigurationTable[Index].VendorGuid, &gEfiSmbiosTableGuid) &&
        gST->ConfigurationTable[Index].VendorTable != NULL) {
      *Smbios = (SMBIOS_TABLE_ENTRY_POINT *)gST->ConfigurationTable[Index].VendorTable;
      return TRUE;
    }
  }

  return FALSE;
}

VOID
PostPlatformDetectName (
  VOID
  )
{
  SMBIOS_TABLE_ENTRY_POINT *Smbios;
  SMBIOS_STRUCTURE         *Hdr;
  UINT8                    *TableEnd;
  UINT8                    *StrPtr;
  CHAR16                   Manufacturer[32];
  CHAR16                   Product[32];

  CopyMem (mPlatformName, L"Unknown Platform", sizeof (L"Unknown Platform"));

  if (!PostPlatformLocateSmbios (&Smbios) ||
      Smbios->EntryPointLength < sizeof (SMBIOS_TABLE_ENTRY_POINT) ||
      Smbios->TableAddress == 0 ||
      Smbios->TableLength == 0) {
    return;
  }

  Hdr      = (SMBIOS_STRUCTURE *)(UINTN)Smbios->TableAddress;
  TableEnd = (UINT8 *)(UINTN)Smbios->TableAddress + Smbios->TableLength;

  while ((UINT8 *)Hdr < TableEnd) {
    if ((UINTN)(TableEnd - (UINT8 *)Hdr) < sizeof (SMBIOS_STRUCTURE) ||
        Hdr->Length < sizeof (SMBIOS_STRUCTURE) ||
        (UINT8 *)Hdr + Hdr->Length > TableEnd ||
        Hdr->Type == 127) {
      return;
    }

    StrPtr = (UINT8 *)Hdr + Hdr->Length;

    if (Hdr->Type == 1 && Hdr->Length >= sizeof (SMBIOS_TABLE_TYPE1)) {
      SMBIOS_TABLE_TYPE1 *Sys = (SMBIOS_TABLE_TYPE1 *)Hdr;

      ZeroMem (Manufacturer, sizeof (Manufacturer));
      ZeroMem (Product, sizeof (Product));

      PostSmbiosGetString (StrPtr, Sys->Manufacturer, Manufacturer, ARRAY_SIZE (Manufacturer), (UINTN)(TableEnd - StrPtr));
      PostSmbiosGetString (StrPtr, Sys->ProductName, Product, ARRAY_SIZE (Product), (UINTN)(TableEnd - StrPtr));

      if (Manufacturer[0] != L'\0' && Product[0] != L'\0' &&
          StrCmp (Manufacturer, Product) == 0) {
        UnicodeSPrint (mPlatformName, sizeof (mPlatformName), L"%s", Product);
      } else if (Manufacturer[0] != L'\0' && Product[0] != L'\0') {
        UnicodeSPrint (mPlatformName, sizeof (mPlatformName), L"%s %s", Manufacturer, Product);
      } else if (Product[0] != L'\0') {
        UnicodeSPrint (mPlatformName, sizeof (mPlatformName), L"%s", Product);
      } else if (Manufacturer[0] != L'\0') {
        UnicodeSPrint (mPlatformName, sizeof (mPlatformName), L"%s", Manufacturer);
      }
      return;
    }

    while ((StrPtr + 1) < TableEnd && (*StrPtr != 0 || *(StrPtr + 1) != 0)) {
      StrPtr++;
    }
    if ((StrPtr + 1) < TableEnd) {
      StrPtr += 2;
    } else {
      return;
    }
    Hdr = (SMBIOS_STRUCTURE *)StrPtr;
  }
}

STATIC
BOOLEAN
PostPlatformChecksumValid (
  IN CONST UINT8 *Buffer,
  IN UINTN       Length
  )
{
  UINTN Index;
  UINT8 Sum;

  if (Buffer == NULL || Length == 0) {
    return FALSE;
  }

  Sum = 0;
  for (Index = 0; Index < Length; Index++) {
    Sum = (UINT8)(Sum + Buffer[Index]);
  }

  return (Sum == 0);
}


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
  BOOLEAN      AcpiValid;
  VOID         *SmbiosTable;
  VOID         *AcpiTable;
  SMBIOS_TABLE_ENTRY_POINT *Smbios;
  SMBIOS_STRUCTURE *Hdr;
  UINT8        *StrPtr;
  CHAR16       Buf[32];

  StartUs     = PostGetTimeUs ();
  Result      = PostResultPass;
  FoundSmbios = FALSE;
  FoundAcpi   = FALSE;
  AcpiValid   = FALSE;
  SmbiosTable = NULL;
  AcpiTable   = NULL;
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
    if (CompareGuid (&gST->ConfigurationTable[Index].VendorGuid, &mAcpiTableGuid) ||
        CompareGuid (&gST->ConfigurationTable[Index].VendorGuid, &gEfiAcpiTableGuid)) {
      FoundAcpi = TRUE;
      AcpiTable = gST->ConfigurationTable[Index].VendorTable;
    }
  }

  if (FoundAcpi && AcpiTable != NULL) {
    EFI_ACPI_2_0_ROOT_SYSTEM_DESCRIPTION_POINTER *Rsdp;

    Rsdp = (EFI_ACPI_2_0_ROOT_SYSTEM_DESCRIPTION_POINTER *)AcpiTable;
    AcpiValid = (Rsdp->Signature == EFI_ACPI_2_0_ROOT_SYSTEM_DESCRIPTION_POINTER_SIGNATURE) &&
                PostPlatformChecksumValid ((CONST UINT8 *)Rsdp, 20);

    if (AcpiValid && Rsdp->Revision >= 2) {
      if (Rsdp->Length < sizeof (EFI_ACPI_2_0_ROOT_SYSTEM_DESCRIPTION_POINTER) ||
          Rsdp->Length > 4096) {
        AcpiValid = FALSE;
      } else {
        AcpiValid = PostPlatformChecksumValid ((CONST UINT8 *)Rsdp, Rsdp->Length);
      }
    }
  }

  if (FoundAcpi && !AcpiValid) {
    Result = PostResultError;
  }

  if (FoundSmbios && Smbios == NULL) {
    FoundSmbios = FALSE;
    Result = PostResultError;
    PostDisplayDetail (L"SMBIOS", L"INVALID POINTER");
  }

  PostDisplayDetail (L"SMBIOS", FoundSmbios ? L"PRESENT" : L"NOT FOUND");
  PostDisplayDetail (L"ACPI", FoundAcpi ? (AcpiValid ? L"VALID" : L"INVALID") : L"NOT FOUND");

  if (!FoundSmbios || !FoundAcpi) {
    Result = PostResultWarning;
  }

  //
  // Extract SMBIOS data if available.
  //
  if (Smbios != NULL && Smbios->EntryPointLength >= sizeof (SMBIOS_TABLE_ENTRY_POINT) &&
      Smbios->TableAddress != 0 && Smbios->TableLength > 0 &&
      (UINTN)Smbios->TableAddress <= MAX_UINTN - Smbios->TableLength) {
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
            if (Hdr->Length < sizeof (SMBIOS_TABLE_TYPE0)) {
              break;
            }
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
            if (Hdr->Length < sizeof (SMBIOS_TABLE_TYPE1)) {
              break;
            }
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
            // Cache the platform identity for the banner/status header.
            //
            PostPlatformDetectName ();
            PostDisplayDetail (L"Platform", PostPlatformGetName ());

            //
            // UUID display.
            //
            {
              UnicodeSPrint (
                Buf, sizeof (Buf),
                L"%08X-%04X-%04X-%02X%02X-%02X%02X%02X%02X%02X%02X",
                Sys->Uuid.Data1,
                Sys->Uuid.Data2,
                Sys->Uuid.Data3,
                Sys->Uuid.Data4[0], Sys->Uuid.Data4[1],
                Sys->Uuid.Data4[2], Sys->Uuid.Data4[3],
                Sys->Uuid.Data4[4], Sys->Uuid.Data4[5],
                Sys->Uuid.Data4[6], Sys->Uuid.Data4[7]
                );
              PostDisplayDetail (L"UUID", Buf);
            }
            FoundSys = TRUE;
            break;
          }

          case 2: {
            SMBIOS_TABLE_TYPE2 *Board = (SMBIOS_TABLE_TYPE2 *)Hdr;
            if (Hdr->Length < sizeof (SMBIOS_TABLE_TYPE2)) {
              break;
            }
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
            if (Hdr->Length < sizeof (SMBIOS_TABLE_TYPE4)) {
              break;
            }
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
            if (Hdr->Length < sizeof (SMBIOS_TABLE_TYPE17)) {
              break;
            }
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
      FoundAcpi ? (AcpiValid ? L"OK" : L"BAD") : L"NO",
      gST != NULL ? gST->NumberOfTableEntries : 0);
    PostDisplayNoiseUpdate (Noise);
  }

  Record->Stage      = PostStagePlatform;
  Record->Result     = Result;
  Record->StatusCode = EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}
