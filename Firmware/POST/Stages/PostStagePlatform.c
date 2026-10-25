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

STATIC
BOOLEAN
PostPlatformChecksumValid (
  IN CONST UINT8 *Buffer,
  IN UINTN       Length
  );

STATIC
BOOLEAN
PostPlatformGetStringArea (
  IN  UINT8  *Start,
  IN  UINT8  *End,
  OUT UINTN  *AreaSize,
  OUT UINT8  **NextStructure
  )
{
  UINT8 *Cursor;

  if (Start == NULL || End == NULL || AreaSize == NULL || NextStructure == NULL || Start >= End) {
    return FALSE;
  }

  for (Cursor = Start; (UINTN)(End - Cursor) >= 2; Cursor++) {
    if (Cursor[0] == 0 && Cursor[1] == 0) {
      *AreaSize = (UINTN)(Cursor + 2 - Start);
      *NextStructure = Cursor + 2;
      return TRUE;
    }
  }

  return FALSE;
}

/**
  Resolve and validate either the SMBIOS 2.x or SMBIOS 3.x configuration table.
**/
STATIC
EFI_STATUS
PostPlatformLocateSmbios (
  OUT UINT8  **Table,
  OUT UINTN  *TableLength
  )
{
  VOID                       *Smbios2Table;
  VOID                       *Smbios3Table;
  UINTN                      Index;
  BOOLEAN                    Smbios2Present;
  BOOLEAN                    Smbios3Present;
  SMBIOS_TABLE_ENTRY_POINT   *Smbios2;
  SMBIOS_TABLE_3_0_ENTRY_POINT *Smbios3;
  UINTN                      IntermediateLength;

  if (Table == NULL || TableLength == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  *Table = NULL;
  *TableLength = 0;
  Smbios2Table = NULL;
  Smbios3Table = NULL;
  Smbios2Present = FALSE;
  Smbios3Present = FALSE;

  if (gST == NULL || gST->ConfigurationTable == NULL) {
    return EFI_NOT_FOUND;
  }

  for (Index = 0; Index < gST->NumberOfTableEntries; Index++) {
    if (CompareGuid (&gST->ConfigurationTable[Index].VendorGuid, &gEfiSmbiosTableGuid)) {
      Smbios2Table = gST->ConfigurationTable[Index].VendorTable;
      Smbios2Present = TRUE;
    } else if (CompareGuid (&gST->ConfigurationTable[Index].VendorGuid, &gEfiSmbios3TableGuid)) {
      Smbios3Table = gST->ConfigurationTable[Index].VendorTable;
      Smbios3Present = TRUE;
    }
  }

  if (Smbios2Present && Smbios2Table != NULL) {
    Smbios2 = (SMBIOS_TABLE_ENTRY_POINT *)Smbios2Table;
    IntermediateLength = sizeof (Smbios2->IntermediateAnchorString) +
                         sizeof (Smbios2->IntermediateChecksum) +
                         sizeof (Smbios2->TableLength) +
                         sizeof (Smbios2->TableAddress) +
                         sizeof (Smbios2->NumberOfSmbiosStructures) +
                         sizeof (Smbios2->SmbiosBcdRevision);
    if (CompareMem (Smbios2->AnchorString, SMBIOS_ANCHOR_STRING, SMBIOS_ANCHOR_STRING_LENGTH) == 0 &&
        Smbios2->EntryPointLength >= sizeof (*Smbios2) &&
        Smbios2->EntryPointLength <= 64 &&
        PostPlatformChecksumValid ((CONST UINT8 *)Smbios2, Smbios2->EntryPointLength) &&
        CompareMem (Smbios2->IntermediateAnchorString, "_DMI_", sizeof (Smbios2->IntermediateAnchorString)) == 0 &&
        PostPlatformChecksumValid ((CONST UINT8 *)&Smbios2->IntermediateAnchorString, IntermediateLength) &&
        Smbios2->TableAddress != 0 && Smbios2->TableLength != 0 &&
        (UINTN)Smbios2->TableAddress <= MAX_UINTN - Smbios2->TableLength) {
      *Table = (UINT8 *)(UINTN)Smbios2->TableAddress;
      *TableLength = Smbios2->TableLength;
      return EFI_SUCCESS;
    }
  }

  if (Smbios3Present && Smbios3Table != NULL) {
    Smbios3 = (SMBIOS_TABLE_3_0_ENTRY_POINT *)Smbios3Table;
    if (CompareMem (Smbios3->AnchorString, SMBIOS_3_0_ANCHOR_STRING, SMBIOS_3_0_ANCHOR_STRING_LENGTH) == 0 &&
        Smbios3->EntryPointLength >= sizeof (*Smbios3) &&
        Smbios3->EntryPointLength <= 64 &&
        PostPlatformChecksumValid ((CONST UINT8 *)Smbios3, Smbios3->EntryPointLength) &&
        Smbios3->TableAddress != 0 && Smbios3->TableMaximumSize != 0 &&
        Smbios3->TableMaximumSize <= 16 * 1024 * 1024 &&
        Smbios3->TableAddress <= MAX_UINTN - Smbios3->TableMaximumSize) {
      *Table = (UINT8 *)(UINTN)Smbios3->TableAddress;
      *TableLength = Smbios3->TableMaximumSize;
      return EFI_SUCCESS;
    }
  }

  return (Smbios2Present || Smbios3Present) ? EFI_COMPROMISED_DATA : EFI_NOT_FOUND;
}

VOID
PostPlatformDetectName (
  VOID
  )
{
  UINT8                    *Table;
  UINTN                    TableLength;
  UINT8                    *TableEnd;
  SMBIOS_STRUCTURE         *Hdr;
  UINT8                    *StrPtr;
  UINT8                    *NextStructure;
  UINTN                    StringAreaSize;
  CHAR16                   Manufacturer[32];
  CHAR16                   Product[32];

  CopyMem (mPlatformName, L"Unknown Platform", sizeof (L"Unknown Platform"));

  if (EFI_ERROR (PostPlatformLocateSmbios (&Table, &TableLength))) {
    return;
  }

  Hdr = (SMBIOS_STRUCTURE *)Table;
  TableEnd = Table + TableLength;

  while ((UINT8 *)Hdr < TableEnd) {
    if ((UINTN)(TableEnd - (UINT8 *)Hdr) < sizeof (SMBIOS_STRUCTURE) ||
        Hdr->Length < sizeof (SMBIOS_STRUCTURE) ||
        (UINT8 *)Hdr + Hdr->Length > TableEnd ||
        Hdr->Type == 127) {
      return;
    }

    StrPtr = (UINT8 *)Hdr + Hdr->Length;
    if (!PostPlatformGetStringArea (StrPtr, TableEnd, &StringAreaSize, &NextStructure)) {
      return;
    }

    if (Hdr->Type == 1 &&
        Hdr->Length >= OFFSET_OF (SMBIOS_TABLE_TYPE1, ProductName) + sizeof (((SMBIOS_TABLE_TYPE1 *)Hdr)->ProductName)) {
      SMBIOS_TABLE_TYPE1 *Sys = (SMBIOS_TABLE_TYPE1 *)Hdr;

      ZeroMem (Manufacturer, sizeof (Manufacturer));
      ZeroMem (Product, sizeof (Product));

      PostSmbiosGetString (StrPtr, Sys->Manufacturer, Manufacturer, ARRAY_SIZE (Manufacturer), StringAreaSize);
      PostSmbiosGetString (StrPtr, Sys->ProductName, Product, ARRAY_SIZE (Product), StringAreaSize);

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

    Hdr = (SMBIOS_STRUCTURE *)NextStructure;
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
  EFI_STATUS   SmbiosStatus;
  UINT8        *SmbiosTable;
  UINTN        SmbiosLength;
  VOID         *AcpiTable;
  SMBIOS_STRUCTURE *Hdr;
  UINT8        *StrPtr;
  UINT8        *NextStructure;
  UINTN        StringAreaSize;
  CHAR16       Buf[32];
  CHAR16       MemorySummary[96];
  UINT64       InstalledMemoryBytes;
  UINTN        MemorySlotCount;
  UINTN        PopulatedMemorySlotCount;
  UINTN        UnknownMemorySizeCount;

  StartUs     = PostGetTimeUs ();
  Result      = PostResultPass;
  FoundSmbios = FALSE;
  FoundAcpi   = FALSE;
  AcpiValid   = FALSE;
  SmbiosTable = NULL;
  SmbiosLength = 0;
  AcpiTable   = NULL;
  InstalledMemoryBytes = 0;
  MemorySlotCount = 0;
  PopulatedMemorySlotCount = 0;
  UnknownMemorySizeCount = 0;

  if (Record == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  SmbiosStatus = PostPlatformLocateSmbios (&SmbiosTable, &SmbiosLength);
  FoundSmbios = !EFI_ERROR (SmbiosStatus);
  if (SmbiosStatus == EFI_COMPROMISED_DATA) {
    Result = PostResultError;
  }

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
  } else if (FoundAcpi) {
    Result = PostResultError;
  }

  if (FoundAcpi && !AcpiValid) {
    Result = PostResultError;
  }

  PostDisplayDetail (
    L"SMBIOS",
    FoundSmbios ? L"PRESENT" : ((SmbiosStatus == EFI_NOT_FOUND) ? L"NOT FOUND" : L"INVALID")
    );
  PostDisplayDetail (L"ACPI", FoundAcpi ? (AcpiValid ? L"VALID" : L"INVALID") : L"NOT FOUND");

  if (Result == PostResultPass && (!FoundSmbios || !FoundAcpi)) {
    Result = PostResultWarning;
  }

  //
  // Extract SMBIOS data if available.
  //
  if (SmbiosTable != NULL && SmbiosLength > 0) {
    Hdr = (SMBIOS_STRUCTURE *)SmbiosTable;
    if (Hdr != NULL) {
      BOOLEAN FoundBios = FALSE;
      BOOLEAN FoundSys  = FALSE;
      BOOLEAN FoundEndOfTable = FALSE;
      UINT8   *TableEnd;

      TableEnd = SmbiosTable + SmbiosLength;

      while ((UINT8 *)Hdr < TableEnd) {
        if ((UINTN)(TableEnd - (UINT8 *)Hdr) < sizeof (SMBIOS_STRUCTURE) ||
            Hdr->Length < sizeof (SMBIOS_STRUCTURE) ||
            (UINT8 *)Hdr + Hdr->Length > TableEnd) {
          Result = PostResultError;
          break;
        }
        if (Hdr->Type == 127) {
          if (Hdr->Length != sizeof (SMBIOS_STRUCTURE) ||
              !PostPlatformGetStringArea ((UINT8 *)Hdr + Hdr->Length, TableEnd, &StringAreaSize, &NextStructure)) {
            Result = PostResultError;
          } else {
            FoundEndOfTable = TRUE;
          }
          break;
        }
        StrPtr = (UINT8 *)Hdr + Hdr->Length;
        if (!PostPlatformGetStringArea (StrPtr, TableEnd, &StringAreaSize, &NextStructure)) {
          Result = PostResultError;
          break;
        }

        switch (Hdr->Type) {
          case 0: {
            SMBIOS_TABLE_TYPE0 *Bios = (SMBIOS_TABLE_TYPE0 *)Hdr;
            if (Hdr->Length < OFFSET_OF (SMBIOS_TABLE_TYPE0, BiosReleaseDate) + sizeof (Bios->BiosReleaseDate)) {
              Result = PostResultWarning;
              break;
            }
            PostDisplayDetailInt (L"BIOS Size", (Bios->BiosSize + 1) * 64);
            if (PostSmbiosGetString (StrPtr, Bios->Vendor, Buf, ARRAY_SIZE (Buf), StringAreaSize)) {
              PostDisplayDetail (L"BIOS Vendor", Buf);
            }
            if (PostSmbiosGetString (StrPtr, Bios->BiosVersion, Buf, ARRAY_SIZE (Buf), StringAreaSize)) {
              PostDisplayDetail (L"BIOS Version", Buf);
            }
            if (PostSmbiosGetString (StrPtr, Bios->BiosReleaseDate, Buf, ARRAY_SIZE (Buf), StringAreaSize)) {
              PostDisplayDetail (L"BIOS Release", Buf);
            }
            FoundBios = TRUE;
            break;
          }

          case 1: {
            SMBIOS_TABLE_TYPE1 *Sys = (SMBIOS_TABLE_TYPE1 *)Hdr;
            if (Hdr->Length < OFFSET_OF (SMBIOS_TABLE_TYPE1, SerialNumber) + sizeof (Sys->SerialNumber)) {
              Result = PostResultWarning;
              break;
            }
            if (PostSmbiosGetString (StrPtr, Sys->Manufacturer, Buf, ARRAY_SIZE (Buf), StringAreaSize)) {
              PostDisplayDetail (L"Manufacturer", Buf);
            }
            if (PostSmbiosGetString (StrPtr, Sys->ProductName, Buf, ARRAY_SIZE (Buf), StringAreaSize)) {
              PostDisplayDetail (L"Product Name", Buf);
            }
            if (PostSmbiosGetString (StrPtr, Sys->Version, Buf, ARRAY_SIZE (Buf), StringAreaSize)) {
              PostDisplayDetail (L"System Version", Buf);
            }
            if (PostSmbiosGetString (StrPtr, Sys->SerialNumber, Buf, ARRAY_SIZE (Buf), StringAreaSize)) {
              PostDisplayDetail (L"Serial Number", Buf);
            }

            //
            // Cache the platform identity for the banner/status header.
            //
            PostPlatformDetectName ();
            PostDisplayDetail (L"Platform", PostPlatformGetName ());

            // UUID was added after the original SMBIOS type 1 fields.
            // Older valid SMBIOS revisions may omit it.
            if (Hdr->Length >= OFFSET_OF (SMBIOS_TABLE_TYPE1, Uuid) + sizeof (Sys->Uuid)) {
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
            if (Hdr->Length < OFFSET_OF (SMBIOS_TABLE_TYPE2, ProductName) + sizeof (Board->ProductName)) {
              Result = PostResultWarning;
              break;
            }
            if (PostSmbiosGetString (StrPtr, Board->Manufacturer, Buf, ARRAY_SIZE (Buf), StringAreaSize)) {
              PostDisplayDetail (L"Board Manufacturer", Buf);
            }
            if (PostSmbiosGetString (StrPtr, Board->ProductName, Buf, ARRAY_SIZE (Buf), StringAreaSize)) {
              PostDisplayDetail (L"Board Product", Buf);
            }
            break;
          }

          case 4: {
            SMBIOS_TABLE_TYPE4 *Proc = (SMBIOS_TABLE_TYPE4 *)Hdr;
            if (Hdr->Length < OFFSET_OF (SMBIOS_TABLE_TYPE4, CoreCount) + sizeof (Proc->CoreCount)) {
              Result = PostResultWarning;
              break;
            }
            if (PostSmbiosGetString (StrPtr, Proc->ProcessorVersion, Buf, ARRAY_SIZE (Buf), StringAreaSize)) {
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
            UINT64 CapacityBytes;

            if (Hdr->Length < OFFSET_OF (SMBIOS_TABLE_TYPE17, DeviceLocator) + sizeof (Mem->DeviceLocator)) {
              Result = PostResultWarning;
              break;
            }

            if (MemorySlotCount < MAX_UINTN) {
              MemorySlotCount++;
            }
            CapacityBytes = 0;
            if (Mem->Size == 0) {
              // The SMBIOS slot is present but unpopulated.
            } else if (Mem->Size == 0x7FFF) {
              if (Hdr->Length >=
                  OFFSET_OF (SMBIOS_TABLE_TYPE17, ExtendedSize) + sizeof (Mem->ExtendedSize)) {
                if ((Mem->ExtendedSize & 0x7FFFFFFF) > 0) {
                  CapacityBytes = (UINT64)(Mem->ExtendedSize & 0x7FFFFFFF) * 1048576ULL;
                } else {
                  UnknownMemorySizeCount++;
                }
              } else {
                UnknownMemorySizeCount++;
              }
            } else if (Mem->Size == 0xFFFF || Mem->Size == 0x7FFE) {
              UnknownMemorySizeCount++;
            } else if ((Mem->Size & 0x8000) != 0) {
              CapacityBytes = (UINT64)(Mem->Size & 0x7FFF) * 1024ULL;
            } else {
              CapacityBytes = (UINT64)Mem->Size * 1048576ULL;
            }

            if (Mem->Size != 0 && PopulatedMemorySlotCount < MAX_UINTN) {
              PopulatedMemorySlotCount++;
            }
            if (CapacityBytes > 0) {
              if (CapacityBytes > MAX_UINT64 - InstalledMemoryBytes) {
                Result = PostResultWarning;
                UnknownMemorySizeCount++;
              } else {
                InstalledMemoryBytes += CapacityBytes;
                UnicodeSPrint (
                  Buf,
                  sizeof (Buf),
                  L"%lu MiB",
                  CapacityBytes / 1048576ULL
                  );
                PostDisplayDetail (L"Memory Slot", Buf);
              }
            }
            if (PostSmbiosGetString (StrPtr, Mem->DeviceLocator, Buf, ARRAY_SIZE (Buf), StringAreaSize)) {
              PostDisplayDetail (L"Memory Locator", Buf);
            }
            break;
          }

          default:
            break;
        }

        //
        // Advance to the next structure after its validated string set.
        //
        Hdr = (SMBIOS_STRUCTURE *)NextStructure;
      }

      if (!FoundEndOfTable) {
        Result = PostResultError;
      }

      PostDisplayDetail (L"SMBIOS BIOS Record", FoundBios ? L"FOUND" : L"NOT FOUND");
      PostDisplayDetail (L"SMBIOS System Record", FoundSys ? L"FOUND" : L"NOT FOUND");
      if (MemorySlotCount > 0) {
        UnicodeSPrint (
          MemorySummary,
          sizeof (MemorySummary),
          L"%lu/%lu slots, %lu MiB known%s",
          PopulatedMemorySlotCount,
          MemorySlotCount,
          InstalledMemoryBytes / 1048576ULL,
          (UnknownMemorySizeCount > 0) ? L", some sizes unknown" : L""
          );
        PostDisplayDetail (L"SMBIOS Memory", MemorySummary);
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
  Record->StatusCode = (Result == PostResultError) ? EFI_COMPROMISED_DATA :
                       (Result == PostResultWarning) ? EFI_NOT_FOUND : EFI_SUCCESS;
  Record->DurationUs = PostGetTimeUs () - StartUs;
  return EFI_SUCCESS;
}
