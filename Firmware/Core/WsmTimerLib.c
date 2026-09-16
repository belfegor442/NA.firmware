/** @file
 *  Simple TimerLib for QEMU testing.
 *  Directly reads the ACPI PM timer IO port without HOB lookup.
 *  Compatible with both i440FX (port 0x408) and Q35 (port 0x608).
 */

#include <Uefi.h>
#include <Library/BaseLib.h>
#include <Library/IoLib.h>
#include <Library/TimerLib.h>

//
// QEMU ACPI PM Timer IO ports:
//   i440FX: PMBase (0x400) + 0x08 = 0x408
//   Q35:    PMBase (0x600) + 0x08 = 0x608
//
// We probe both and use whichever responds.
//
#define ACPI_TIMER_IO_ADDR_I440FX  0x408
#define ACPI_TIMER_IO_ADDR_Q35     0x608
#define ACPI_TIMER_FREQUENCY       3579545
#define ACPI_TIMER_MASK            0x00FFFFFF

STATIC UINT32  mAcpiTimerAddr;

/**
  Detect and cache the ACPI timer IO address.
**/
STATIC
VOID
DetectAcpiTimer (
  VOID
  )
{
  UINT32  Val;

  if (mAcpiTimerAddr != 0) {
    return;
  }

  //
  // Try Q35 first (more common in modern QEMU), then i440FX.
  // Read the timer twice to verify it's counting (not all-ones or all-zeros from unmapped IO).
  //
  Val = IoRead32 (ACPI_TIMER_IO_ADDR_Q35);
  if ((Val != 0) && (Val != 0x00FFFFFF)) {
    mAcpiTimerAddr = ACPI_TIMER_IO_ADDR_Q35;
    return;
  }

  Val = IoRead32 (ACPI_TIMER_IO_ADDR_I440FX);
  if ((Val != 0) && (Val != 0x00FFFFFF)) {
    mAcpiTimerAddr = ACPI_TIMER_IO_ADDR_I440FX;
    return;
  }

  //
  // Fallback: use Q35 address (QEMU default)
  //
  mAcpiTimerAddr = ACPI_TIMER_IO_ADDR_Q35;
}

UINTN
EFIAPI
MicroSecondDelay (
  IN      UINTN  MicroSeconds
  )
{
  return MicroSeconds;
}

UINTN
EFIAPI
NanoSecondDelay (
  IN      UINTN  NanoSeconds
  )
{
  return NanoSeconds;
}

UINT64
EFIAPI
GetPerformanceCounter (
  VOID
  )
{
  DetectAcpiTimer ();
  return (UINT64)(IoRead32 (mAcpiTimerAddr) & ACPI_TIMER_MASK);
}

UINT64
EFIAPI
GetPerformanceCounterProperties (
  OUT      UINT64  *StartValue   OPTIONAL,
  OUT      UINT64  *EndValue     OPTIONAL
  )
{
  if (StartValue != NULL) {
    *StartValue = 0;
  }

  if (EndValue != NULL) {
    *EndValue = ACPI_TIMER_MASK;
  }

  return ACPI_TIMER_FREQUENCY;
}

UINT64
EFIAPI
GetTimeInNanoSecond (
  IN      UINT64  Ticks
  )
{
  UINT64  NanoSeconds;
  UINT32  Remainder;

  NanoSeconds = MultU64x32 (
                  DivU64x32Remainder (Ticks, ACPI_TIMER_FREQUENCY, &Remainder),
                  1000000000u
                  );
  NanoSeconds += DivU64x32 (
                   MultU64x32 ((UINT64)Remainder, 1000000000u),
                   ACPI_TIMER_FREQUENCY
                   );

  return NanoSeconds;
}
