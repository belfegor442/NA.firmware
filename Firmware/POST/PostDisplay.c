/** @file
 *  North Assembly POST and boot display.
 *
 *  The POST dashboard expands to the active GOP text grid and falls back to
 *  the compact firmware page when the display cannot fit the full layout.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/UefiLib.h>
#include <Library/BaseLib.h>
#include <Library/PrintLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/TimerLib.h>
#include <Library/DebugLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Protocol/BlockIo.h>
#include <Protocol/SimpleNetwork.h>
#include <Protocol/UsbIo.h>
#include <Protocol/Tcg2Protocol.h>
#include <Guid/GlobalVariable.h>

#include "WsPostManager.h"
#include "PostDiagnosticTypes.h"
#include "PostDisplayFormat.h"
#include "PostDisplayEvents.h"
#include "PostDisplay.h"
#include "PostLogger.h"
#include "PostNvmeTelemetry.h"
#include "../Core/WSFirmwareCore.h"
#include "../UI/UiRenderer.h"
#include "../UI/UiTheme.h"
#include "../UI/UiBrandingData.h"
#include "../UI/UiSettings.h"

#define WS_UI_PAGE_COLUMNS       80
#define WS_UI_PAGE_ROWS          25
#define WS_UI_DASHBOARD_MIN_COLUMNS 140
#define WS_UI_DASHBOARD_MIN_ROWS  50
#define WS_UI_POST_GROUP_COUNT   8
#define WS_UI_MAX_TEXT           96
#define WS_UI_SCANLINE_CHAR_DELAY_US  3000
#define WS_UI_NUMERIC_FRAME_DELAY_US  40000
#define WS_UI_NUMERIC_MAX_FRAMES      12
#define WS_UI_MEMORY_STRESS_FRAME_DELAY_US  1000
#define WS_UI_MEMORY_STRESS_BAR_CELLS       20
#define WS_UI_MEMORY_TOTAL_BAR_CELLS        32
#define WS_UI_STAGE_BAR_FRAME_DELAY_US      1000
#define WS_UI_EVENT_CAPACITY     512
#define WS_UI_EVENT_TEXT_MAX     WS_POST_EVENT_DETAIL_MAX
#define WS_UI_MEMORY_MAX_VISIBLE_DESCRIPTORS 66
#define WS_UI_MEMORY_MAP_WIDTH  48
#define WS_UI_MEMORY_MAP_LOW_END (4ULL * 1024 * 1024 * 1024)
#define WS_UI_MEMORY_MAP_LOW_CELLS 32
#define WS_UI_MEMORY_MAP_HIGH_CELLS \
  (WS_UI_MEMORY_MAP_WIDTH - WS_UI_MEMORY_MAP_LOW_CELLS)

#define WS_UI_MAP_CONVENTIONAL  BIT0
#define WS_UI_MAP_BOOT_SERVICES BIT1
#define WS_UI_MAP_LOADER        BIT2
#define WS_UI_MAP_RUNTIME       BIT3
#define WS_UI_MAP_ACPI          BIT4
#define WS_UI_MAP_MMIO          BIT5
#define WS_UI_MAP_PERSISTENT    BIT6
#define WS_UI_MAP_OTHER         BIT7

typedef enum {
  UiGroupCpu = 0,
  UiGroupMemory,
  UiGroupMotherboard,
  UiGroupStorage,
  UiGroupGraphics,
  UiGroupPeripherals,
  UiGroupSecurity,
  UiGroupBootDevices
} WS_UI_POST_GROUP;

STATIC CONST CHAR16 *mGroupNames[WS_UI_POST_GROUP_COUNT] = {
  L"CPU",
  L"MEMORY",
  L"MOTHERBOARD",
  L"STORAGE",
  L"GRAPHICS",
  L"PERIPHERALS",
  L"SECURITY",
  L"BOOT DEVICES"
};

STATIC INT32          mScreenCols = WS_UI_PAGE_COLUMNS;
STATIC INT32          mScreenRows = WS_UI_PAGE_ROWS;
STATIC INT32          mFrameLeft;
STATIC INT32          mFrameRight;
STATIC INT32          mFrameTop;
STATIC INT32          mFrameBottom;
STATIC INT32          mStageFirstRow;
STATIC INT32          mCurrentStage = -1;
STATIC BOOLEAN        mPostLive;
STATIC BOOLEAN        mDashboardMode;
STATIC BOOLEAN        mStageHeaderAnimationActive;
STATIC UINTN          mDashboardTimingAnimationStage;
STATIC WS_POST_RESULT mStageResults[PostStageCount];
STATIC BOOLEAN       mStageKnown[PostStageCount];
STATIC BOOLEAN       mStageCompleted[PostStageCount];
STATIC UINT64         mStageDurations[PostStageCount];
STATIC CHAR16        mCurrentDetailLabel[WS_UI_MAX_TEXT];
STATIC CHAR16        mCurrentDetailValue[WS_UI_MAX_TEXT];
STATIC CHAR16        mNoiseLine[96];
STATIC CHAR16        mCpuBrand[64];
STATIC CHAR16        mCpuLogicalCount[16];
STATIC CHAR16        mCpuFamily[16];
STATIC CHAR16        mCpuModel[16];
STATIC CHAR16        mCpuStepping[16];
STATIC CHAR16        mCpuCoreCount[32];
STATIC CHAR16        mCpuAvx2[8];
STATIC CHAR16        mCpuReportedMhz[32];
STATIC CHAR16        mMemoryAddressable[24];
STATIC CHAR16        mMemoryConventional[24];
STATIC CHAR16        mMemorySmbios[72];
STATIC CHAR16        mBootOrderSummary[64];
STATIC CHAR16        mBootOptionCount[12];
STATIC CHAR16        mBootValidCount[12];
STATIC CHAR16        mBootInvalidCount[12];
STATIC CHAR16        mBootVolumeCount[12];
STATIC CHAR16        mPlatformName[64];
STATIC CHAR16        mBiosVendor[48];
STATIC CHAR16        mBiosVersion[48];
STATIC CHAR16        mGpuPciIdentity[32];
STATIC CHAR16        mPciDeviceLines[3][40];
STATIC UINTN         mPciDeviceCount;
STATIC UINTN         mPciReadErrors;
STATIC UINTN         mSataControllerCount;
STATIC UINTN         mNvmeControllerCount;
STATIC UINTN         mUsbControllerCount;
STATIC BOOLEAN       mPciScanActive;
STATIC BOOLEAN       mPciScanComplete;
STATIC UINTN          mDashboardPage;
STATIC UINTN          mDashboardSelectedRegion;
STATIC UINTN          mDashboardLogFilter;
STATIC BOOLEAN        mDashboardResultKnown;
STATIC WS_POST_RESULT mDashboardOverallResult;
STATIC WS_POST_STAGE_RECORD mPreviousStages[WS_POST_MAX_STAGES];
STATIC UINTN                 mPreviousStageCount;
STATIC BOOLEAN               mPreviousResultsAvailable;
typedef struct {
  UINT64 TimestampUs;
  UINT8  PostCode;
  UINT8  Type;
  UINT8  Stage;
  UINT8  Result;
  CHAR16 Detail[WS_UI_EVENT_TEXT_MAX];
} WS_UI_DASHBOARD_EVENT;
STATIC WS_UI_DASHBOARD_EVENT mDashboardEvents[WS_UI_EVENT_CAPACITY];
STATIC UINTN                 mDashboardEventHead;
STATIC UINTN                 mDashboardEventCount;
STATIC UINT64                mDashboardEventTotal;
STATIC UINTN                 mDashboardLogOffset;
STATIC UINT64                mDashboardStartUs;
STATIC UINTN                 mDashboardMemoryMapExpected;
STATIC BOOLEAN               mDashboardMemoryMapAvailable;
STATIC BOOLEAN               mDashboardMemoryMapScanning;
STATIC BOOLEAN               mDashboardMemoryMapSuccessful;
STATIC UINTN         mActivityFrame;
STATIC BOOLEAN  mPerfExtended;
STATIC UINT64   mPerfLastTicks;
STATIC UINT64   mPerfExtension;
STATIC UINT64   mPerfCounterRange;
STATIC UINT64   mPostAnimationDelayUs;
STATIC BOOLEAN  mPostNumericAnimationActive;
STATIC BOOLEAN  mMemoryStressProgressInitialized;
STATIC UINTN    mMemoryStressPattern;
STATIC BOOLEAN  mMemoryStressVerify;
STATIC UINTN    mMemoryStressPhaseFill;
STATIC UINTN    mMemoryStressOverallFill;
STATIC UINT64   mMemoryStressAnimationDelayStartUs;

STATIC
VOID
PostDisplayDrawDashboard (
  IN BOOLEAN                       Final,
  IN CONST WS_POST_MANAGER_CONTEXT *Context OPTIONAL
  );

STATIC
VOID
PostDisplayDrawDashboardFooter (
  VOID
  );

STATIC
VOID
PostDisplayRefreshDashboard (
  VOID
  );

STATIC
VOID
PostDisplayRecordDetailEvent (
  IN CONST CHAR16  *Label,
  IN CONST CHAR16  *Value
  );

STATIC
VOID
PostDisplayDrawDashboardInteractivePage (
  VOID
  );

STATIC
VOID
PostDisplayDrawAnimatedDashboardDetail (
  IN CONST CHAR16  *Label,
  IN CONST CHAR16  *Value
  );

STATIC
VOID
PostDisplayCopyText (
  OUT CHAR16        *Destination,
  IN UINTN          DestinationSize,
  IN CONST CHAR16   *Source
  );

STATIC
VOID
PostDisplayWriteField (
  IN INT32         Row,
  IN INT32         Column,
  IN INT32         Width,
  IN CONST CHAR16  *Text,
  IN UINTN         Attribute
  );

STATIC
VOID
PostDisplayFillRow (
  IN INT32  Row,
  IN INT32  StartColumn,
  IN INT32  EndColumn,
  IN UINTN  Attribute
  );

STATIC
VOID
PostDisplayGetVersion (
  OUT CHAR16 *Buffer,
  IN UINTN   BufferSize
  )
{
  UnicodeSPrint (
    Buffer,
    BufferSize,
    L"%u.%u.%u",
    WS_FIRMWARE_VERSION_MAJOR,
    WS_FIRMWARE_VERSION_MINOR,
    WS_FIRMWARE_VERSION_PATCH
    );
}

STATIC
VOID
PostDisplayReadSecurityState (
  OUT CHAR16 *SecureBoot,
  IN UINTN   SecureBootSize,
  OUT CHAR16 *SetupMode,
  IN UINTN   SetupModeSize,
  OUT CHAR16 *Tpm2,
  IN UINTN   Tpm2Size
  )
{
  EFI_STATUS Status;
  UINTN      DataSize;
  UINT8      Value;
  VOID       *Tcg2Protocol;

  if (SecureBoot == NULL || SecureBootSize < sizeof (L"UNKNOWN") ||
      SetupMode == NULL || SetupModeSize < sizeof (L"UNKNOWN") ||
      Tpm2 == NULL || Tpm2Size < sizeof (L"UNKNOWN")) {
    return;
  }

  UnicodeSPrint (SecureBoot, SecureBootSize, L"UNKNOWN");
  UnicodeSPrint (SetupMode, SetupModeSize, L"UNKNOWN");
  UnicodeSPrint (Tpm2, Tpm2Size, L"UNKNOWN");

  if (gRT == NULL || gRT->GetVariable == NULL) {
    UnicodeSPrint (SecureBoot, SecureBootSize, L"RUNTIME UNAVAILABLE");
    UnicodeSPrint (SetupMode, SetupModeSize, L"RUNTIME UNAVAILABLE");
  } else {
    Value = 0;
    DataSize = sizeof (Value);
    Status = gRT->GetVariable (
                    L"SecureBoot",
                    &gEfiGlobalVariableGuid,
                    NULL,
                    &DataSize,
                    &Value
                    );
    if (Status == EFI_NOT_FOUND) {
      UnicodeSPrint (SecureBoot, SecureBootSize, L"NOT PRESENT");
    } else if (EFI_ERROR (Status)) {
      UnicodeSPrint (SecureBoot, SecureBootSize, L"READ ERROR");
    } else if (DataSize != sizeof (Value) || Value > 1) {
      UnicodeSPrint (SecureBoot, SecureBootSize, L"INVALID DATA");
    } else if (Value != 0) {
      UnicodeSPrint (SecureBoot, SecureBootSize, L"ENABLED");
    } else {
      UnicodeSPrint (SecureBoot, SecureBootSize, L"DISABLED");
    }

    Value = 0;
    DataSize = sizeof (Value);
    Status = gRT->GetVariable (
                    L"SetupMode",
                    &gEfiGlobalVariableGuid,
                    NULL,
                    &DataSize,
                    &Value
                    );
    if (Status == EFI_NOT_FOUND) {
      UnicodeSPrint (SetupMode, SetupModeSize, L"NOT PRESENT");
    } else if (EFI_ERROR (Status)) {
      UnicodeSPrint (SetupMode, SetupModeSize, L"READ ERROR");
    } else if (DataSize != sizeof (Value) || Value > 1) {
      UnicodeSPrint (SetupMode, SetupModeSize, L"INVALID DATA");
    } else if (Value != 0) {
      UnicodeSPrint (SetupMode, SetupModeSize, L"SETUP");
    } else {
      UnicodeSPrint (SetupMode, SetupModeSize, L"USER");
    }
  }

  Tcg2Protocol = NULL;
  if (gBS == NULL || gBS->LocateProtocol == NULL) {
    UnicodeSPrint (Tpm2, Tpm2Size, L"BOOT SERVICES UNAVAILABLE");
    return;
  }

  Status = gBS->LocateProtocol (
                  &gEfiTcg2ProtocolGuid,
                  NULL,
                  &Tcg2Protocol
                  );
  if (!EFI_ERROR (Status) && Tcg2Protocol != NULL) {
    UnicodeSPrint (Tpm2, Tpm2Size, L"PRESENT");
  } else if (Status == EFI_NOT_FOUND) {
    UnicodeSPrint (Tpm2, Tpm2Size, L"NOT DETECTED");
  } else {
    UnicodeSPrint (Tpm2, Tpm2Size, L"QUERY ERROR");
  }
}

/**
  Return whether the full diagnostic dashboard fits without overlapping panels.
**/
STATIC
BOOLEAN
PostDisplaySupportsDashboard (
  IN INT32  Columns,
  IN INT32  Rows
  )
{
  return (BOOLEAN)(
           (Columns >= WS_UI_DASHBOARD_MIN_COLUMNS) &&
           (Rows >= WS_UI_DASHBOARD_MIN_ROWS)
           );
}

/**
  Select a centered firmware-sized viewport and cache its bounds.
**/
STATIC
VOID
PostDisplayInitPage (
  VOID
  )
{
  UINTN Columns;
  UINTN Rows;

  Columns = WS_UI_PAGE_COLUMNS;
  Rows    = WS_UI_PAGE_ROWS;
  (VOID)UiRendererGetSize (&Columns, &Rows);

  if (Columns == 0) {
    Columns = WS_UI_PAGE_COLUMNS;
  }
  if (Rows == 0) {
    Rows = WS_UI_PAGE_ROWS;
  }
  if (Columns > MAX_INT32) {
    Columns = MAX_INT32;
  }
  if (Rows > MAX_INT32) {
    Rows = MAX_INT32;
  }

  UiRendererSetSize ((INT32)Columns, (INT32)Rows);
  mScreenCols = UiRendererColumns ();
  mScreenRows = UiRendererRows ();
  mDashboardMode = PostDisplaySupportsDashboard (mScreenCols, mScreenRows);

  mFrameLeft     = (mScreenCols >= 64) ? 1 : 0;
  mFrameRight    = mScreenCols - 2;
  mFrameTop      = (mScreenRows >= 22) ? 4 : 2;
  mFrameBottom   = mScreenRows - 4;
  mStageFirstRow = mFrameTop + 3;

  if (mFrameRight <= mFrameLeft) {
    mFrameRight = mScreenCols - 1;
  }
  if (mFrameBottom <= mFrameTop) {
    mFrameBottom = mScreenRows - 1;
  }
}

STATIC
VOID
PostDisplayWriteAt (
  IN INT32       Row,
  IN INT32       Column,
  IN CONST CHAR16 *Text,
  IN UINTN       Attribute
  )
{
  UINTN  Index;
  UINTN  Limit;
  CHAR16 Buffer[256];

  if (Text == NULL || Row < 0 || Row >= mScreenRows ||
      Column < 0 || Column >= mScreenCols ||
      !UiRenderSetCursor (Column, Row)) {
    return;
  }

  Limit = (UINTN)(mScreenCols - Column);
  if (Limit > 0) {
    Limit--;
  }
  if (Limit >= ARRAY_SIZE (Buffer)) {
    Limit = ARRAY_SIZE (Buffer) - 1;
  }

  UiRenderColor (Attribute);
  for (Index = 0; Text[Index] != L'\0' && Index < Limit; Index++) {
    Buffer[Index] = Text[Index];
  }
  Buffer[Index] = L'\0';
  UiRenderWriteString (Buffer);
  UiRenderResetColor ();
}

STATIC
VOID
PostDisplayDelay (
  IN UINTN DelayUs
  )
{
  if ((gBS != NULL) && (gBS->Stall != NULL)) {
    gBS->Stall (DelayUs);
    if (mPostLive && (DelayUs <= MAX_UINT64 - mPostAnimationDelayUs)) {
      mPostAnimationDelayUs += DelayUs;
    } else if (mPostLive) {
      mPostAnimationDelayUs = MAX_UINT64;
    }
  }
}

STATIC
VOID
PostDisplayWriteScanline (
  IN INT32         Row,
  IN INT32         Column,
  IN CONST CHAR16  *Text,
  IN UINTN         Attribute
  )
{
  UINTN  Index;
  CHAR16 Character[2];

  if (Text == NULL || Row < 0 || Row >= mScreenRows ||
      Column < 0 || Column >= mScreenCols) {
    return;
  }

  Character[1] = L'\0';
  UiRenderColor (Attribute);
  for (Index = 0;
       Text[Index] != L'\0' && Column + (INT32)Index < mScreenCols;
       Index++) {
    Character[0] = Text[Index];
    if (UiRenderSetCursor (Column + (INT32)Index, Row)) {
      UiRenderWriteString (Character);
      PostDisplayDelay (WS_UI_SCANLINE_CHAR_DELAY_US);
    }
  }
  UiRenderResetColor ();
}

STATIC
VOID
PostDisplayAnimateProgressBar (
  IN INT32   Row,
  IN INT32   Column,
  IN UINTN   CellCount,
  IN UINTN   PreviousFill,
  IN UINTN   TargetFill,
  IN UINTN   Attribute,
  IN BOOLEAN Initialize
  )
{
  UINTN  Cell;
  CHAR16 Track[WS_UI_MEMORY_TOTAL_BAR_CELLS + 3];
  CHAR16 Glyph[2];

  if ((CellCount == 0) ||
      (CellCount > WS_UI_MEMORY_TOTAL_BAR_CELLS) ||
      (TargetFill > CellCount) || (Row < 0) || (Row >= mScreenRows)) {
    return;
  }

  if (Initialize) {
    Track[0] = L'[';
    for (Cell = 0; Cell < CellCount; Cell++) {
      Track[Cell + 1] = L'.';
    }

    Track[CellCount + 1] = L']';
    Track[CellCount + 2] = L'\0';
    PostDisplayWriteField (
      Row,
      Column,
      (INT32)CellCount + 2,
      Track,
      WS_COLOR_DIM
      );
    PreviousFill = 0;
  }

  Glyph[1] = L'\0';
  if (TargetFill < PreviousFill) {
    Glyph[0] = L'.';
    for (Cell = PreviousFill; Cell > TargetFill; Cell--) {
      PostDisplayWriteAt (
        Row,
        Column + (INT32)Cell,
        Glyph,
        WS_COLOR_DIM
        );
      PostDisplayDelay (WS_UI_MEMORY_STRESS_FRAME_DELAY_US);
    }
  } else {
    Glyph[0] = L'#';
    for (Cell = PreviousFill; Cell < TargetFill; Cell++) {
      PostDisplayWriteAt (
        Row,
        Column + (INT32)Cell + 1,
        Glyph,
        Attribute
        );
      PostDisplayDelay (WS_UI_MEMORY_STRESS_FRAME_DELAY_US);
    }
  }
}

STATIC
VOID
PostDisplayDrawMemoryStressProgress (
  IN CONST CHAR16  *Value
  )
{
  CONST CHAR16  *PatternText;
  CONST CHAR16  *PassSeparator;
  CONST CHAR16  *PercentText;
  CONST CHAR16  *PercentDigits;
  UINTN         Pattern;
  UINTN         PassCount;
  UINTN         Percent;
  UINTN         OverallPercent;
  UINTN         PhaseFill;
  UINTN         OverallFill;
  BOOLEAN       Verify;
  BOOLEAN       NewPhase;
  BOOLEAN       ResetOverall;
  CHAR16        Line[64];

  if ((Value == NULL) || (mScreenRows <= 39)) {
    return;
  }

  PatternText = StrStr (Value, L"Pattern ");
  PassSeparator = (PatternText != NULL)
                    ? StrStr (PatternText, L"/")
                    : NULL;
  PercentText = StrStr (Value, L"%");
  if ((PatternText == NULL) || (PassSeparator == NULL) ||
      (PercentText == NULL)) {
    return;
  }

  PercentDigits = PercentText;
  while ((PercentDigits > Value) &&
         (PercentDigits[-1] >= L'0') &&
         (PercentDigits[-1] <= L'9')) {
    PercentDigits--;
  }

  if (PercentDigits == PercentText) {
    return;
  }

  Pattern = StrDecimalToUintn (PatternText + StrLen (L"Pattern "));
  PassCount = StrDecimalToUintn (PassSeparator + 1);
  Percent = StrDecimalToUintn (PercentDigits);
  Verify = (BOOLEAN)(StrStr (Value, L"VERIFY") != NULL);
  if ((Pattern == 0) || (PassCount == 0) || (Pattern > PassCount) ||
      (Percent > 100) || (PassCount > MAX_UINTN / 200)) {
    return;
  }

  NewPhase = (BOOLEAN)(
               !mMemoryStressProgressInitialized ||
               (Pattern != mMemoryStressPattern) ||
               (Verify != mMemoryStressVerify)
               );
  ResetOverall = (BOOLEAN)(
                   (Pattern == 1) && !Verify && (Percent == 0) &&
                   mMemoryStressProgressInitialized
                   );
  PhaseFill = (WS_UI_MEMORY_STRESS_BAR_CELLS * Percent) / 100;
  OverallPercent = (
                     (((Pattern - 1) * 2 + (Verify ? 1 : 0)) * 100) +
                     Percent
                     ) / (PassCount * 2);
  OverallFill = (WS_UI_MEMORY_TOTAL_BAR_CELLS * OverallPercent) / 100;
  if (!mMemoryStressProgressInitialized) {
    mMemoryStressAnimationDelayStartUs = mPostAnimationDelayUs;
  }

  UnicodeSPrint (
    Line,
    sizeof (Line),
    L"PASS %u/%u %s %03u%%",
    Pattern,
    PassCount,
    Verify ? L"VERIFY" : L"WRITE",
    Percent
    );
  PostDisplayWriteField (38, 3, 27, Line, WS_COLOR_ACCENT);
  UnicodeSPrint (Line, sizeof (Line), L"TOTAL TEST %03u%%", OverallPercent);
  PostDisplayWriteField (39, 3, 27, Line, WS_COLOR_CYAN);

  if (NewPhase) {
    PostDisplayAnimateProgressBar (
      38,
      32,
      WS_UI_MEMORY_STRESS_BAR_CELLS,
      mMemoryStressPhaseFill,
      PhaseFill,
      WS_COLOR_ACCENT,
      (BOOLEAN)!mMemoryStressProgressInitialized
      );
  } else if (PhaseFill != mMemoryStressPhaseFill) {
    PostDisplayAnimateProgressBar (
      38,
      32,
      WS_UI_MEMORY_STRESS_BAR_CELLS,
      mMemoryStressPhaseFill,
      PhaseFill,
      WS_COLOR_ACCENT,
      FALSE
      );
  }

  if (ResetOverall) {
    PostDisplayAnimateProgressBar (
      39,
      32,
      WS_UI_MEMORY_TOTAL_BAR_CELLS,
      mMemoryStressOverallFill,
      OverallFill,
      WS_COLOR_CYAN,
      FALSE
      );
  } else if (!mMemoryStressProgressInitialized) {
    PostDisplayAnimateProgressBar (
      39,
      32,
      WS_UI_MEMORY_TOTAL_BAR_CELLS,
      0,
      OverallFill,
      WS_COLOR_CYAN,
      TRUE
      );
  } else if (OverallFill != mMemoryStressOverallFill) {
    PostDisplayAnimateProgressBar (
      39,
      32,
      WS_UI_MEMORY_TOTAL_BAR_CELLS,
      mMemoryStressOverallFill,
      OverallFill,
      WS_COLOR_CYAN,
      FALSE
      );
  }

  if ((Pattern == PassCount) && Verify && (Percent == 100)) {
    DEBUG ((
      DEBUG_INFO,
      "[NA] POST RAM progress animation completed: phases=%u delay=%Lu us\n",
      PassCount * 2,
      mPostAnimationDelayUs - mMemoryStressAnimationDelayStartUs
      ));
  }

  mMemoryStressProgressInitialized = TRUE;
  mMemoryStressPattern = Pattern;
  mMemoryStressVerify = Verify;
  mMemoryStressPhaseFill = PhaseFill;
  mMemoryStressOverallFill = OverallFill;
}

STATIC
VOID
PostDisplayDrawAnimatedDashboardDetail (
  IN CONST CHAR16  *Label,
  IN CONST CHAR16  *Value
  )
{
  INT32   Column;
  INT32   Width;
  INT32   Row;
  CHAR16  Line[96];
  UINTN   Attribute;
  BOOLEAN  NumericFrame;
  BOOLEAN  Scanline;

  if (!mDashboardMode || Label == NULL || Value == NULL) {
    return;
  }

  NumericFrame = mPostNumericAnimationActive;
  Scanline = (BOOLEAN)!NumericFrame;
  Column = 69;
  Width = 42;
  Row = -1;
  Attribute = WS_COLOR_NORMAL;
  Line[0] = L'\0';

  if (mCurrentStage == PostStageCpu) {
    if (StrCmp (Label, L"Brand") == 0) {
      Row = 5;
      PostDisplayCopyText (Line, sizeof (Line), Value);
    } else if (StrCmp (Label, L"Family") == 0 ||
               StrCmp (Label, L"Model") == 0 ||
               StrCmp (Label, L"Stepping") == 0) {
      Row = 6;
      UnicodeSPrint (
        Line,
        sizeof (Line),
        L"Family %s  Model %s  Stepping %s",
        mCpuFamily[0] != L'\0' ? mCpuFamily : L"--",
        mCpuModel[0] != L'\0' ? mCpuModel : L"--",
        mCpuStepping[0] != L'\0' ? mCpuStepping : L"--"
        );
    } else if (StrCmp (Label, L"Logical CPUs") == 0) {
      Row = 7;
      UnicodeSPrint (Line, sizeof (Line), L"Logical processors: %s", Value);
      PostDisplayFillRow (Row, Column, Column + Width - 1, WS_COLOR_NORMAL);
      if (NumericFrame) {
        PostDisplayWriteField (Row, Column, Width, Line, WS_COLOR_NORMAL);
      } else {
        PostDisplayWriteScanline (Row, Column, Line, WS_COLOR_NORMAL);
      }
      UnicodeSPrint (Line, sizeof (Line), L"CPU: %s logical", Value);
      Column = 5;
      Width = (mScreenCols - 4) / 5 - 3;
      PostDisplayFillRow (2, Column, Column + Width - 1, WS_COLOR_NORMAL);
      if (NumericFrame) {
        PostDisplayWriteField (2, Column, Width, Line, WS_COLOR_ACCENT);
      } else {
        PostDisplayWriteScanline (2, Column, Line, WS_COLOR_ACCENT);
      }
      Column = 69;
      Width = 42;
      Row = -1;
    } else if (StrCmp (Label, L"AVX2") == 0) {
      Row = 10;
      Column = 72;
      Width = 39;
      UnicodeSPrint (
        Line,
        sizeof (Line),
        L"%s | CPU load / temperature: N/A",
        Value
        );
      Attribute = WS_COLOR_MUTED;
    }
  } else if (mCurrentStage == PostStagePlatform) {
    if (StrCmp (Label, L"CPU Cores") == 0) {
      Row = 8;
      PostDisplayCopyText (Line, sizeof (Line), Value);
      Attribute = WS_COLOR_MUTED;
    } else if (StrCmp (Label, L"CPU Speed (MHz)") == 0) {
      Row = 9;
      UnicodeSPrint (Line, sizeof (Line), L"SMBIOS speed: %s MHz", Value);
    } else if (StrCmp (Label, L"SMBIOS Memory") == 0) {
      Row = 30;
      Column = 3;
      Width = 58;
      UnicodeSPrint (Line, sizeof (Line), L"SMBIOS installed: %s", Value);
    }
  } else if (mCurrentStage == PostStageDisplay &&
             (StrCmp (Label, L"Resolution") == 0 ||
              StrCmp (Label, L"Graphics Output") == 0)) {
    Row = 5;
    UnicodeSPrint (Line, sizeof (Line), L"Framebuffer: %s", Value);
    Attribute = WS_COLOR_ACCENT;
  } else if (mCurrentStage == PostStageMemory) {
    if (StrCmp (Label, L"Memory stress") == 0) {
      Row = 37;
      Column = 3;
      Width = 58;
      UnicodeSPrint (Line, sizeof (Line), L"RAM SCRATCH TEST: RUNNING | %s", Value);
      Attribute = WS_COLOR_ACCENT;
      Scanline = FALSE;
    } else if (StrCmp (Label, L"Addressable RAM (MB)") == 0) {
      Column = 5;
      Width = (mScreenCols - 4) / 5 - 3;
      UnicodeSPrint (Line, sizeof (Line), L"RAM: %s MiB", Value);
      PostDisplayFillRow (2, Column, Column + Width - 1, WS_COLOR_NORMAL);
      PostDisplayWriteField (2, Column, Width, Line, WS_COLOR_NORMAL);
      Row = -1;
    } else if (StrCmp (Label, L"Conventional RAM (MB)") == 0) {
      Row = 22;
      Column = 3;
      Width = 58;
      UnicodeSPrint (Line, sizeof (Line), L"Conventional: %s MiB", Value);
      Attribute = WS_COLOR_BRIGHT;
    } else if (StrCmp (Label, L"Reserved / MMIO (MB)") == 0) {
      Row = 29;
      Column = 3;
      Width = 58;
      UnicodeSPrint (Line, sizeof (Line), L"Reserved / other: %s MiB", Value);
    } else if (StrCmp (Label, L"ACPI Reclaim (MB)") == 0) {
      Row = 26;
      Column = 3;
      Width = 58;
      UnicodeSPrint (Line, sizeof (Line), L"ACPI: %s MiB", Value);
    } else if (StrCmp (Label, L"ACPI NVS (MB)") == 0) {
      Row = 26;
      Column = 3;
      Width = 58;
      UnicodeSPrint (Line, sizeof (Line), L"ACPI: %s MiB", Value);
    } else if (StrCmp (Label, L"Runtime (MB)") == 0) {
      Row = 25;
      Column = 3;
      Width = 58;
      UnicodeSPrint (Line, sizeof (Line), L"Runtime services: %s MiB", Value);
    } else if (StrCmp (Label, L"Loader (MB)") == 0) {
      Row = 23;
      Column = 3;
      Width = 58;
      UnicodeSPrint (Line, sizeof (Line), L"Loader: %s MiB", Value);
    } else if (StrCmp (Label, L"Boot Services (MB)") == 0) {
      Row = 24;
      Column = 3;
      Width = 58;
      UnicodeSPrint (Line, sizeof (Line), L"Boot services: %s MiB", Value);
    }
  }

  if (Row < 0 || Line[0] == L'\0') {
    return;
  }

  if (StrLen (Line) > (UINTN)Width) {
    Line[Width] = L'\0';
  }
  PostDisplayFillRow (Row, Column, Column + Width - 1, WS_COLOR_NORMAL);
  if (Scanline) {
    PostDisplayWriteScanline (Row, Column, Line, Attribute);
  } else {
    PostDisplayWriteField (Row, Column, Width, Line, Attribute);
  }
  if ((mCurrentStage == PostStageMemory) &&
      (StrCmp (Label, L"Memory stress") == 0)) {
    PostDisplayDrawMemoryStressProgress (Value);
  }
}

STATIC
VOID
PostDisplayWriteField (
  IN INT32         Row,
  IN INT32         Column,
  IN INT32         Width,
  IN CONST CHAR16  *Text,
  IN UINTN         Attribute
  )
{
  INT32 Index;
  INT32 Limit;
  CHAR16 Buffer[256];

  if (Text == NULL || Width <= 0 || Row < 0 || Row >= mScreenRows ||
      Column < 0 || Column >= mScreenCols ||
      !UiRenderSetCursor (Column, Row)) {
    return;
  }

  Limit = mScreenCols - Column - 1;
  if (Width > Limit) {
    Width = Limit;
  }
  if (Width >= (INT32)ARRAY_SIZE (Buffer)) {
    Width = (INT32)ARRAY_SIZE (Buffer) - 1;
  }

  UiRenderColor (Attribute);
  for (Index = 0; Text[Index] != L'\0' && Index < Width; Index++) {
    Buffer[Index] = Text[Index];
  }
  Buffer[Index] = L'\0';
  UiRenderWriteString (Buffer);
  UiRenderResetColor ();
}

STATIC
VOID
PostDisplayFillRow (
  IN INT32 Row,
  IN INT32 StartColumn,
  IN INT32 EndColumn,
  IN UINTN Attribute
  )
{
  if (Row < 0 || Row >= mScreenRows || mScreenCols <= 0 ||
      EndColumn < StartColumn || StartColumn >= mScreenCols ||
      EndColumn < 0) {
    return;
  }

  if (StartColumn < 0) {
    StartColumn = 0;
  }
  if (EndColumn >= mScreenCols) {
    EndColumn = mScreenCols - 1;
  }
  if (EndColumn < StartColumn || !UiRenderSetCursor (StartColumn, Row)) {
    return;
  }

  UiRenderColor (Attribute);
  UiRenderRepeatChar (L' ', EndColumn - StartColumn + 1);
  UiRenderResetColor ();
}

STATIC
VOID
PostDisplayWriteRight (
  IN INT32        Row,
  IN INT32        RightColumn,
  IN CONST CHAR16 *Text,
  IN UINTN        Attribute
  )
{
  INT32 Length;
  INT32 Column;

  if (Text == NULL || Row < 0 || Row >= mScreenRows ||
      RightColumn < 0 || RightColumn >= mScreenCols) {
    return;
  }

  Length = UiRenderStrLen (Text);
  Column = RightColumn - Length + 1;
  if (Column < 0) {
    Column = 0;
  }
  PostDisplayWriteAt (Row, Column, Text, Attribute);
}

STATIC
VOID
PostDisplayCopyText (
  OUT CHAR16       *Destination,
  IN UINTN         DestinationSize,
  IN CONST CHAR16  *Source
  )
{
  UINTN Index;
  UINTN Capacity;

  if (Destination == NULL || DestinationSize < sizeof (CHAR16)) {
    return;
  }

  Capacity = DestinationSize / sizeof (CHAR16) - 1;
  for (Index = 0; Index < Capacity && Source != NULL && Source[Index] != L'\0'; Index++) {
    Destination[Index] = Source[Index];
  }
  Destination[Index] = L'\0';
}

STATIC
VOID
PostDisplayDrawFrame (
  IN INT32 Left,
  IN INT32 Top,
  IN INT32 Right,
  IN INT32 Bottom,
  IN UINTN Attribute
  )
{
  (VOID)UiRendererDrawOutline (Left, Top, Right, Bottom, Attribute);
}

STATIC
VOID
PostDisplayDrawRule (
  IN INT32 Row
  )
{
  if (Row < 0 || Row >= mScreenRows) {
    return;
  }

  UiRenderColor (WS_COLOR_DIM);
  UiRenderDrawHLine (
    Row,
    mFrameLeft + 1,
    mFrameRight,
    L' ',
    L' ',
    L' '
    );
  UiRenderResetColor ();
}

STATIC
INT32
PostDisplayGetGroup (
  IN WS_POST_STAGE Stage
  )
{
  switch (Stage) {
    case PostStageCpu:
      return UiGroupCpu;
    case PostStageMemory:
      return UiGroupMemory;
    case PostStageFirmware:
    case PostStagePlatform:
      return UiGroupMotherboard;
    case PostStageStorage:
      return UiGroupStorage;
    case PostStageDisplay:
      return UiGroupGraphics;
    case PostStagePci:
    case PostStageInput:
    case PostStageUsb:
    case PostStageNetwork:
      return UiGroupPeripherals;
    case PostStageBoot:
      return UiGroupBootDevices;
    default:
      return -1;
  }
}

STATIC
UINTN
PostDisplayGroupStageCount (
  IN WS_UI_POST_GROUP Group
  )
{
  switch (Group) {
    case UiGroupCpu:
    case UiGroupMemory:
    case UiGroupStorage:
    case UiGroupGraphics:
    case UiGroupBootDevices:
      return 1;
    case UiGroupMotherboard:
      return 2;
    case UiGroupPeripherals:
      return 4;
    case UiGroupSecurity:
    default:
      return 0;
  }
}

STATIC
WS_POST_RESULT
PostDisplayCombineGroupResult (
  IN WS_POST_RESULT Current,
  IN WS_POST_RESULT New
  )
{
  if (New == PostResultError || Current == PostResultError) {
    return PostResultError;
  }
  if (New == PostResultWarning || Current == PostResultWarning) {
    return PostResultWarning;
  }

  // An optional device being absent does not negate a working peer device.
  if (New == PostResultPass || Current == PostResultPass) {
    return PostResultPass;
  }
  if (New == PostResultUnavailable || Current == PostResultUnavailable) {
    return PostResultUnavailable;
  }
  if (New == PostResultSkipped || Current == PostResultSkipped) {
    return PostResultSkipped;
  }
  return PostResultNotPerformed;
}

STATIC
WS_POST_RESULT
PostDisplayGetGroupResult (
  IN WS_UI_POST_GROUP Group,
  IN BOOLEAN          FromLiveState,
  IN CONST WS_POST_MANAGER_CONTEXT *Context OPTIONAL
  )
{
  UINTN          Index;
  UINTN          Found;
  UINTN          Expected;
  WS_POST_STAGE  Stage;
  WS_POST_RESULT Result;
  WS_POST_RESULT StageResult;

  Expected = PostDisplayGroupStageCount (Group);
  if (Expected == 0) {
    return PostResultUnavailable;
  }

  Found  = 0;
  Result = PostResultNotPerformed;
  for (Index = 0; Index < PostStageCount; Index++) {
    Stage = (WS_POST_STAGE)Index;
    if (PostDisplayGetGroup (Stage) != (INT32)Group) {
      continue;
    }

    if (FromLiveState) {
      if (!mStageKnown[Index]) {
        continue;
      }
      StageResult = mStageResults[Index];
    } else {
      UINTN RecordIndex;
      BOOLEAN RecordFound;

      RecordFound = FALSE;
      StageResult = PostResultNotPerformed;
      if (Context != NULL) {
        for (RecordIndex = 0; RecordIndex < Context->StageCount; RecordIndex++) {
          if (Context->Stages[RecordIndex].Stage == Stage) {
            StageResult = Context->Stages[RecordIndex].Result;
            RecordFound = TRUE;
            break;
          }
        }
      }
      if (!RecordFound) {
        continue;
      }
    }

    Result = (Found == 0)
               ? StageResult
               : PostDisplayCombineGroupResult (Result, StageResult);
    Found++;
  }

  if (Found == 0) {
    return PostResultNotPerformed;
  }
  if (Found < Expected && Result != PostResultError && Result != PostResultWarning) {
    return PostResultNotPerformed;
  }
  return Result;
}

STATIC
VOID
PostDisplayDrawStageRow (
  IN INT32          Row,
  IN WS_UI_POST_GROUP Group,
  IN WS_POST_RESULT Result
  )
{
  CONST CHAR16 *Status;
  INT32        LabelColumn;
  INT32        StatusColumn;
  INT32        DotStart;
  INT32        DotCount;

  if (Row < 0 || Row >= mScreenRows ||
      (INT32)Group < 0 || Group >= WS_UI_POST_GROUP_COUNT) {
    return;
  }

  PostDisplayFillRow (Row, mFrameLeft + 1, mFrameRight - 1, WS_COLOR_NORMAL);
  LabelColumn  = mFrameLeft + 2;
  StatusColumn = mFrameRight - 7;
  if (StatusColumn < LabelColumn + 20) {
    StatusColumn = mScreenCols - 8;
  }

  PostDisplayWriteAt (Row, LabelColumn, mGroupNames[Group], WS_COLOR_NORMAL);
  DotStart = LabelColumn + UiRenderStrLen (mGroupNames[Group]) + 1;
  DotCount = StatusColumn - DotStart - 2;
  if (DotCount > 0 && UiRenderSetCursor (DotStart, Row)) {
    UiRenderColor (WS_COLOR_DIM);
    UiRenderRepeatChar (L'.', DotCount);
    UiRenderResetColor ();
  }

  switch (Result) {
    case PostResultPass:
      Status = L"OK";
      break;
    case PostResultWarning:
      Status = L"WARN";
      break;
    case PostResultError:
      Status = L"FAIL";
      break;
    case PostResultSkipped:
      Status = L"SKIP";
      break;
    case PostResultUnavailable:
      Status = L"N/A";
      break;
    default:
      Status = L"...";
      break;
  }
  PostDisplayWriteAt (Row, StatusColumn, Status, PostDisplayResultColor (Result));
}

STATIC
VOID
PostDisplayDrawLiveStatus (
  IN INT32   StatusRow,
  IN BOOLEAN UpdateProgress
  )
{
  STATIC CONST CHAR16 ActivityFrames[] = L"|/-\\";
  UINTN Completed;
  UINTN Index;
  UINT8 Percent;
  INT32 ProgressColumn;
  INT32 ProgressWidth;
  CHAR16 Line[WS_UI_MAX_TEXT];

  if (mCurrentStage >= 0 && mCurrentStage < PostStageCount) {
    PostDisplayFillRow (
      StatusRow + 1,
      mFrameLeft + 1,
      mFrameRight - 1,
      WS_COLOR_NORMAL
      );
    if (mStageCompleted[mCurrentStage]) {
      UnicodeSPrint (
        Line,
        sizeof (Line),
        L"%s  %s",
        PostDisplayResultLabel (mStageResults[mCurrentStage]),
        PostGetStageName ((WS_POST_STAGE)mCurrentStage)
        );
      PostDisplayWriteAt (
        StatusRow + 1,
        mFrameLeft + 2,
        Line,
        PostDisplayResultColor (mStageResults[mCurrentStage])
        );
    } else {
      UnicodeSPrint (
        Line,
        sizeof (Line),
        L"CHECK %c %s",
        ActivityFrames[mActivityFrame % (ARRAY_SIZE (ActivityFrames) - 1)],
        PostGetStageName ((WS_POST_STAGE)mCurrentStage)
        );
      PostDisplayWriteAt (
        StatusRow + 1,
        mFrameLeft + 2,
        Line,
        WS_COLOR_ACCENT
        );
    }
  }

  PostDisplayFillRow (
    StatusRow + 2,
    mFrameLeft + 1,
    mFrameRight - 1,
    WS_COLOR_NORMAL
    );
  if (mCurrentDetailLabel[0] != L'\0' || mCurrentDetailValue[0] != L'\0') {
    UnicodeSPrint (
      Line,
      sizeof (Line),
      L"%-18s %s",
      mCurrentDetailLabel,
      mCurrentDetailValue
      );
    PostDisplayWriteAt (StatusRow + 2, mFrameLeft + 2, Line, WS_COLOR_NORMAL);
  } else {
    PostDisplayWriteAt (
      StatusRow + 2,
      mFrameLeft + 2,
      L"Waiting for hardware check result",
      WS_COLOR_MUTED
      );
  }

  if (UpdateProgress) {
    Completed = 0;
    for (Index = 0; Index < PostStageCount; Index++) {
      if (mStageCompleted[Index]) {
        Completed++;
      }
    }
    Percent = (UINT8)((Completed * 100) / PostStageCount);
    ProgressColumn = mFrameLeft + 2;
    ProgressWidth = mFrameRight - ProgressColumn - 1;
    if (ProgressWidth >= 8 && StatusRow + 3 < mFrameBottom) {
      PostDisplayFillRow (
        StatusRow + 3,
        mFrameLeft + 1,
        mFrameRight - 1,
        WS_COLOR_NORMAL
        );
      UiRenderSetCursor (ProgressColumn, StatusRow + 3);
      UiRenderColor (WS_COLOR_NORMAL);
      UiRenderPrintf (L"STAGES %02u/%02u ", Completed, PostStageCount);
      ProgressColumn = mFrameLeft + 16;
      ProgressWidth = mFrameRight - ProgressColumn - 1;
      UiRenderDrawProgressBar (StatusRow + 3, ProgressColumn, ProgressWidth, Percent);
      UiRenderResetColor ();
    }
  }
}

STATIC
VOID
PostDisplayRefreshLive (
  VOID
  )
{
  INT32 Group;
  INT32 Row;

  if (!mPostLive) {
    return;
  }
  if (mDashboardMode) {
    PostDisplayRefreshDashboard ();
    return;
  }

  if (mCurrentStage >= 0 && mCurrentStage < PostStageCount) {
    Group = PostDisplayGetGroup ((WS_POST_STAGE)mCurrentStage);
    if (Group >= 0 && Group < WS_UI_POST_GROUP_COUNT) {
      Row = mStageFirstRow + Group;
      PostDisplayDrawStageRow (
        Row,
        (WS_UI_POST_GROUP)Group,
        PostDisplayGetGroupResult ((WS_UI_POST_GROUP)Group, TRUE, NULL)
        );
    }
  }

  PostDisplayDrawLiveStatus (mFrameTop + 12, TRUE);
}

STATIC
VOID
PostDisplayDrawPostPage (
  IN BOOLEAN                     Final,
  IN CONST WS_POST_MANAGER_CONTEXT *Context OPTIONAL
  )
{
  UINTN          Group;
  INT32          Row;
  INT32          StatusRow;
  WS_POST_RESULT Result;
  CHAR16         Header[WS_UI_MAX_TEXT];
  CHAR16         Version[16];

  PostDisplayInitPage ();
  mPostLive = !Final;
  UiRenderResetColor ();
  (VOID)UiRenderClearScreen ();

  if (mDashboardMode) {
    PostDisplayDrawDashboard (Final, Context);
    return;
  }

  if (mScreenCols < 54 || mScreenRows < 22) {
    PostDisplayWriteAt (0, 0, L"NA.FIRMWARE POST", WS_COLOR_BRIGHT);
    for (Group = 0; Group < WS_UI_POST_GROUP_COUNT; Group++) {
      Result = PostDisplayGetGroupResult (
                 (WS_UI_POST_GROUP)Group,
                 !Final,
                 Context
                 );
      PostDisplayWriteAt (
        (INT32)Group + 2,
        1,
        mGroupNames[Group],
        WS_COLOR_NORMAL
        );
      PostDisplayWriteAt (
        (INT32)Group + 2,
        20,
        (Result == PostResultPass) ? L"OK" :
        (Result == PostResultUnavailable) ? L"N/A" :
        (Result == PostResultError) ? L"FAIL" : L"...",
        PostDisplayResultColor (Result)
        );
    }
    return;
  }

  mFrameTop      = 4;
  mFrameBottom   = 20;
  mFrameLeft     = 1;
  mFrameRight    = mScreenCols - 2;
  mStageFirstRow = mFrameTop + 3;

  PostDisplayWriteAt (1, 2, L"POST", WS_COLOR_BRIGHT);
  PostDisplayDrawFrame (
    mFrameLeft,
    mFrameTop,
    mFrameRight,
    mFrameBottom,
    WS_COLOR_DIM
    );

  PostDisplayWriteAt (
    mFrameTop + 1,
    mFrameLeft + 2,
    L"NORTH ASSEMBLY",
    WS_COLOR_BRIGHT
    );
  PostDisplayGetVersion (Version, sizeof (Version));
  UnicodeSPrint (
    Header,
    sizeof (Header),
    L"NA.FIRMWARE POST v%s",
    Version
    );
  PostDisplayWriteRight (
    mFrameTop + 1,
    mFrameRight - 1,
    Header,
    WS_COLOR_BRIGHT
    );

  PostDisplayDrawRule (mFrameTop + 2);

  for (Group = 0; Group < WS_UI_POST_GROUP_COUNT; Group++) {
    Row = mStageFirstRow + (INT32)Group;
    Result = PostDisplayGetGroupResult (
               (WS_UI_POST_GROUP)Group,
               !Final,
               Context
               );
    PostDisplayDrawStageRow (Row, (WS_UI_POST_GROUP)Group, Result);
  }

  StatusRow = mFrameTop + 12;
  PostDisplayDrawRule (StatusRow);
  if (Final) {
    PostDisplayWriteAt (
      StatusRow + 1,
      mFrameLeft + 2,
      (Context != NULL && Context->OverallResult == PostResultPass)
        ? L"SYSTEM READY  //  POST COMPLETE"
        : L"SYSTEM CHECK REQUIRED  //  POST COMPLETE",
      (Context != NULL) ? PostDisplayResultColor (Context->OverallResult) : WS_COLOR_BRIGHT
      );
    PostDisplayWriteAt (
      StatusRow + 2,
      mFrameLeft + 2,
      L"Returning to the UEFI boot manager...",
      WS_COLOR_ACCENT
      );
  } else {
    PostDisplayDrawLiveStatus (StatusRow, TRUE);
  }
}

typedef struct {
  EFI_STATUS Status;
  UINTN      DescriptorCount;
  UINTN      ShownCount;
  EFI_MEMORY_TYPE Types[96];
  UINT8     MapTypeMasks[WS_UI_MEMORY_MAP_WIDTH];
  UINT64     Pages[96];
  EFI_PHYSICAL_ADDRESS Starts[96];
  UINT64     Attributes[96];
  UINT64     MaxPhysicalAddress;
  UINT64     ConventionalPages;
  UINT64     LoaderPages;
  UINT64     BootServicesPages;
  UINT64     RuntimeServicesPages;
  UINT64     AcpiPages;
  UINT64     MmioPages;
  UINT64     PersistentPages;
  UINT64     ReservedPages;
} WS_UI_MEMORY_SNAPSHOT;
STATIC WS_UI_MEMORY_SNAPSHOT mDashboardMemorySnapshot;

STATIC
UINT8
PostDisplayGetMemoryMapCategory (
  IN EFI_MEMORY_TYPE Type
  )
{
  switch (Type) {
    case EfiConventionalMemory:
      return WS_UI_MAP_CONVENTIONAL;
    case EfiBootServicesCode:
    case EfiBootServicesData:
      return WS_UI_MAP_BOOT_SERVICES;
    case EfiLoaderCode:
    case EfiLoaderData:
      return WS_UI_MAP_LOADER;
    case EfiRuntimeServicesCode:
    case EfiRuntimeServicesData:
      return WS_UI_MAP_RUNTIME;
    case EfiACPIReclaimMemory:
    case EfiACPIMemoryNVS:
      return WS_UI_MAP_ACPI;
    case EfiMemoryMappedIO:
    case EfiMemoryMappedIOPortSpace:
      return WS_UI_MAP_MMIO;
    case EfiPersistentMemory:
      return WS_UI_MAP_PERSISTENT;
    default:
      return WS_UI_MAP_OTHER;
  }
}

STATIC
UINTN
PostDisplayScaleAddressToCell (
  IN UINT64 Address,
  IN UINT64 RangeEnd,
  IN UINTN  CellCount
  )
{
  UINT64  Remainder;
  UINT64  DistanceToWrap;
  UINTN   Cell;
  UINTN   Index;

  Remainder = 0;
  Cell      = 0;
  DistanceToWrap = RangeEnd - Address;
  for (Index = 0; Index < CellCount; Index++) {
    if (Remainder >= DistanceToWrap) {
      Remainder -= DistanceToWrap;
      Cell++;
    } else {
      Remainder += Address;
    }
  }

  if (Cell >= CellCount) {
    Cell = CellCount - 1;
  }

  return Cell;
}

STATIC
UINTN
PostDisplayMapAddressToCell (
  IN UINT64 Address,
  IN UINT64 AddressSpaceEnd
  )
{
  if (AddressSpaceEnd <= WS_UI_MEMORY_MAP_LOW_END) {
    return PostDisplayScaleAddressToCell (
             Address,
             AddressSpaceEnd,
             WS_UI_MEMORY_MAP_WIDTH
             );
  }

  if (Address < WS_UI_MEMORY_MAP_LOW_END) {
    return PostDisplayScaleAddressToCell (
             Address,
             WS_UI_MEMORY_MAP_LOW_END,
             WS_UI_MEMORY_MAP_LOW_CELLS
             );
  }

  return WS_UI_MEMORY_MAP_LOW_CELLS +
         PostDisplayScaleAddressToCell (
           Address - WS_UI_MEMORY_MAP_LOW_END,
           AddressSpaceEnd - WS_UI_MEMORY_MAP_LOW_END,
           WS_UI_MEMORY_MAP_HIGH_CELLS
           );
}

STATIC
EFI_STATUS
PostDisplayMapRangeToCells (
  IN  UINT64 AddressStart,
  IN  UINT64 AddressEnd,
  IN  UINT64 AddressSpaceEnd,
  OUT UINTN  *FirstCell,
  OUT UINTN  *LastCell
  )
{
  if ((FirstCell == NULL) || (LastCell == NULL)) {
    return EFI_INVALID_PARAMETER;
  }

  *FirstCell = 0;
  *LastCell  = 0;
  if ((AddressSpaceEnd == 0) ||
      (AddressStart >= AddressEnd) ||
      (AddressEnd > AddressSpaceEnd))
  {
    return EFI_INVALID_PARAMETER;
  }

  *FirstCell = PostDisplayMapAddressToCell (AddressStart, AddressSpaceEnd);
  *LastCell  = PostDisplayMapAddressToCell (AddressEnd - 1, AddressSpaceEnd);
  return EFI_SUCCESS;
}

STATIC
UINT64
PostDisplayGetMemoryMapCellBytes (
  IN UINT64 AddressSpaceEnd,
  IN UINTN  CellCount
  )
{
  UINT64 BytesPerCell;

  if ((AddressSpaceEnd == 0) || (CellCount == 0)) {
    return 0;
  }

  BytesPerCell = AddressSpaceEnd / CellCount;
  if ((AddressSpaceEnd % CellCount) != 0) {
    BytesPerCell++;
  }

  return (BytesPerCell != 0) ? BytesPerCell : 1;
}

STATIC
EFI_STATUS
PostDisplayGetMemorySnapshot (
  OUT WS_UI_MEMORY_SNAPSHOT *Snapshot
  )
{
  EFI_STATUS            Status;
  EFI_MEMORY_DESCRIPTOR *Map;
  UINTN                 MapSize;
  UINTN                 MapCapacity;
  UINTN                 MapKey;
  UINTN                 DescriptorSize;
  UINT32                DescriptorVersion;
  UINTN                 Attempt;
  UINTN                 Index;
  UINTN                 FirstCell;
  UINTN                 LastCell;
  UINTN                 Cell;
  UINT64                RegionBytes;
  UINT64                RegionEnd;
  UINT8                 Category;
  BOOLEAN               MapReady;

  if (Snapshot == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (gBS == NULL || gBS->GetMemoryMap == NULL ||
      gBS->AllocatePool == NULL || gBS->FreePool == NULL) {
    ZeroMem (Snapshot, sizeof (*Snapshot));
    Snapshot->Status = EFI_UNSUPPORTED;
    return EFI_UNSUPPORTED;
  }

  ZeroMem (Snapshot, sizeof (*Snapshot));
  Map            = NULL;
  MapCapacity    = 0;
  MapSize        = 0;
  DescriptorSize = 0;
  DescriptorVersion = 0;
  Status         = EFI_BUFFER_TOO_SMALL;
  MapReady       = FALSE;

  for (Attempt = 0; Attempt < 3; Attempt++) {
    MapSize = MapCapacity;
    Status = gBS->GetMemoryMap (
                    &MapSize,
                    Map,
                    &MapKey,
                    &DescriptorSize,
                    &DescriptorVersion
                    );
    if (Status != EFI_BUFFER_TOO_SMALL) {
      MapReady = !EFI_ERROR (Status);
      break;
    }

    if (DescriptorSize == 0 ||
        DescriptorSize > (MAX_UINTN - MapSize) / 2) {
      Status = EFI_OUT_OF_RESOURCES;
      break;
    }

    if (Map != NULL) {
      gBS->FreePool (Map);
      Map = NULL;
    }

    MapCapacity = MapSize + (2 * DescriptorSize);
    Status = gBS->AllocatePool (
                    EfiBootServicesData,
                    MapCapacity,
                    (VOID **)&Map
                    );
    if (EFI_ERROR (Status)) {
      break;
    }
  }

  if (!MapReady && !EFI_ERROR (Status)) {
    Status = EFI_BUFFER_TOO_SMALL;
  }
  if (!EFI_ERROR (Status) &&
      (Map == NULL || MapSize == 0 ||
       DescriptorVersion != EFI_MEMORY_DESCRIPTOR_VERSION ||
       DescriptorSize < sizeof (EFI_MEMORY_DESCRIPTOR) ||
       (MapSize % DescriptorSize) != 0)) {
    Status = EFI_COMPROMISED_DATA;
  }

  if (!EFI_ERROR (Status)) {
    for (Index = 0; Index < MapSize / DescriptorSize; Index++) {
      EFI_MEMORY_DESCRIPTOR *Descriptor;

      Descriptor = (EFI_MEMORY_DESCRIPTOR *)
                   ((UINT8 *)Map + (Index * DescriptorSize));
      if ((Descriptor->PhysicalStart & (EFI_PAGE_SIZE - 1)) != 0 ||
          Descriptor->NumberOfPages == 0 ||
          Descriptor->NumberOfPages >
            (MAX_UINT64 - Descriptor->PhysicalStart) / EFI_PAGE_SIZE) {
        Status = EFI_COMPROMISED_DATA;
        break;
      }

      RegionBytes = Descriptor->NumberOfPages * EFI_PAGE_SIZE;
      RegionEnd = Descriptor->PhysicalStart + RegionBytes;
      if (RegionEnd > Snapshot->MaxPhysicalAddress) {
        Snapshot->MaxPhysicalAddress = RegionEnd;
      }

      Snapshot->DescriptorCount++;
      if ((Snapshot->ShownCount < WS_UI_MEMORY_MAX_VISIBLE_DESCRIPTORS) &&
          (Snapshot->ShownCount < ARRAY_SIZE (Snapshot->Types))) {
        Snapshot->Types[Snapshot->ShownCount] = Descriptor->Type;
        Snapshot->Pages[Snapshot->ShownCount] = Descriptor->NumberOfPages;
        Snapshot->Starts[Snapshot->ShownCount] = Descriptor->PhysicalStart;
        Snapshot->Attributes[Snapshot->ShownCount] = Descriptor->Attribute;
        Snapshot->ShownCount++;
      }

      if (Descriptor->Type == EfiConventionalMemory) {
        if (Descriptor->NumberOfPages >
            MAX_UINT64 - Snapshot->ConventionalPages) {
          Status = EFI_COMPROMISED_DATA;
          break;
        }
        Snapshot->ConventionalPages += Descriptor->NumberOfPages;
      } else {
        UINT64 *TypePages;

        switch (Descriptor->Type) {
          case EfiLoaderCode:
          case EfiLoaderData:
            TypePages = &Snapshot->LoaderPages;
            break;
          case EfiBootServicesCode:
          case EfiBootServicesData:
            TypePages = &Snapshot->BootServicesPages;
            break;
          case EfiRuntimeServicesCode:
          case EfiRuntimeServicesData:
            TypePages = &Snapshot->RuntimeServicesPages;
            break;
          case EfiACPIReclaimMemory:
          case EfiACPIMemoryNVS:
            TypePages = &Snapshot->AcpiPages;
            break;
          case EfiMemoryMappedIO:
          case EfiMemoryMappedIOPortSpace:
            TypePages = &Snapshot->MmioPages;
            break;
          case EfiPersistentMemory:
            TypePages = &Snapshot->PersistentPages;
            break;
          default:
            TypePages = &Snapshot->ReservedPages;
            break;
        }

        if (Descriptor->NumberOfPages > MAX_UINT64 - *TypePages) {
          Status = EFI_COMPROMISED_DATA;
          break;
        }
        *TypePages += Descriptor->NumberOfPages;
      }
    }
  }

  if (!EFI_ERROR (Status) && Snapshot->MaxPhysicalAddress != 0) {
    for (Index = 0; Index < MapSize / DescriptorSize; Index++) {
      EFI_MEMORY_DESCRIPTOR *Descriptor;

      Descriptor = (EFI_MEMORY_DESCRIPTOR *)
                   ((UINT8 *)Map + (Index * DescriptorSize));
      RegionBytes = Descriptor->NumberOfPages * EFI_PAGE_SIZE;
      RegionEnd = Descriptor->PhysicalStart + RegionBytes;
      Status = PostDisplayMapRangeToCells (
                 Descriptor->PhysicalStart,
                 RegionEnd,
                 Snapshot->MaxPhysicalAddress,
                 &FirstCell,
                 &LastCell
                 );
      if (EFI_ERROR (Status)) {
        break;
      }

      Category = PostDisplayGetMemoryMapCategory (Descriptor->Type);
      for (Cell = FirstCell; Cell <= LastCell; Cell++) {
        Snapshot->MapTypeMasks[Cell] |= Category;
      }
    }
  }

  if (Map != NULL) {
    gBS->FreePool (Map);
  }
  Snapshot->Status = Status;
  return Status;
}

STATIC
EFI_STATUS
PostDisplayGetProtocolCount (
  IN  EFI_GUID *ProtocolGuid,
  OUT UINTN    *Count
  )
{
  EFI_STATUS Status;
  EFI_HANDLE *Handles;

  if (ProtocolGuid == NULL || Count == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (gBS == NULL || gBS->LocateHandleBuffer == NULL ||
      gBS->FreePool == NULL) {
    *Count = 0;
    return EFI_UNSUPPORTED;
  }

  *Count = 0;
  Handles = NULL;
  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  ProtocolGuid,
                  NULL,
                  Count,
                  &Handles
                  );
  if (Status == EFI_NOT_FOUND) {
    return EFI_SUCCESS;
  }
  if (EFI_ERROR (Status)) {
    if (Handles != NULL) {
      gBS->FreePool (Handles);
    }
    return Status;
  }
  if (Handles == NULL && *Count != 0) {
    *Count = 0;
    return EFI_COMPROMISED_DATA;
  }
  if (Handles != NULL) {
    gBS->FreePool (Handles);
  }
  return EFI_SUCCESS;
}

STATIC
CHAR16
PostDisplayGetMemoryTypeCode (
  IN UINT8 Type
  )
{
  switch (Type) {
    case EfiConventionalMemory:
      return L'C';
    case EfiBootServicesCode:
    case EfiBootServicesData:
      return L'B';
    case EfiLoaderCode:
    case EfiLoaderData:
      return L'L';
    case EfiRuntimeServicesCode:
    case EfiRuntimeServicesData:
      return L'R';
    case EfiACPIReclaimMemory:
    case EfiACPIMemoryNVS:
      return L'A';
    default:
      return L'X';
  }
}

STATIC
CONST CHAR16 *
PostDisplayGetMemoryTypeName (
  IN EFI_MEMORY_TYPE Type
  )
{
  switch (Type) {
    case EfiReservedMemoryType:       return L"Reserved";
    case EfiLoaderCode:               return L"Loader code";
    case EfiLoaderData:               return L"Loader data";
    case EfiBootServicesCode:         return L"Boot services code";
    case EfiBootServicesData:         return L"Boot services data";
    case EfiRuntimeServicesCode:      return L"Runtime code";
    case EfiRuntimeServicesData:      return L"Runtime data";
    case EfiConventionalMemory:       return L"Conventional";
    case EfiUnusableMemory:           return L"Unusable";
    case EfiACPIReclaimMemory:        return L"ACPI reclaim";
    case EfiACPIMemoryNVS:            return L"ACPI NVS";
    case EfiMemoryMappedIO:           return L"MMIO";
    case EfiMemoryMappedIOPortSpace:  return L"MMIO port space";
    case EfiPalCode:                  return L"PAL code";
    case EfiPersistentMemory:         return L"Persistent memory";
    case EfiUnacceptedMemoryType:     return L"Unaccepted memory";
    default:                          return L"Other / reserved";
  }
}

STATIC
VOID
PostDisplayDrawDashboardPanel (
  IN INT32        Left,
  IN INT32        Top,
  IN INT32        Right,
  IN INT32        Bottom,
  IN CONST CHAR16 *Title
  )
{
  WS_UI_ICON Icon;
  INT32      TitleColumn;

  Icon = UiIconCount;
  if (Title != NULL && (StrCmp (Title, L"UEFI MEMORY MAP") == 0 ||
      StrCmp (Title, L"UEFI MEMORY DESCRIPTOR DETAILS") == 0)) {
    Icon = UiIconMemory;
  } else if (Title != NULL && StrCmp (Title, L"CPU / CPUID") == 0) {
    Icon = UiIconProcessor;
  } else if (Title != NULL && StrCmp (Title, L"GRAPHICS / GOP") == 0) {
    Icon = UiIconGraphics;
  } else if (Title != NULL && StrCmp (Title, L"UEFI DEVICE PROTOCOLS") == 0) {
    Icon = UiIconSsd;
  } else if (Title != NULL && StrCmp (Title, L"POST CHECKLIST") == 0) {
    Icon = UiIconTests;
  } else if (Title != NULL && StrnCmp (Title, L"POST EVENT LOG", 14) == 0) {
    Icon = UiIconTests;
  } else if (Title != NULL && StrCmp (Title, L"SENSOR SOURCES / AVAILABILITY") == 0) {
    Icon = UiIconTemperature;
  } else if (Title != NULL && StrCmp (Title, L"PLATFORM SECURITY STATE (READ-ONLY)") == 0) {
    Icon = UiIconWarning;
  }

  PostDisplayDrawFrame (Left, Top, Right, Bottom, WS_COLOR_ACCENT);
  TitleColumn = Left + 2;
  if (Icon != UiIconCount) {
    (VOID)UiRendererDrawIcon (Icon, (UINTN)TitleColumn, (UINTN)Top);
    TitleColumn += 3;
  }
  if (Title != NULL) {
    PostDisplayWriteAt (Top, TitleColumn, Title, WS_COLOR_ACCENT);
  }
}

STATIC
VOID
PostDisplayDrawDashboardMetric (
  IN UINTN   Slot,
  IN WS_UI_ICON Icon,
  IN CONST CHAR16 *Text,
  IN UINTN   Attribute
  )
{
  INT32 GroupWidth;
  INT32 Column;

  GroupWidth = (mScreenCols - 4) / 5;
  Column = 2 + (INT32)Slot * GroupWidth;
  (VOID)UiRendererDrawIcon (Icon, (UINTN)Column, 2);
  PostDisplayWriteField (
    2,
    Column + 3,
    GroupWidth - 3,
    Text,
    Attribute
    );
}

STATIC
CONST CHAR16 *
PostDisplayDashboardResultLabel (
  IN WS_POST_RESULT Result
  )
{
  if (Result == PostResultUnavailable || Result == PostResultSkipped) {
    return L"PARTIAL";
  }
  return PostDisplayResultLabel (Result);
}

STATIC
VOID
PostDisplayDrawDashboardHeader (
  IN BOOLEAN                       Final,
  IN CONST WS_POST_MANAGER_CONTEXT *Context OPTIONAL
  )
{
  STATIC CONST CHAR16 ActivityFrames[] = L"|/-\\";
  EFI_STATUS Status;
  UINTN      Index;
  UINTN      Completed;
  UINTN      Warnings;
  UINTN      Errors;
  UINTN      Unavailable;
  UINTN      BlockCount;
  UINTN      UsbCount;
  UINTN      NetworkCount;
  UINTN      Width;
  UINTN      Height;
  WS_UI_ICON ResultIcon;
  CHAR16     Line[160];
  CHAR16     Version[16];
  CHAR16     Metric[48];

  Completed = 0;
  Warnings = 0;
  Errors = 0;
  Unavailable = 0;
  for (Index = 0; Index < PostStageCount; Index++) {
    if (mStageCompleted[Index]) {
      Completed++;
    }
    if (mStageKnown[Index] && mStageResults[Index] == PostResultWarning) {
      Warnings++;
    } else if (mStageKnown[Index] && mStageResults[Index] == PostResultError) {
      Errors++;
    } else if (mStageKnown[Index] &&
               (mStageResults[Index] == PostResultUnavailable ||
                mStageResults[Index] == PostResultSkipped)) {
      Unavailable++;
    }
  }

  PostDisplayFillRow (0, 0, mScreenCols - 1, WS_COLOR_NORMAL);
  PostDisplayWriteAt (
    0,
    2,
    L"NORTH ASSEMBLY / NA.FIRMWARE :: POST DIAGNOSTIC ENVIRONMENT",
    WS_COLOR_BRIGHT
    );
  PostDisplayGetVersion (Version, sizeof (Version));
  UnicodeSPrint (
    Line,
    sizeof (Line),
    L"POST v%s | UEFI READ-ONLY",
    Version
    );
  PostDisplayWriteRight (0, mScreenCols - 2, Line, WS_COLOR_ACCENT);

  PostDisplayFillRow (1, 1, mScreenCols - 2, WS_COLOR_NORMAL);
  if (Final) {
    UnicodeSPrint (
      Line,
      sizeof (Line),
      L"POST COMPLETE  |  %u/%u stages  |  result: %s",
      Completed,
      PostStageCount,
      (Context != NULL)
        ? PostDisplayDashboardResultLabel (Context->OverallResult)
        : (mDashboardResultKnown
             ? PostDisplayDashboardResultLabel (mDashboardOverallResult) : L"N/A")
      );
  } else if (mCurrentStage >= 0 && mCurrentStage < PostStageCount) {
    UnicodeSPrint (
      Line,
      sizeof (Line),
      L"POST RUNNING  |  %u/%u stages complete  |  ACTIVE: %s %c",
      Completed,
      PostStageCount,
      PostGetStageName ((WS_POST_STAGE)mCurrentStage),
      ActivityFrames[mActivityFrame % (ARRAY_SIZE (ActivityFrames) - 1)]
      );
  } else {
    UnicodeSPrint (
      Line,
      sizeof (Line),
      L"POST INITIALIZING  |  %u/%u stages complete",
      Completed,
      PostStageCount
      );
  }
  PostDisplayWriteField (
    1,
    2,
    76,
    Line,
    Final ? WS_COLOR_PASS : WS_COLOR_NORMAL
    );
  if ((mCurrentStage >= 0) &&
      (mCurrentStage < PostStageCount) &&
      (mCurrentDetailLabel[0] != L'\0')) {
    UnicodeSPrint (
      Line,
      sizeof (Line),
      L"%s: %s",
      mCurrentDetailLabel,
      mCurrentDetailValue
      );
    PostDisplayWriteField (
      1,
      81,
      mScreenCols - 85,
      Line,
      mStageCompleted[mCurrentStage] ? WS_COLOR_NORMAL : WS_COLOR_ACCENT
      );
  } else {
    UnicodeSPrint (
      Line,
      sizeof (Line),
      L"PLATFORM: %s | BIOS: %s %s",
      (mPlatformName[0] != L'\0') ? mPlatformName : L"PC",
      (mBiosVendor[0] != L'\0') ? mBiosVendor : L"N/A",
      (mBiosVersion[0] != L'\0') ? mBiosVersion : L""
      );
    PostDisplayWriteField (
      1,
      81,
      mScreenCols - 85,
      (mStageCompleted[PostStageFirmware] || mStageCompleted[PostStagePlatform])
        ? Line : L"PLATFORM / BIOS: waiting for firmware checks",
      (mStageCompleted[PostStageFirmware] || mStageCompleted[PostStagePlatform])
        ? WS_COLOR_NORMAL : WS_COLOR_MUTED
      );
  }

  PostDisplayFillRow (2, 1, mScreenCols - 2, WS_COLOR_NORMAL);
  UnicodeSPrint (
    Metric,
    sizeof (Metric),
    (mCpuLogicalCount[0] != L'\0')
      ? L"CPU: %s logical"
      : ((mCurrentStage == PostStageCpu) ? L"CPU: probing" : L"CPU: waiting"),
    (mCpuLogicalCount[0] != L'\0') ? mCpuLogicalCount : L""
    );
  PostDisplayDrawDashboardMetric (0, UiIconProcessor, Metric, WS_COLOR_ACCENT);

  if (!EFI_ERROR (mDashboardMemorySnapshot.Status) &&
      mDashboardMemorySnapshot.ConventionalPages != 0) {
    UnicodeSPrint (
      Metric,
      sizeof (Metric),
      L"FREE: %lu MiB",
      mDashboardMemorySnapshot.ConventionalPages / 256
      );
  } else if (mCurrentStage == PostStageMemory) {
    UnicodeSPrint (
      Metric,
      sizeof (Metric),
      (StrCmp (mCurrentDetailLabel, L"Addressable RAM (MB)") == 0)
        ? L"RAM: %s MiB" : L"RAM: testing",
      (StrCmp (mCurrentDetailLabel, L"Addressable RAM (MB)") == 0)
        ? mCurrentDetailValue : L""
      );
  } else {
    UnicodeSPrint (Metric, sizeof (Metric), L"RAM: waiting");
  }
  PostDisplayDrawDashboardMetric (1, UiIconMemory, Metric, WS_COLOR_NORMAL);

  if (mStageCompleted[PostStageDisplay] ||
      (mCurrentStage == PostStageDisplay)) {
    Status = UiRendererGetGopResolution (&Width, &Height);
    if (!EFI_ERROR (Status)) {
      UnicodeSPrint (Metric, sizeof (Metric), L"GOP: %ux%u", Width, Height);
    } else {
      UnicodeSPrint (Metric, sizeof (Metric), L"GOP: unavailable");
    }
  } else {
    UnicodeSPrint (Metric, sizeof (Metric), L"GOP: waiting");
  }
  PostDisplayDrawDashboardMetric (2, UiIconGraphics, Metric, WS_COLOR_NORMAL);

  if ((mCurrentStage < PostStagePci) &&
      !mStageCompleted[PostStagePci] &&
      !mStageCompleted[PostStageStorage] &&
      !mStageCompleted[PostStageUsb] &&
      !mStageCompleted[PostStageNetwork]) {
    UnicodeSPrint (Metric, sizeof (Metric), L"I/O: waiting");
  } else if (EFI_ERROR (PostDisplayGetProtocolCount (&gEfiBlockIoProtocolGuid, &BlockCount))) {
    BlockCount = 0;
    UnicodeSPrint (Metric, sizeof (Metric), L"I/O: query error");
  } else if (EFI_ERROR (PostDisplayGetProtocolCount (&gEfiUsbIoProtocolGuid, &UsbCount)) ||
             EFI_ERROR (PostDisplayGetProtocolCount (&gEfiSimpleNetworkProtocolGuid, &NetworkCount))) {
    UnicodeSPrint (Metric, sizeof (Metric), L"I/O: blk %u", BlockCount);
  } else {
    UnicodeSPrint (
      Metric,
      sizeof (Metric),
      L"I/O B%u U%u N%u",
      BlockCount,
      UsbCount,
      NetworkCount
      );
  }
  PostDisplayDrawDashboardMetric (3, UiIconSsd, Metric, WS_COLOR_NORMAL);

  if (Errors != 0 || Warnings != 0) {
    ResultIcon = (Errors != 0) ? UiIconError : UiIconWarning;
    UnicodeSPrint (Metric, sizeof (Metric), L"POST W%u E%u", Warnings, Errors);
  } else {
    ResultIcon = UiIconTests;
    if (Unavailable != 0) {
      UnicodeSPrint (
        Metric,
        sizeof (Metric),
        L"POST %u/%u | N/A %u",
        Completed,
        PostStageCount,
        Unavailable
        );
    } else {
      UnicodeSPrint (Metric, sizeof (Metric), L"POST %u/%u stages", Completed, PostStageCount);
    }
  }
  PostDisplayDrawDashboardMetric (
    4,
    ResultIcon,
    Metric,
    (Errors != 0) ? WS_COLOR_ERROR :
    (Warnings != 0) ? WS_COLOR_WARN : WS_COLOR_PASS
    );
}

STATIC
VOID
PostDisplayDrawDashboardMemoryTestStatus (
  VOID
  )
{
  CHAR16 Line[96];
  UINTN  Attribute;

  if (mScreenRows <= 37) {
    return;
  }

  if (!mStageKnown[PostStageMemory]) {
    UnicodeSPrint (Line, sizeof (Line), L"RAM SCRATCH TEST: NOT STARTED");
    Attribute = WS_COLOR_MUTED;
  } else if (!mStageCompleted[PostStageMemory]) {
    if (mCurrentDetailLabel[0] != L'\0' &&
        StrCmp (mCurrentDetailLabel, L"Memory stress") == 0 &&
        mCurrentDetailValue[0] != L'\0') {
      UnicodeSPrint (
        Line,
        sizeof (Line),
        L"RAM SCRATCH TEST: RUNNING | %s",
        mCurrentDetailValue
        );
    } else {
      UnicodeSPrint (Line, sizeof (Line), L"RAM SCRATCH TEST: RUNNING");
    }
    Attribute = WS_COLOR_ACCENT;
  } else if (mStageDurations[PostStageMemory] < 1000) {
    UnicodeSPrint (
      Line,
      sizeof (Line),
      L"RAM SCRATCH TEST: %s | %lu us",
      PostDisplayResultLabel (mStageResults[PostStageMemory]),
      mStageDurations[PostStageMemory]
      );
    Attribute = PostDisplayResultColor (mStageResults[PostStageMemory]);
  } else {
    UnicodeSPrint (
      Line,
      sizeof (Line),
      L"RAM SCRATCH TEST: %s | %lu ms",
      PostDisplayResultLabel (mStageResults[PostStageMemory]),
      mStageDurations[PostStageMemory] / 1000
      );
    Attribute = PostDisplayResultColor (mStageResults[PostStageMemory]);
  }

  PostDisplayWriteField (37, 3, 58, Line, Attribute);
}

STATIC
VOID
PostDisplayDrawDashboardMemory (
  IN CONST WS_UI_MEMORY_SNAPSHOT *Snapshot
  )
{
  STATIC CONST CHAR16 *LaneNames[] = {
    L"CONV", L"BOOT", L"LOADER", L"RUNTIME",
    L"ACPI", L"MMIO", L"PERSIST", L"OTHER"
  };
  STATIC CONST UINT8 LaneMasks[] = {
    WS_UI_MAP_CONVENTIONAL,
    WS_UI_MAP_BOOT_SERVICES,
    WS_UI_MAP_LOADER,
    WS_UI_MAP_RUNTIME,
    WS_UI_MAP_ACPI,
    WS_UI_MAP_MMIO,
    WS_UI_MAP_PERSISTENT,
    WS_UI_MAP_OTHER
  };
  STATIC CONST UINTN LaneColors[] = {
    WS_COLOR_PASS, WS_COLOR_ACCENT, WS_COLOR_MAGENTA,
    WS_COLOR_WARN, WS_COLOR_CYAN, WS_COLOR_ERROR,
    WS_COLOR_BRIGHT, WS_COLOR_MUTED
  };
  UINTN   Index;
  UINTN   Lane;
  INT32   Row;
  INT32   Column;
  CHAR16  Track[WS_UI_MEMORY_MAP_WIDTH + 3];
  CHAR16  Glyph[2];
  CHAR16  Line[96];
  UINT64  BytesPerCell;
  UINT64  LowCellBytes;
  UINT64  HighCellBytes;
  UINT64  CellUnit;
  UINT64  MiB;
  UINT64  GiB;
  UINT64  ConventionalMb;
  UINT64  RegionBytes;
  UINTN   Selected;

  PostDisplayDrawDashboardPanel (1, 3, 65, mScreenRows - 3, L"UEFI MEMORY MAP");
  PostDisplayDrawDashboardMemoryTestStatus ();
  if (Snapshot == NULL) {
    PostDisplayWriteField (6, 3, 58, L"Memory snapshot unavailable.", WS_COLOR_ERROR);
    return;
  }

  if (EFI_ERROR (Snapshot->Status)) {
    UnicodeSPrint (Line, sizeof (Line), L"GetMemoryMap: %r", Snapshot->Status);
    PostDisplayWriteField (6, 3, 58, Line, WS_COLOR_ERROR);
    PostDisplayWriteField (
      8,
      3,
      58,
      L"Map data unavailable; no synthetic regions shown.",
      WS_COLOR_MUTED
      );
    return;
  }

  if (Snapshot->MaxPhysicalAddress == 0) {
    PostDisplayWriteField (6, 3, 58, L"Physical memory map is empty.", WS_COLOR_WARN);
    return;
  }

  if (Snapshot->ShownCount > 0) {
    DEBUG ((
      DEBUG_INFO,
      "[NA] POST dashboard memory tiles: visible=%u total=%u\n",
      Snapshot->ShownCount,
      Snapshot->DescriptorCount
      ));
  }

  UnicodeSPrint (
    Line,
    sizeof (Line),
    L"PHYSICAL ADDRESS MAP: 0x%016lx - 0x%016lx",
    0,
    Snapshot->MaxPhysicalAddress - 1
    );
  PostDisplayWriteField (6, 3, 58, Line, WS_COLOR_NORMAL);
  if (mDashboardMemoryMapAvailable) {
    if (mDashboardMemoryMapScanning && (mCurrentDetailValue[0] != L'\0')) {
      PostDisplayWriteField (
        7,
        3,
        58,
        mCurrentDetailValue,
        WS_COLOR_ACCENT
        );
    } else if (mDashboardMemoryMapSuccessful) {
      UnicodeSPrint (
        Line,
        sizeof (Line),
        L"MAP CAPTURE COMPLETE | %u/%u descriptors",
        Snapshot->DescriptorCount,
        mDashboardMemoryMapExpected
        );
      PostDisplayWriteField (7, 3, 58, Line, WS_COLOR_PASS);
    } else {
      UnicodeSPrint (
        Line,
        sizeof (Line),
        L"MAP SCAN ABORTED | %u/%u descriptors",
        Snapshot->DescriptorCount,
        mDashboardMemoryMapExpected
        );
      PostDisplayWriteField (7, 3, 58, Line, WS_COLOR_ERROR);
    }
  }

  Track[0] = L'[';
  for (Index = 0; Index < WS_UI_MEMORY_MAP_WIDTH; Index++) {
    Track[Index + 1] = L'.';
  }
  Track[WS_UI_MEMORY_MAP_WIDTH + 1] = L']';
  Track[WS_UI_MEMORY_MAP_WIDTH + 2] = L'\0';
  Glyph[1] = L'\0';

  for (Lane = 0; Lane < ARRAY_SIZE (LaneNames); Lane++) {
    Row = 8 + (INT32)Lane;
    PostDisplayWriteField (Row, 3, 9, LaneNames[Lane], WS_COLOR_NORMAL);
    PostDisplayWriteField (
      Row,
      13,
      WS_UI_MEMORY_MAP_WIDTH + 2,
      Track,
      WS_COLOR_DIM
      );
    Glyph[0] = L'#';
    for (Index = 0; Index < WS_UI_MEMORY_MAP_WIDTH; Index++) {
      if ((Snapshot->MapTypeMasks[Index] & LaneMasks[Lane]) == 0) {
        continue;
      }

      Column = 14 + (INT32)Index;
      PostDisplayWriteAt (Row, Column, Glyph, LaneColors[Lane]);
    }
  }

  MiB = 1024ULL * 1024;
  GiB = 1024ULL * MiB;
  if (Snapshot->MaxPhysicalAddress > WS_UI_MEMORY_MAP_LOW_END) {
    LowCellBytes = PostDisplayGetMemoryMapCellBytes (
                     WS_UI_MEMORY_MAP_LOW_END,
                     WS_UI_MEMORY_MAP_LOW_CELLS
                     );
    HighCellBytes = PostDisplayGetMemoryMapCellBytes (
                      Snapshot->MaxPhysicalAddress -
                        WS_UI_MEMORY_MAP_LOW_END,
                      WS_UI_MEMORY_MAP_HIGH_CELLS
                      );
    PostDisplayWriteAt (16, 14, L"0 MiB", WS_COLOR_MUTED);
    PostDisplayWriteAt (
      16,
      14 + WS_UI_MEMORY_MAP_LOW_CELLS,
      L"4 GiB",
      WS_COLOR_MUTED
      );
    PostDisplayWriteRight (16, 62, L"END", WS_COLOR_MUTED);
    CellUnit = (LowCellBytes / MiB) + ((LowCellBytes % MiB) != 0);
    if (HighCellBytes >= GiB) {
      HighCellBytes = (HighCellBytes / GiB) + ((HighCellBytes % GiB) != 0);
      UnicodeSPrint (
        Line,
        sizeof (Line),
        L"LOW <= %lu MiB; HIGH <= %lu GiB per cell",
        CellUnit,
        HighCellBytes
        );
    } else {
      HighCellBytes = (HighCellBytes / MiB) + ((HighCellBytes % MiB) != 0);
      UnicodeSPrint (
        Line,
        sizeof (Line),
        L"LOW <= %lu MiB; HIGH <= %lu MiB per cell",
        CellUnit,
        HighCellBytes
        );
    }
  } else {
    BytesPerCell = PostDisplayGetMemoryMapCellBytes (
                     Snapshot->MaxPhysicalAddress,
                     WS_UI_MEMORY_MAP_WIDTH
                     );
    PostDisplayWriteAt (16, 14, L"0 MiB", WS_COLOR_MUTED);
    UnicodeSPrint (
      Line,
      sizeof (Line),
      L"END %lu MiB",
      (Snapshot->MaxPhysicalAddress - 1) / MiB
      );
    PostDisplayWriteRight (16, 62, Line, WS_COLOR_MUTED);
    if (BytesPerCell >= MiB) {
      CellUnit = (BytesPerCell / MiB) + ((BytesPerCell % MiB) != 0);
      UnicodeSPrint (
        Line,
        sizeof (Line),
        L"48 linear cells; each <= %lu MiB",
        CellUnit
        );
    } else if (BytesPerCell >= 1024) {
      CellUnit = (BytesPerCell / 1024) + ((BytesPerCell % 1024) != 0);
      UnicodeSPrint (
        Line,
        sizeof (Line),
        L"48 linear cells; each <= %lu KiB",
        CellUnit
        );
    } else {
      UnicodeSPrint (
        Line,
        sizeof (Line),
        L"48 linear cells; each <= %lu bytes",
        BytesPerCell
        );
    }
  }
  PostDisplayWriteField (17, 3, 58, Line, WS_COLOR_MUTED);
  UnicodeSPrint (
    Line,
    sizeof (Line),
    L"%u descriptors | F3 inspects first %u",
    Snapshot->DescriptorCount,
    Snapshot->ShownCount
    );
  PostDisplayWriteField (18, 3, 58, Line, WS_COLOR_NORMAL);
  PostDisplayWriteField (
    19,
    3,
    58,
    L"RAM test uses allocated scratch; every lane is a separate category.",
    WS_COLOR_MUTED
    );

  ConventionalMb = Snapshot->ConventionalPages / 256;
  UnicodeSPrint (
    Line,
    sizeof (Line),
    (mDashboardMemoryMapAvailable && !mDashboardMemoryMapSuccessful)
      ? L"Conventional so far: %lu MiB (%lu pages)"
      : L"Conventional: %lu MiB (%lu pages)",
    ConventionalMb,
    Snapshot->ConventionalPages
    );
  PostDisplayWriteField (22, 3, 58, Line, WS_COLOR_BRIGHT);
  UnicodeSPrint (
    Line,
    sizeof (Line),
    (mDashboardMemoryMapAvailable && !mDashboardMemoryMapSuccessful)
      ? L"Loader so far: %lu MiB"
      : L"Loader: %lu MiB",
    Snapshot->LoaderPages / 256
    );
  PostDisplayWriteField (23, 3, 58, Line, WS_COLOR_NORMAL);
  UnicodeSPrint (
    Line,
    sizeof (Line),
    (mDashboardMemoryMapAvailable && !mDashboardMemoryMapSuccessful)
      ? L"Boot services so far: %lu MiB"
      : L"Boot services: %lu MiB",
    Snapshot->BootServicesPages / 256
    );
  PostDisplayWriteField (24, 3, 58, Line, WS_COLOR_NORMAL);
  UnicodeSPrint (
    Line,
    sizeof (Line),
    (mDashboardMemoryMapAvailable && !mDashboardMemoryMapSuccessful)
      ? L"Runtime so far: %lu MiB"
      : L"Runtime services: %lu MiB",
    Snapshot->RuntimeServicesPages / 256
    );
  PostDisplayWriteField (25, 3, 58, Line, WS_COLOR_NORMAL);
  UnicodeSPrint (
    Line,
    sizeof (Line),
    (mDashboardMemoryMapAvailable && !mDashboardMemoryMapSuccessful)
      ? L"ACPI so far: %lu MiB"
      : L"ACPI: %lu MiB",
    Snapshot->AcpiPages / 256
    );
  PostDisplayWriteField (26, 3, 58, Line, WS_COLOR_NORMAL);
  UnicodeSPrint (
    Line,
    sizeof (Line),
    (mDashboardMemoryMapAvailable && !mDashboardMemoryMapSuccessful)
      ? L"MMIO so far: %lu MiB"
      : L"MMIO: %lu MiB",
    Snapshot->MmioPages / 256
    );
  PostDisplayWriteField (27, 3, 58, Line, WS_COLOR_NORMAL);
  UnicodeSPrint (
    Line,
    sizeof (Line),
    (mDashboardMemoryMapAvailable && !mDashboardMemoryMapSuccessful)
      ? L"Persistent so far: %lu MiB"
      : L"Persistent: %lu MiB",
    Snapshot->PersistentPages / 256
    );
  PostDisplayWriteField (28, 3, 58, Line, WS_COLOR_NORMAL);
  UnicodeSPrint (
    Line,
    sizeof (Line),
    (mDashboardMemoryMapAvailable && !mDashboardMemoryMapSuccessful)
      ? L"Reserved / other so far: %lu MiB"
      : L"Reserved / other: %lu MiB",
    Snapshot->ReservedPages / 256
    );
  PostDisplayWriteField (29, 3, 58, Line, WS_COLOR_NORMAL);
  if (mMemorySmbios[0] != L'\0') {
    UnicodeSPrint (Line, sizeof (Line), L"SMBIOS installed: %s", mMemorySmbios);
    PostDisplayWriteField (30, 3, 58, Line, WS_COLOR_NORMAL);
  }

  if (Snapshot->ShownCount == 0) {
    PostDisplayWriteField (31, 3, 58, L"No memory descriptors were returned.", WS_COLOR_WARN);
    return;
  }

  Selected = mDashboardSelectedRegion;
  if (Selected >= Snapshot->ShownCount) {
    Selected = Snapshot->ShownCount - 1;
    mDashboardSelectedRegion = Selected;
  }
  RegionBytes = Snapshot->Pages[Selected] * EFI_PAGE_SIZE;
  UnicodeSPrint (
    Line,
    sizeof (Line),
    L"SELECTED DESCRIPTOR %u / %u",
    Selected + 1,
    Snapshot->ShownCount
    );
  PostDisplayWriteField (31, 3, 58, Line, WS_COLOR_ACCENT);
  UnicodeSPrint (
    Line,
    sizeof (Line),
    L"TYPE: %s",
    PostDisplayGetMemoryTypeName (Snapshot->Types[Selected])
    );
  PostDisplayWriteField (32, 3, 58, Line, WS_COLOR_NORMAL);
  UnicodeSPrint (
    Line,
    sizeof (Line),
    L"BASE: 0x%016lx",
    Snapshot->Starts[Selected]
    );
  PostDisplayWriteField (33, 3, 58, Line, WS_COLOR_NORMAL);
  UnicodeSPrint (
    Line,
    sizeof (Line),
    L"PAGES: %lu | SIZE: %lu KiB",
    Snapshot->Pages[Selected],
    RegionBytes / 1024
    );
  PostDisplayWriteField (34, 3, 58, Line, WS_COLOR_NORMAL);
  UnicodeSPrint (
    Line,
    sizeof (Line),
    L"UEFI ATTRIBUTES: 0x%016lx",
    Snapshot->Attributes[Selected]
    );
  PostDisplayWriteField (35, 3, 58, Line, WS_COLOR_NORMAL);
  PostDisplayWriteField (36, 3, 58, L"F3, then UP/DOWN to inspect descriptors.", WS_COLOR_MUTED);
}

STATIC
VOID
PostDisplayDrawDashboardMemoryProgress (
  IN UINTN  DescriptorIndex,
  IN UINTN  FirstCell,
  IN UINTN  LastCell,
  IN EFI_MEMORY_TYPE Type
  )
{
  STATIC CONST UINT8 LaneMasks[] = {
    WS_UI_MAP_CONVENTIONAL, WS_UI_MAP_BOOT_SERVICES,
    WS_UI_MAP_LOADER, WS_UI_MAP_RUNTIME, WS_UI_MAP_ACPI,
    WS_UI_MAP_MMIO, WS_UI_MAP_PERSISTENT, WS_UI_MAP_OTHER
  };
  STATIC CONST UINTN LaneColors[] = {
    WS_COLOR_PASS, WS_COLOR_ACCENT, WS_COLOR_MAGENTA,
    WS_COLOR_WARN, WS_COLOR_CYAN, WS_COLOR_ERROR,
    WS_COLOR_BRIGHT, WS_COLOR_MUTED
  };
  UINTN  Cell;
  UINTN  Lane;
  INT32  Row;
  INT32  Column;
  UINT64 RegionBytes;
  CHAR16 Line[96];
  CHAR16 Glyph[2];

  Glyph[0] = L'#';
  Glyph[1] = L'\0';
  for (Cell = FirstCell; Cell <= LastCell; Cell++) {
    for (Lane = 0; Lane < ARRAY_SIZE (LaneMasks); Lane++) {
      if ((mDashboardMemorySnapshot.MapTypeMasks[Cell] & LaneMasks[Lane]) == 0) {
        continue;
      }

      Row = 8 + (INT32)Lane;
      Column = 14 + (INT32)Cell;
      PostDisplayWriteAt (Row, Column, Glyph, LaneColors[Lane]);
    }
  }

  UnicodeSPrint (
    Line,
    sizeof (Line),
    L"%u descriptors scanned | F3 inspects first %u",
    mDashboardMemorySnapshot.DescriptorCount,
    mDashboardMemorySnapshot.ShownCount
    );
  PostDisplayWriteField (18, 3, 58, Line, WS_COLOR_NORMAL);

  switch (Type) {
    case EfiConventionalMemory:
      UnicodeSPrint (
        Line,
        sizeof (Line),
        L"Conventional so far: %lu MiB (%lu pages)",
        mDashboardMemorySnapshot.ConventionalPages / 256,
        mDashboardMemorySnapshot.ConventionalPages
        );
      PostDisplayWriteField (22, 3, 58, Line, WS_COLOR_BRIGHT);
      break;

    case EfiLoaderCode:
    case EfiLoaderData:
      UnicodeSPrint (Line, sizeof (Line), L"Loader so far: %lu MiB",
                     mDashboardMemorySnapshot.LoaderPages / 256);
      PostDisplayWriteField (23, 3, 58, Line, WS_COLOR_NORMAL);
      break;

    case EfiBootServicesCode:
    case EfiBootServicesData:
      UnicodeSPrint (Line, sizeof (Line), L"Boot services so far: %lu MiB",
                     mDashboardMemorySnapshot.BootServicesPages / 256);
      PostDisplayWriteField (24, 3, 58, Line, WS_COLOR_NORMAL);
      break;

    case EfiRuntimeServicesCode:
    case EfiRuntimeServicesData:
      UnicodeSPrint (Line, sizeof (Line), L"Runtime so far: %lu MiB",
                     mDashboardMemorySnapshot.RuntimeServicesPages / 256);
      PostDisplayWriteField (25, 3, 58, Line, WS_COLOR_NORMAL);
      break;

    case EfiACPIReclaimMemory:
    case EfiACPIMemoryNVS:
      UnicodeSPrint (Line, sizeof (Line), L"ACPI so far: %lu MiB",
                     mDashboardMemorySnapshot.AcpiPages / 256);
      PostDisplayWriteField (26, 3, 58, Line, WS_COLOR_NORMAL);
      break;

    case EfiMemoryMappedIO:
    case EfiMemoryMappedIOPortSpace:
      UnicodeSPrint (Line, sizeof (Line), L"MMIO so far: %lu MiB",
                     mDashboardMemorySnapshot.MmioPages / 256);
      PostDisplayWriteField (27, 3, 58, Line, WS_COLOR_NORMAL);
      break;

    case EfiPersistentMemory:
      UnicodeSPrint (Line, sizeof (Line), L"Persistent so far: %lu MiB",
                     mDashboardMemorySnapshot.PersistentPages / 256);
      PostDisplayWriteField (28, 3, 58, Line, WS_COLOR_NORMAL);
      break;

    default:
      UnicodeSPrint (Line, sizeof (Line), L"Reserved / other so far: %lu MiB",
                     mDashboardMemorySnapshot.ReservedPages / 256);
      PostDisplayWriteField (29, 3, 58, Line, WS_COLOR_NORMAL);
      break;
  }

  if (DescriptorIndex == 0) {
    RegionBytes = mDashboardMemorySnapshot.Pages[0] * EFI_PAGE_SIZE;
    UnicodeSPrint (Line, sizeof (Line), L"SELECTED DESCRIPTOR 1 / %u",
                   mDashboardMemorySnapshot.ShownCount);
    PostDisplayWriteField (31, 3, 58, Line, WS_COLOR_ACCENT);
    UnicodeSPrint (Line, sizeof (Line), L"TYPE: %s",
                   PostDisplayGetMemoryTypeName (
                     mDashboardMemorySnapshot.Types[0]
                     ));
    PostDisplayWriteField (32, 3, 58, Line, WS_COLOR_NORMAL);
    UnicodeSPrint (Line, sizeof (Line), L"BASE: 0x%016lx",
                   mDashboardMemorySnapshot.Starts[0]);
    PostDisplayWriteField (33, 3, 58, Line, WS_COLOR_NORMAL);
    UnicodeSPrint (Line, sizeof (Line), L"PAGES: %lu | SIZE: %lu KiB",
                   mDashboardMemorySnapshot.Pages[0], RegionBytes / 1024);
    PostDisplayWriteField (34, 3, 58, Line, WS_COLOR_NORMAL);
    UnicodeSPrint (Line, sizeof (Line), L"UEFI ATTRIBUTES: 0x%016lx",
                   mDashboardMemorySnapshot.Attributes[0]);
    PostDisplayWriteField (35, 3, 58, Line, WS_COLOR_NORMAL);
  }
}

VOID
PostDisplayMemoryMapBegin (
  IN UINTN   DescriptorCount,
  IN UINT64  MaxPhysicalAddress
  )
{
  ZeroMem (&mDashboardMemorySnapshot, sizeof (mDashboardMemorySnapshot));
  mDashboardMemorySnapshot.Status = EFI_SUCCESS;
  mDashboardMemorySnapshot.DescriptorCount = 0;
  mDashboardMemorySnapshot.MaxPhysicalAddress = MaxPhysicalAddress;
  mDashboardMemoryMapExpected = DescriptorCount;
  mDashboardMemoryMapAvailable = TRUE;
  mDashboardMemoryMapScanning = TRUE;
  mDashboardMemoryMapSuccessful = FALSE;
  mDashboardSelectedRegion = 0;
  PostDisplayCopyText (
    mCurrentDetailLabel,
    sizeof (mCurrentDetailLabel),
    L"Memory map scan"
    );
  PostDisplayCopyText (
    mCurrentDetailValue,
    sizeof (mCurrentDetailValue),
    L"Preparing descriptor scan..."
    );
  PostLoggerLog (
    PostLogLevelVerbose,
    0,
    L"t=%Lu us memory map scan started: descriptors=%u max=0x%016lx",
    PostDisplayGetElapsedTimeUs (PostGetTimeUs ()),
    DescriptorCount,
    MaxPhysicalAddress
    );
  if (mPostLive && mDashboardMode && (mDashboardPage == 0)) {
    PostDisplayDrawDashboardMemory (&mDashboardMemorySnapshot);
  }
}

EFI_STATUS
PostDisplayMemoryMapProgress (
  IN CONST EFI_MEMORY_DESCRIPTOR  *Descriptor,
  IN UINTN                        DescriptorIndex
  )
{
  EFI_STATUS  Status;
  UINT64      RegionBytes;
  UINT64      RegionEnd;
  UINTN       FirstCell;
  UINTN       LastCell;
  UINTN       Cell;
  UINT8       Category;
  UINT64      *TypePages;
  CHAR16      Progress[WS_UI_MAX_TEXT];

  if (Descriptor == NULL || !mDashboardMemoryMapScanning ||
      DescriptorIndex != mDashboardMemorySnapshot.DescriptorCount ||
      DescriptorIndex >= mDashboardMemoryMapExpected ||
      Descriptor->NumberOfPages == 0 ||
      (Descriptor->PhysicalStart & (EFI_PAGE_SIZE - 1)) != 0 ||
      Descriptor->NumberOfPages >
        (MAX_UINT64 - Descriptor->PhysicalStart) / EFI_PAGE_SIZE) {
    return EFI_INVALID_PARAMETER;
  }

  RegionBytes = Descriptor->NumberOfPages * EFI_PAGE_SIZE;
  RegionEnd = Descriptor->PhysicalStart + RegionBytes;
  if (RegionEnd > mDashboardMemorySnapshot.MaxPhysicalAddress) {
    return EFI_COMPROMISED_DATA;
  }

  Status = PostDisplayMapRangeToCells (
             Descriptor->PhysicalStart,
             RegionEnd,
             mDashboardMemorySnapshot.MaxPhysicalAddress,
             &FirstCell,
             &LastCell
             );
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Category = PostDisplayGetMemoryMapCategory (
               (EFI_MEMORY_TYPE)Descriptor->Type
               );
  for (Cell = FirstCell; Cell <= LastCell; Cell++) {
    mDashboardMemorySnapshot.MapTypeMasks[Cell] |= Category;
  }

  if (Descriptor->Type == EfiConventionalMemory) {
    TypePages = &mDashboardMemorySnapshot.ConventionalPages;
  } else {
    switch (Descriptor->Type) {
      case EfiLoaderCode:
      case EfiLoaderData:
        TypePages = &mDashboardMemorySnapshot.LoaderPages;
        break;
      case EfiBootServicesCode:
      case EfiBootServicesData:
        TypePages = &mDashboardMemorySnapshot.BootServicesPages;
        break;
      case EfiRuntimeServicesCode:
      case EfiRuntimeServicesData:
        TypePages = &mDashboardMemorySnapshot.RuntimeServicesPages;
        break;
      case EfiACPIReclaimMemory:
      case EfiACPIMemoryNVS:
        TypePages = &mDashboardMemorySnapshot.AcpiPages;
        break;
      case EfiMemoryMappedIO:
      case EfiMemoryMappedIOPortSpace:
        TypePages = &mDashboardMemorySnapshot.MmioPages;
        break;
      case EfiPersistentMemory:
        TypePages = &mDashboardMemorySnapshot.PersistentPages;
        break;
      default:
        TypePages = &mDashboardMemorySnapshot.ReservedPages;
        break;
    }
  }

  if (Descriptor->NumberOfPages > MAX_UINT64 - *TypePages) {
    return EFI_COMPROMISED_DATA;
  }
  *TypePages += Descriptor->NumberOfPages;

  if ((mDashboardMemorySnapshot.ShownCount <
       WS_UI_MEMORY_MAX_VISIBLE_DESCRIPTORS) &&
      (mDashboardMemorySnapshot.ShownCount <
       ARRAY_SIZE (mDashboardMemorySnapshot.Types))) {
    UINTN ShownIndex;

    ShownIndex = mDashboardMemorySnapshot.ShownCount++;
    mDashboardMemorySnapshot.Types[ShownIndex] =
      (EFI_MEMORY_TYPE)Descriptor->Type;
    mDashboardMemorySnapshot.Pages[ShownIndex] = Descriptor->NumberOfPages;
    mDashboardMemorySnapshot.Starts[ShownIndex] = Descriptor->PhysicalStart;
    mDashboardMemorySnapshot.Attributes[ShownIndex] = Descriptor->Attribute;
  }

  mDashboardMemorySnapshot.DescriptorCount++;
  UnicodeSPrint (
    Progress,
    sizeof (Progress),
    L"Descriptor %03u/%03u | type %02u | base 0x%016lx",
    DescriptorIndex + 1,
    mDashboardMemoryMapExpected,
    Descriptor->Type,
    Descriptor->PhysicalStart
    );
  PostDisplayCopyText (
    mCurrentDetailLabel,
    sizeof (mCurrentDetailLabel),
    L"Memory map scan"
    );
  PostDisplayCopyText (
    mCurrentDetailValue,
    sizeof (mCurrentDetailValue),
    Progress
    );

  PostLoggerLog (
    PostLogLevelVerbose,
    0,
    L"t=%Lu us memory map descriptor=%u/%u type=%u base=0x%016lx pages=%Lu",
    PostDisplayGetElapsedTimeUs (PostGetTimeUs ()),
    DescriptorIndex + 1,
    mDashboardMemoryMapExpected,
    Descriptor->Type,
    Descriptor->PhysicalStart,
    Descriptor->NumberOfPages
    );
  PostDisplayRecordDetailEvent (L"Memory map scan", Progress);

  if (mPostLive && mDashboardMode) {
    if (mDashboardPage == 0) {
      PostDisplayWriteField (7, 3, 58, Progress, WS_COLOR_ACCENT);
      PostDisplayDrawDashboardMemoryProgress (
        DescriptorIndex,
        FirstCell,
        LastCell,
        (EFI_MEMORY_TYPE)Descriptor->Type
        );
    }
  } else if (mPostLive) {
    PostDisplayRefreshLive ();
  }
  return EFI_SUCCESS;
}

VOID
PostDisplayMemoryMapEnd (
  IN BOOLEAN  Successful
  )
{
  mDashboardMemoryMapScanning = FALSE;
  mDashboardMemoryMapSuccessful = (BOOLEAN)(
                                    Successful &&
                                    (mDashboardMemorySnapshot.DescriptorCount ==
                                     mDashboardMemoryMapExpected)
                                    );
  if (!mDashboardMemoryMapSuccessful) {
    PostLoggerLog (
      PostLogLevelNormal,
      0,
      L"t=%Lu us memory map scan failed after %u/%u descriptors",
      PostDisplayGetElapsedTimeUs (PostGetTimeUs ()),
      mDashboardMemorySnapshot.DescriptorCount,
      mDashboardMemoryMapExpected
      );
  } else {
    PostLoggerLog (
      PostLogLevelVerbose,
      0,
      L"t=%Lu us memory map scan completed: descriptors=%u",
      PostDisplayGetElapsedTimeUs (PostGetTimeUs ()),
      mDashboardMemorySnapshot.DescriptorCount
      );
  }
  if (mPostLive && mDashboardMode && (mDashboardPage == 0)) {
    PostDisplayDrawDashboardMemory (&mDashboardMemorySnapshot);
    PostDisplayDrawDashboardFooter ();
  }
}

STATIC
VOID
PostDisplayDrawDashboardStage (
  IN UINTN                            StageIndex,
  IN CONST WS_POST_MANAGER_CONTEXT    *Context OPTIONAL
  )
{
  WS_POST_RESULT Result;
  UINT64         DurationUs;
  UINTN          Index;
  UINTN          ColumnIndex;
  INT32          Row;
  INT32          Column;
  INT32          TextColumn;
  INT32          ColumnWidth;
  BOOLEAN        Active;
  CONST CHAR16   *PreviousResult;
  UINTN          Attribute;
  CHAR16         Line[96];

  if (StageIndex >= PostStageCount) {
    return;
  }

  Result = mStageKnown[StageIndex] ? mStageResults[StageIndex] : PostResultNotPerformed;
  DurationUs = mStageDurations[StageIndex];
  Active = (mCurrentStage == (INT32)StageIndex &&
            !mStageCompleted[StageIndex]);
  PreviousResult = NULL;
  if (mPreviousResultsAvailable) {
    for (Index = 0; Index < mPreviousStageCount; Index++) {
      if ((mPreviousStages[Index].Stage == (WS_POST_STAGE)StageIndex) &&
          (mPreviousStages[Index].Result < PostResultCount)) {
        PreviousResult = PostDisplayResultLabel (mPreviousStages[Index].Result);
        break;
      }
    }
  }
  if (Context != NULL) {
    for (Index = 0; Index < Context->StageCount && Index < WS_POST_MAX_STAGES; Index++) {
      if (Context->Stages[Index].Stage == (WS_POST_STAGE)StageIndex) {
        Result = Context->Stages[Index].Result;
        DurationUs = Context->Stages[Index].DurationUs;
        break;
      }
    }
  }

  ColumnWidth = (mScreenCols - 2 - 2 - 69 + 1 - 2) / 2;
  ColumnIndex = StageIndex % 2;
  Column = 69 + (INT32)ColumnIndex * (ColumnWidth + 2);
  Row = 21 + (INT32)(StageIndex / 2);
  if (Row >= mScreenRows - 13) {
    return;
  }

  PostDisplayFillRow (Row, Column, Column + ColumnWidth - 2, WS_COLOR_NORMAL);
  TextColumn = Column;
  if (Result == PostResultError || Result == PostResultWarning) {
    (VOID)UiRendererDrawIcon (
            (Result == PostResultError) ? UiIconError : UiIconWarning,
            (UINTN)Column,
            (UINTN)Row
            );
    TextColumn += 3;
  }
  if (Active) {
    STATIC CONST CHAR16 ActivityFrames[] = L"|/-\\";

    UnicodeSPrint (
      Line,
      sizeof (Line),
      L"%-14s [ RUN %c ]",
      PostGetStageName ((WS_POST_STAGE)StageIndex),
      ActivityFrames[mActivityFrame % (ARRAY_SIZE (ActivityFrames) - 1)]
      );
    Attribute = WS_COLOR_ACCENT;
  } else if (!mStageCompleted[StageIndex] &&
             ((mCurrentStage < 0) || (StageIndex > (UINTN)mCurrentStage))) {
    UnicodeSPrint (
      Line,
      sizeof (Line),
      L"%-14s QUEUED",
      PostGetStageName ((WS_POST_STAGE)StageIndex)
      );
    Attribute = WS_COLOR_MUTED;
  } else if (DurationUs == 0) {
    UnicodeSPrint (
      Line,
      sizeof (Line),
      (mStageCompleted[StageIndex] && (PreviousResult != NULL))
        ? L"%-14s %-4s [prev %s]" : L"%-14s %-4s",
      PostGetStageName ((WS_POST_STAGE)StageIndex),
      PostDisplayResultLabel (Result),
      PreviousResult
      );
    Attribute = PostDisplayResultColor (Result);
  } else if (DurationUs < 1000) {
    UnicodeSPrint (
      Line,
      sizeof (Line),
      (mStageCompleted[StageIndex] && (PreviousResult != NULL))
        ? L"%-14s %-4s %4lu us [prev %s]" : L"%-14s %-4s %4lu us",
      PostGetStageName ((WS_POST_STAGE)StageIndex),
      PostDisplayResultLabel (Result),
      DurationUs,
      PreviousResult
      );
    Attribute = PostDisplayResultColor (Result);
  } else {
    UnicodeSPrint (
      Line,
      sizeof (Line),
      (mStageCompleted[StageIndex] && (PreviousResult != NULL))
        ? L"%-14s %-4s %4lu ms [prev %s]" : L"%-14s %-4s %4lu ms",
      PostGetStageName ((WS_POST_STAGE)StageIndex),
      PostDisplayResultLabel (Result),
      DurationUs / 1000,
      PreviousResult
      );
    Attribute = PostDisplayResultColor (Result);
  }
  if (Active && mStageHeaderAnimationActive) {
    PostDisplayWriteScanline (
      Row,
      TextColumn,
      Line,
      Attribute
      );
  } else {
    PostDisplayWriteField (
      Row,
      TextColumn,
      ColumnWidth - 2 - (TextColumn - Column),
      Line,
      Attribute
      );
  }
}

STATIC
VOID
PostDisplayDrawDashboardStageTimings (
  IN CONST WS_POST_MANAGER_CONTEXT *Context OPTIONAL
  )
{
  UINTN  Index;
  UINTN  RecordIndex;
  UINTN  LineIndex;
  UINTN  BarWidth;
  UINTN  BarLength;
  INT32  Row;
  UINT64 DurationUs;
  UINT64 MaximumDurationUs;
  CHAR16 Line[192];

  if (mScreenRows < 46) {
    return;
  }

  MaximumDurationUs = 0;
  for (Index = 0; Index < PostStageCount; Index++) {
    DurationUs = mStageDurations[Index];
    if (Context != NULL) {
      for (RecordIndex = 0;
           RecordIndex < Context->StageCount && RecordIndex < WS_POST_MAX_STAGES;
           RecordIndex++) {
        if (Context->Stages[RecordIndex].Stage == (WS_POST_STAGE)Index) {
          DurationUs = Context->Stages[RecordIndex].DurationUs;
          break;
        }
      }
    }
    if (DurationUs > MaximumDurationUs) {
      MaximumDurationUs = DurationUs;
    }
  }

  PostDisplayWriteField (
    29,
    69,
    mScreenCols - 74,
    L"MEASURED POST STAGE DURATION | BARS RELATIVE TO SLOWEST",
    WS_COLOR_ACCENT
    );
  BarWidth = (UINTN)(mScreenCols - 74 - 31);
  if (BarWidth > 96) {
    BarWidth = 96;
  }

  for (Index = 0; Index < PostStageCount; Index++) {
    Row = 30 + (INT32)Index;
    if (Row >= mScreenRows - 3) {
      break;
    }

    DurationUs = mStageDurations[Index];
    if (Context != NULL) {
      for (RecordIndex = 0;
           RecordIndex < Context->StageCount && RecordIndex < WS_POST_MAX_STAGES;
           RecordIndex++) {
        if (Context->Stages[RecordIndex].Stage == (WS_POST_STAGE)Index) {
          DurationUs = Context->Stages[RecordIndex].DurationUs;
          break;
        }
      }
    }

    UnicodeSPrint (
      Line,
      sizeof (Line),
      L"%-17s %8lu us ",
      PostGetStageName ((WS_POST_STAGE)Index),
      DurationUs
      );
    LineIndex = (UINTN)UiRenderStrLen (Line);
    if (MaximumDurationUs == 0 || DurationUs == 0) {
      BarLength = 0;
    } else if (DurationUs >= MaximumDurationUs) {
      BarLength = BarWidth;
    } else if (MaximumDurationUs <= MAX_UINT64 / BarWidth) {
      BarLength = (UINTN)((DurationUs * BarWidth) / MaximumDurationUs);
    } else {
      BarLength = (UINTN)(DurationUs / (MaximumDurationUs / BarWidth + 1));
    }
    if (BarLength > BarWidth) {
      BarLength = BarWidth;
    }
    if (DurationUs != 0 && BarLength == 0 && BarWidth != 0) {
      BarLength = 1;
    }
    if (BarLength > ARRAY_SIZE (Line) - LineIndex - 1) {
      BarLength = ARRAY_SIZE (Line) - LineIndex - 1;
    }
    if ((Index == mDashboardTimingAnimationStage) && (BarLength != 0)) {
      UINT64 AnimationDelayStartUs;
      CHAR16 Bar[97];
      UINTN  Cell;

      AnimationDelayStartUs = mPostAnimationDelayUs;
      PostDisplayWriteField (
        Row,
        69,
        (INT32)LineIndex,
        Line,
        PostDisplayResultColor (
          mStageKnown[Index] ? mStageResults[Index] : PostResultNotPerformed
          )
        );
      Bar[1] = L'\0';
      for (Cell = 0; Cell < BarLength; Cell++) {
        Bar[0] = L'=';
        PostDisplayWriteAt (
          Row,
          69 + (INT32)LineIndex + (INT32)Cell,
          Bar,
          PostDisplayResultColor (
            mStageKnown[Index] ? mStageResults[Index] : PostResultNotPerformed
            )
          );
        PostDisplayDelay (WS_UI_STAGE_BAR_FRAME_DELAY_US);
      }

      DEBUG ((
        DEBUG_INFO,
        "[NA] POST stage timing animation: stage=%s cells=%u delay=%Lu us\n",
        PostGetStageName ((WS_POST_STAGE)Index),
        BarLength,
        mPostAnimationDelayUs - AnimationDelayStartUs
        ));
      continue;
    }

    SetMem16 (&Line[LineIndex], BarLength * sizeof (CHAR16), L'=');
    Line[LineIndex + BarLength] = L'\0';
    PostDisplayWriteField (
      Row,
      69,
      mScreenCols - 74,
      Line,
      PostDisplayResultColor (
        mStageKnown[Index] ? mStageResults[Index] : PostResultNotPerformed
        )
      );
  }
}

STATIC
VOID
PostDisplayDrawDashboardStages (
  IN CONST WS_POST_MANAGER_CONTEXT *Context OPTIONAL
  )
{
  UINTN Index;

  PostDisplayDrawDashboardPanel (
    67,
    20,
    mScreenCols - 2,
    mScreenRows - 13,
    L"POST CHECKLIST"
    );
  for (Index = 0; Index < PostStageCount; Index++) {
    PostDisplayDrawDashboardStage (Index, Context);
  }
  PostDisplayDrawDashboardStageTimings (Context);
}

STATIC
VOID
PostDisplayDrawDashboardLogs (
  VOID
  )
{
  UINTN                   Count;
  UINTN                   First;
  UINTN                   Index;
  UINTN                   Slot;
  UINT64                  ElapsedUs;
  UINTN                   Minutes;
  UINTN                   Seconds;
  UINTN                   Milliseconds;
  INT32                   Row;
  CHAR16                  Severity;
  WS_UI_DASHBOARD_EVENT   *Event;
  CHAR16                  Line[192];
  CHAR16                  Title[64];

  Count = mDashboardEventCount;
  UnicodeSPrint (
    Title,
    sizeof (Title),
    L"POST EVENT LOG (%u/%u, DROPPED %Lu)",
    Count,
    WS_UI_EVENT_CAPACITY,
    mDashboardEventTotal - Count
    );
  PostDisplayDrawDashboardPanel (
    67,
    mScreenRows - 12,
    mScreenCols - 2,
    mScreenRows - 3,
    Title
    );
  if (Count == 0) {
    PostDisplayWriteAt (
      mScreenRows - 10,
      69,
      L"No POST events recorded.",
      WS_COLOR_MUTED
      );
    return;
  }

  First = (Count > 6) ? Count - 6 : 0;
  for (Index = First; Index < Count; Index++) {
    Row = mScreenRows - 10 + (INT32)(Index - First);
    Slot = (mDashboardEventHead + WS_UI_EVENT_CAPACITY - Count + Index) %
           WS_UI_EVENT_CAPACITY;
    Event = &mDashboardEvents[Slot];
    ElapsedUs = PostDisplayGetElapsedTimeUs (Event->TimestampUs);
    Minutes = (UINTN)(ElapsedUs / 60000000);
    Seconds = (UINTN)((ElapsedUs / 1000000) % 60);
    Milliseconds = (UINTN)((ElapsedUs / 1000) % 1000);
    Severity = (Event->Type == PostEventError) ? L'!' :
               (Event->Type == PostEventWarning) ? L'?' : L'+';
    UnicodeSPrint (
      Line,
      sizeof (Line),
      L"%02u:%02u.%03u [%c] %-14s %s",
      Minutes,
      Seconds,
      Milliseconds,
      Severity,
      PostEventTypeName ((WS_POST_EVENT_TYPE)Event->Type),
      Event->Detail
      );
    PostDisplayWriteField (
      Row,
      69,
      mScreenCols - 74,
      Line,
      (Event->Type == PostEventError) ? WS_COLOR_ERROR :
      (Event->Type == PostEventWarning) ? WS_COLOR_WARN : WS_COLOR_NORMAL
      );
  }
}

STATIC
VOID
PostDisplayDrawDashboardDevices (
  IN INT32 Left,
  IN INT32 Right,
  IN BOOLEAN Graphics
  )
{
  EFI_STATUS Status;
  UINTN      Width;
  UINTN      Height;
  CHAR16     Line[96];
  INT32      FieldWidth;
  BOOLEAN    PhaseActive;

  FieldWidth = Right - Left - 1;
  if (Graphics) {
    PostDisplayDrawDashboardPanel (Left, 3, Right, 11, L"GRAPHICS / GOP");
    PhaseActive = (BOOLEAN)(
                    mStageCompleted[PostStageDisplay] ||
                    (mCurrentStage == PostStageDisplay)
                    );
    if (!PhaseActive) {
      PostDisplayWriteField (
        5,
        Left + 2,
        FieldWidth,
        L"Waiting for DISPLAY phase",
        WS_COLOR_MUTED
        );
    } else {
      Status = UiRendererGetGopResolution (&Width, &Height);
      if (EFI_ERROR (Status)) {
        PostDisplayWriteField (
          5,
          Left + 2,
          FieldWidth,
          (mStageCompleted[PostStageDisplay])
            ? L"Graphics Output: unavailable" : L"Checking graphics output...",
          mStageCompleted[PostStageDisplay] ? WS_COLOR_WARN : WS_COLOR_ACCENT
          );
      } else {
        UnicodeSPrint (Line, sizeof (Line), L"Framebuffer: %u x %u", Width, Height);
        PostDisplayWriteField (
          5,
          Left + 2,
          FieldWidth,
          Line,
          mStageCompleted[PostStageDisplay] ? WS_COLOR_NORMAL : WS_COLOR_ACCENT
          );
      }
    }
    UnicodeSPrint (
      Line,
      sizeof (Line),
      L"PCI adapter: %s",
      (mStageCompleted[PostStagePci] || (mCurrentStage >= PostStagePci))
        ? ((mGpuPciIdentity[0] != L'\0') ? mGpuPciIdentity : L"not reported")
        : L"waiting for PCI phase"
      );
    PostDisplayWriteField (
      6,
      Left + 2,
      FieldWidth,
      Line,
      (mStageCompleted[PostStagePci] || (mCurrentStage >= PostStagePci))
        ? WS_COLOR_NORMAL : WS_COLOR_MUTED
      );
    (VOID)UiRendererDrawIcon (UiIconTemperature, (UINTN)(Left + 2), 7);
    PostDisplayWriteField (
      7,
      Left + 5,
      FieldWidth - 3,
      L"GPU load / temperature / clock: N/A",
      WS_COLOR_MUTED
      );
    PostDisplayWriteField (
      10,
      Left + 2,
      FieldWidth,
      L"No standard UEFI sensor protocol",
      WS_COLOR_MUTED
      );
    return;
  }

  PostDisplayDrawDashboardPanel (Left, 3, Right, 11, L"CPU / CPUID");
  PostDisplayWriteField (
    5,
    Left + 2,
    FieldWidth,
    (mCpuBrand[0] != L'\0') ? mCpuBrand :
      ((mCurrentStage == PostStageCpu) ? L"Reading processor identity..." :
       (mStageCompleted[PostStageCpu] ? L"Processor identity: not reported" :
        L"Waiting for CPU phase")),
    (mCpuBrand[0] != L'\0') ? WS_COLOR_NORMAL :
      ((mCurrentStage == PostStageCpu) ? WS_COLOR_ACCENT : WS_COLOR_MUTED)
    );
  UnicodeSPrint (
    Line,
    sizeof (Line),
    L"Family %s  Model %s  Stepping %s",
    (mCpuFamily[0] != L'\0') ? mCpuFamily : L"--",
    (mCpuModel[0] != L'\0') ? mCpuModel : L"--",
    (mCpuStepping[0] != L'\0') ? mCpuStepping : L"--"
    );
  PostDisplayWriteField (6, Left + 2, FieldWidth, Line, WS_COLOR_NORMAL);
  UnicodeSPrint (
    Line,
    sizeof (Line),
    L"Logical processors: %s",
    (mCpuLogicalCount[0] != L'\0') ? mCpuLogicalCount :
      ((mCurrentStage == PostStageCpu) ? L"reading..." : L"--")
    );
  PostDisplayWriteField (7, Left + 2, FieldWidth, Line, WS_COLOR_NORMAL);
  PostDisplayWriteField (
    8,
    Left + 2,
    FieldWidth,
    (mCpuCoreCount[0] != L'\0') ? mCpuCoreCount :
      ((mCurrentStage == PostStagePlatform) ? L"SMBIOS cores: reading..." :
       L"SMBIOS cores: --"),
    WS_COLOR_MUTED
    );
  PostDisplayWriteField (
    9,
    Left + 2,
    FieldWidth,
    (mCpuReportedMhz[0] != L'\0') ? mCpuReportedMhz :
      ((mCurrentStage == PostStagePlatform) ? L"SMBIOS speed: reading..." :
       L"SMBIOS speed: --"),
    WS_COLOR_NORMAL
    );
  (VOID)UiRendererDrawIcon (UiIconTemperature, (UINTN)(Left + 2), 10);
  UnicodeSPrint (
    Line,
    sizeof (Line),
    L"%s | CPU load / temperature: N/A",
    (mCpuAvx2[0] != L'\0') ? mCpuAvx2 :
      ((mCurrentStage == PostStageCpu) ? L"CPU features: reading..." :
       L"CPU features: --")
    );
  PostDisplayWriteField (10, Left + 5, FieldWidth - 3, Line, WS_COLOR_MUTED);
}

STATIC
VOID
PostDisplayDrawDashboardInventory (
  IN INT32 Left,
  IN INT32 Right
  )
{
  EFI_STATUS Status;
  UINTN      Count;
  UINTN      Index;
  CHAR16     Line[96];
  BOOLEAN    PciAvailable;

  PostDisplayDrawDashboardPanel (Left, 12, Right, 19, L"UEFI DEVICE PROTOCOLS");
  PciAvailable = (BOOLEAN)(
                   mStageCompleted[PostStagePci] ||
                   mPciScanActive ||
                   (mCurrentStage == PostStagePci)
                   );
  if (PciAvailable && mPciScanComplete) {
    UnicodeSPrint (
      Line,
      sizeof (Line),
      L"PCI %u devices / %u read errors",
      mPciDeviceCount,
      mPciReadErrors
      );
  } else {
    UnicodeSPrint (
      Line,
      sizeof (Line),
      L"PCI scan: %s",
      PciAvailable ? L"RUNNING" : L"WAITING"
      );
  }
  PostDisplayWriteField (13, Left + 2, Right - Left - 1, Line, WS_COLOR_ACCENT);

  for (Index = 0; Index < ARRAY_SIZE (mPciDeviceLines); Index++) {
    if (PciAvailable && (mPciDeviceLines[Index][0] != L'\0')) {
      PostDisplayWriteField (
        14 + (INT32)Index,
        Left + 2,
        Right - Left - 1,
        mPciDeviceLines[Index],
        WS_COLOR_NORMAL
        );
    } else {
      PostDisplayFillRow (14 + (INT32)Index, Left + 2, Right - 1, WS_COLOR_NORMAL);
    }
  }

  if (!mStageCompleted[PostStageStorage] && (mCurrentStage != PostStageStorage)) {
    UnicodeSPrint (Line, sizeof (Line), L"B:WAIT");
  } else {
    Status = PostDisplayGetProtocolCount (&gEfiBlockIoProtocolGuid, &Count);
    if (EFI_ERROR (Status)) {
      UnicodeSPrint (Line, sizeof (Line), L"B:ERR");
    } else {
      UnicodeSPrint (Line, sizeof (Line), L"B:%u", Count);
    }
  }
  (VOID)UiRendererDrawIcon (UiIconHdd, (UINTN)(Left + 2), 17);
  PostDisplayWriteField (17, Left + 5, 8, Line, WS_COLOR_NORMAL);

  if (!mStageCompleted[PostStageUsb] && (mCurrentStage != PostStageUsb)) {
    UnicodeSPrint (Line, sizeof (Line), L"U:WAIT");
  } else {
    Status = PostDisplayGetProtocolCount (&gEfiUsbIoProtocolGuid, &Count);
    if (EFI_ERROR (Status)) {
      UnicodeSPrint (Line, sizeof (Line), L"U:ERR");
    } else {
      UnicodeSPrint (Line, sizeof (Line), L"U:%u", Count);
    }
  }
  (VOID)UiRendererDrawIcon (UiIconUsb, (UINTN)(Left + 14), 17);
  PostDisplayWriteField (17, Left + 17, 7, Line, WS_COLOR_NORMAL);

  if (!mStageCompleted[PostStageNetwork] && (mCurrentStage != PostStageNetwork)) {
    UnicodeSPrint (Line, sizeof (Line), L"N:WAIT");
  } else {
    Status = PostDisplayGetProtocolCount (&gEfiSimpleNetworkProtocolGuid, &Count);
    if (EFI_ERROR (Status)) {
      UnicodeSPrint (Line, sizeof (Line), L"N:ERR");
    } else {
      UnicodeSPrint (Line, sizeof (Line), L"N:%u", Count);
    }
  }
  PostDisplayWriteField (17, Left + 26, 8, Line, WS_COLOR_NORMAL);

  UnicodeSPrint (
    Line,
    sizeof (Line),
    PciAvailable ? L"SATA %u" : L"SATA --",
    mSataControllerCount
    );
  (VOID)UiRendererDrawIcon (UiIconSata, (UINTN)(Left + 2), 18);
  PostDisplayWriteField (18, Left + 5, 10, Line, WS_COLOR_NORMAL);
  UnicodeSPrint (
    Line,
    sizeof (Line),
    PciAvailable ? L"NVMe %u" : L"NVMe --",
    mNvmeControllerCount
    );
  (VOID)UiRendererDrawIcon (UiIconSsd, (UINTN)(Left + 16), 18);
  PostDisplayWriteField (18, Left + 19, 11, Line, WS_COLOR_NORMAL);
  UnicodeSPrint (
    Line,
    sizeof (Line),
    PciAvailable ? L"USB HC %u" : L"USB HC --",
    mUsbControllerCount
    );
  (VOID)UiRendererDrawIcon (UiIconUsb, (UINTN)(Left + 31), 18);
  PostDisplayWriteField (18, Left + 34, Right - Left - 35, Line, WS_COLOR_NORMAL);
}

STATIC
VOID
PostDisplayRefreshDashboardInventory (
  VOID
  )
{
  if (mDashboardMode && mPostLive) {
    INT32 RightBound;
    INT32 RightWidth;
    INT32 LeftWidth;

    RightBound = mScreenCols - 2;
    RightWidth = RightBound - 67 + 1;
    LeftWidth = RightWidth / 2;
    PostDisplayDrawDashboardInventory (67, 67 + LeftWidth - 1);
    PostDisplayDrawDashboardDevices (
      67 + LeftWidth + 1,
      RightBound,
      TRUE
      );
  }
}

VOID
PostDisplayPciInventoryBegin (
  VOID
  )
{
  ZeroMem (mPciDeviceLines, sizeof (mPciDeviceLines));
  mPciDeviceCount = 0;
  mPciReadErrors = 0;
  mSataControllerCount = 0;
  mNvmeControllerCount = 0;
  mUsbControllerCount = 0;
  mPciScanActive = TRUE;
  mPciScanComplete = FALSE;
  PostDisplayRefreshDashboardInventory ();
}

VOID
PostDisplayPciDevice (
  IN UINTN Segment,
  IN UINTN Bus,
  IN UINTN Device,
  IN UINTN Function,
  IN UINT16 VendorId,
  IN UINT16 DeviceId,
  IN UINT8 BaseClass,
  IN UINT8 SubClass
  )
{
  UINTN Index;

  if (BaseClass == 0x03 && mGpuPciIdentity[0] == L'\0') {
    UnicodeSPrint (
      mGpuPciIdentity,
      sizeof (mGpuPciIdentity),
      L"%04x:%04x",
      VendorId,
      DeviceId
      );
  }

  if (BaseClass == 0x01 && SubClass == 0x06 &&
      mSataControllerCount < MAX_UINTN) {
    mSataControllerCount++;
  } else if (BaseClass == 0x01 && SubClass == 0x08 &&
             mNvmeControllerCount < MAX_UINTN) {
    mNvmeControllerCount++;
  } else if (BaseClass == 0x0C && SubClass == 0x03 &&
             mUsbControllerCount < MAX_UINTN) {
    mUsbControllerCount++;
  }

  if (mPciDeviceCount < MAX_UINTN) {
    mPciDeviceCount++;
  }

  Index = mPciDeviceCount - 1;
  if (Index < ARRAY_SIZE (mPciDeviceLines)) {
    UnicodeSPrint (
      mPciDeviceLines[Index],
      sizeof (mPciDeviceLines[Index]),
      L"%04x:%02x:%02x.%x %04x:%04x %02x:%02x",
      Segment,
      Bus,
      Device,
      Function,
      VendorId,
      DeviceId,
      BaseClass,
      SubClass
      );
  }

  PostDisplayRefreshDashboardInventory ();
}

VOID
PostDisplayPciInventoryEnd (
  IN UINTN DeviceCount,
  IN UINTN ReadErrors
  )
{
  mPciDeviceCount = DeviceCount;
  mPciReadErrors = ReadErrors;
  mPciScanActive = FALSE;
  mPciScanComplete = TRUE;
  DEBUG ((
    DEBUG_INFO,
    "[NA] POST PCI inventory: devices=%lu read-errors=%lu\n",
    DeviceCount,
    ReadErrors
    ));
  PostDisplayRefreshDashboardInventory ();
}

VOID
PostDisplayRecordEvent (
  IN CONST WS_POST_EVENT *Event
  )
{
  WS_UI_DASHBOARD_EVENT *Entry;
  UINT64                 ElapsedUs;

  if (Event == NULL || Event->Type >= PostEventCount) {
    return;
  }

  if (Event->Type == PostEventModeChanged) {
    mDashboardStartUs = Event->TimestampUs;
  }

  ElapsedUs = PostDisplayGetElapsedTimeUs (Event->TimestampUs);
  DEBUG ((
    DEBUG_INFO,
    "[NA] POST event clock: %s +%Lu us detail=%s\n",
    PostEventTypeName (Event->Type),
    ElapsedUs,
    (Event->Detail[0] != L'\0') ? Event->Detail : L"No detail provided"
    ));

  Entry = &mDashboardEvents[mDashboardEventHead];
  Entry->TimestampUs = Event->TimestampUs;
  Entry->PostCode = Event->PostCode;
  Entry->Type = (UINT8)Event->Type;
  Entry->Stage = (UINT8)Event->Stage;
  Entry->Result = (UINT8)Event->Result;
  PostDisplayCopyText (Entry->Detail, sizeof (Entry->Detail), Event->Detail);

  mDashboardEventHead = (mDashboardEventHead + 1) % WS_UI_EVENT_CAPACITY;
  if (mDashboardEventCount < WS_UI_EVENT_CAPACITY) {
    mDashboardEventCount++;
  }
  if (mDashboardEventTotal < MAX_UINT64) {
    mDashboardEventTotal++;
  }

  if (mDashboardMode && mPostLive) {
    if (mDashboardPage == 0 && Event->Type != PostEventStageDetail) {
      PostDisplayDrawDashboardLogs ();
    } else if (mDashboardPage == 3) {
      PostDisplayDrawDashboardInteractivePage ();
    }
  }
}

STATIC
VOID
PostDisplayRecordDetailEvent (
  IN CONST CHAR16  *Label,
  IN CONST CHAR16  *Value
  )
{
  WS_POST_EVENT  Event;

  if (!mPostLive || Label == NULL || Value == NULL) {
    return;
  }

  ZeroMem (&Event, sizeof (Event));
  Event.Type = PostEventStageDetail;
  Event.Stage = (mCurrentStage >= 0 && mCurrentStage < PostStageCount)
                  ? (WS_POST_STAGE)mCurrentStage
                  : PostStageEntry;
  Event.Result = PostResultNotPerformed;
  Event.TimestampUs = PostGetTimeUs ();
  UnicodeSPrint (
    Event.Detail,
    sizeof (Event.Detail),
    L"%s: %s",
    Label,
    Value
    );
  PostDisplayRecordEvent (&Event);
}


STATIC
VOID
PostDisplayDrawDashboardFooter (
  VOID
  )
{
  CHAR16 Line[128];
  UINTN  Attribute;

  PostDisplayFillRow (mScreenRows - 2, 1, mScreenCols - 2, WS_COLOR_NORMAL);
  UnicodeSPrint (
    Line,
    sizeof (Line),
    L"BOOT %s | OPTIONS %s VALID / %s INVALID | VOLUMES %s",
    (mBootOrderSummary[0] != L'\0') ? mBootOrderSummary : L"N/A",
    (mBootValidCount[0] != L'\0') ? mBootValidCount :
      ((mBootOptionCount[0] != L'\0') ? L"0" : L"N/A"),
    (mBootInvalidCount[0] != L'\0') ? mBootInvalidCount :
      ((mBootOptionCount[0] != L'\0') ? L"0" : L"N/A"),
    (mBootVolumeCount[0] != L'\0') ? mBootVolumeCount : L"N/A"
    );
  Attribute = (mBootInvalidCount[0] != L'\0' &&
               StrCmp (mBootInvalidCount, L"0") != 0)
                ? WS_COLOR_WARN : WS_COLOR_NORMAL;
  PostDisplayWriteField (mScreenRows - 2, 2, 78, Line, Attribute);
  PostDisplayWriteField (
    mScreenRows - 2,
    82,
    mScreenCols - 85,
    L"F2 Sensors  F3 RAM  F4 Logs  F5 Security  ESC Boot",
    WS_COLOR_MUTED
    );
}

STATIC
VOID
PostDisplayDrawDashboardInteractivePage (
  VOID
  )
{
  UINTN                   Index;
  UINTN                   Count;
  UINTN                   Slot;
  UINTN                   FilteredCount;
  UINTN                   Start;
  UINTN                   End;
  UINTN                   VisibleEntries;
  UINTN                   Minutes;
  UINTN                   Seconds;
  UINTN                   Milliseconds;
  UINT64                  ElapsedUs;
  UINT64                  RegionBytes;
  INT32                   Row;
  CHAR16                  Severity;
  CHAR16                  Line[192];
  CHAR16                  Title[72];
  CHAR16                  SecureBoot[32];
  CHAR16                  SetupMode[32];
  CHAR16                  Tpm2[32];
  INT16                   MinimumTemperatureC;
  INT16                   MaximumTemperatureC;
  UINTN                   TemperatureControllersRead;
  UINTN                   TemperatureControllersFailed;
  UINTN                   Attribute;
  WS_UI_DASHBOARD_EVENT   *Event;
  UINTN                   FilteredSlots[WS_UI_EVENT_CAPACITY];
  EFI_STATUS              Status;
  EFI_STATUS              TemperatureStatus;

  if (!mDashboardMode) {
    return;
  }

  if (mDashboardPage == 0) {
    PostDisplayDrawPostPage (TRUE, NULL);
    return;
  }

  Status = UiRenderClearScreen ();
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_WARN, "[NA] Unable to clear dashboard page: %r\n", Status));
  }
  PostDisplayDrawDashboardHeader (TRUE, NULL);

  switch (mDashboardPage) {
    case 1:
      PostDisplayDrawDashboardPanel (
        1,
        3,
        mScreenCols - 2,
        mScreenRows - 3,
        L"SENSOR SOURCES / AVAILABILITY"
        );
      PostDisplayWriteField (6, 4, mScreenCols - 9, L"CPU identity: CPUID reported", WS_COLOR_NORMAL);
      UnicodeSPrint (
        Line,
        sizeof (Line),
        L"CPU cores: %s | SMBIOS speed: %s MHz (firmware-reported, not a live clock)",
        (mCpuCoreCount[0] != L'\0') ? mCpuCoreCount : L"N/A",
        (mCpuReportedMhz[0] != L'\0') ? mCpuReportedMhz : L"N/A"
        );
      PostDisplayWriteField (8, 4, mScreenCols - 9, Line, WS_COLOR_NORMAL);
      PostDisplayWriteField (
        10,
        4,
        mScreenCols - 9,
        L"CPU utilization / temperature / current frequency: N/A (no standard UEFI sensor protocol)",
        WS_COLOR_MUTED
        );
      PostDisplayWriteField (
        12,
        4,
        mScreenCols - 9,
        L"GPU utilization / temperature / VRAM / clock: N/A (GOP reports display modes only)",
        WS_COLOR_MUTED
        );
      PostDisplayWriteField (
        14,
        4,
        mScreenCols - 9,
        L"Storage throughput / latency / SMART health: N/A (no standard UEFI telemetry protocol)",
        WS_COLOR_MUTED
        );
      PostDisplayWriteField (
        16,
        4,
        mScreenCols - 9,
        L"RAM capacity: UEFI memory map and SMBIOS Type 17, where firmware provides them",
        WS_COLOR_NORMAL
        );
      PostDisplayWriteField (
        18,
        4,
        mScreenCols - 9,
        L"Memory pressure / active pages / cache: N/A; UEFI descriptor totals are not OS usage metrics",
        WS_COLOR_MUTED
        );
      PostDisplayWriteField (
        20,
        4,
        mScreenCols - 9,
        L"Temperature and voltage control are not exposed or modified by this generic UEFI application.",
        WS_COLOR_WARN
        );
      TemperatureStatus = PostNvmeTelemetryGetLastResult (
                            &MinimumTemperatureC,
                            &MaximumTemperatureC,
                            &TemperatureControllersRead,
                            &TemperatureControllersFailed
                            );
      if (!EFI_ERROR (TemperatureStatus)) {
        UnicodeSPrint (
          Line,
          sizeof (Line),
          L"NVMe composite temperature: %d-%d C (%u controllers; %u unavailable)",
          MinimumTemperatureC,
          MaximumTemperatureC,
          TemperatureControllersRead,
          TemperatureControllersFailed
          );
      } else {
        UnicodeSPrint (
          Line,
          sizeof (Line),
          L"NVMe composite temperature: N/A (%r)",
          TemperatureStatus
          );
      }
      PostDisplayWriteField (22, 4, mScreenCols - 9, Line, WS_COLOR_NORMAL);
      break;

    case 2:
      PostDisplayDrawDashboardPanel (
        1,
        3,
        mScreenCols - 2,
        mScreenRows - 3,
        L"UEFI MEMORY DESCRIPTOR DETAILS"
        );
      Count = mDashboardMemorySnapshot.ShownCount;
      if (EFI_ERROR (mDashboardMemorySnapshot.Status) || Count == 0) {
        UnicodeSPrint (
          Line,
          sizeof (Line),
          L"Memory descriptors unavailable: %r",
          mDashboardMemorySnapshot.Status
          );
        PostDisplayWriteField (6, 4, mScreenCols - 9, Line, WS_COLOR_WARN);
        break;
      }

      if (mDashboardSelectedRegion >= Count) {
        mDashboardSelectedRegion = Count - 1;
      }
      RegionBytes = mDashboardMemorySnapshot.Pages[mDashboardSelectedRegion] * EFI_PAGE_SIZE;
      UnicodeSPrint (
        Line,
        sizeof (Line),
        L"REGION %u of %u | type %u (%c)",
        mDashboardSelectedRegion + 1,
        Count,
        mDashboardMemorySnapshot.Types[mDashboardSelectedRegion],
        PostDisplayGetMemoryTypeCode (
          mDashboardMemorySnapshot.Types[mDashboardSelectedRegion]
          )
        );
      PostDisplayWriteField (6, 4, mScreenCols - 9, Line, WS_COLOR_ACCENT);
      UnicodeSPrint (
        Line,
        sizeof (Line),
        L"Physical base: 0x%016lx",
        mDashboardMemorySnapshot.Starts[mDashboardSelectedRegion]
        );
      PostDisplayWriteField (8, 4, mScreenCols - 9, Line, WS_COLOR_NORMAL);
      UnicodeSPrint (
        Line,
        sizeof (Line),
        L"Pages: %lu | size: %lu bytes (%lu MiB)",
        mDashboardMemorySnapshot.Pages[mDashboardSelectedRegion],
        RegionBytes,
        RegionBytes / 1048576ULL
        );
      PostDisplayWriteField (10, 4, mScreenCols - 9, Line, WS_COLOR_NORMAL);
      UnicodeSPrint (
        Line,
        sizeof (Line),
        L"UEFI attributes: 0x%016lx",
        mDashboardMemorySnapshot.Attributes[mDashboardSelectedRegion]
        );
      PostDisplayWriteField (12, 4, mScreenCols - 9, Line, WS_COLOR_NORMAL);
      PostDisplayWriteField (
        14,
        4,
        mScreenCols - 9,
        L"UP/DOWN selects a descriptor. This is a firmware memory map, not utilization.",
        WS_COLOR_MUTED
        );
      break;

    case 3:
      UnicodeSPrint (
        Title,
        sizeof (Title),
        L"POST EVENT LOG / FILTER: %s",
        (mDashboardLogFilter == 0) ? L"ALL" :
        (mDashboardLogFilter == 1) ? L"WARNINGS + ERRORS" : L"ERRORS"
        );
      PostDisplayDrawDashboardPanel (
        1,
        3,
        mScreenCols - 2,
        mScreenRows - 3,
        Title
        );
      UnicodeSPrint (
        Line,
        sizeof (Line),
        L"UP older | DOWN newer | F4 filter | %u retained | dropped %Lu",
        mDashboardEventCount,
        mDashboardEventTotal - mDashboardEventCount
        );
      PostDisplayWriteField (4, 4, mScreenCols - 9, Line, WS_COLOR_MUTED);
      Count = mDashboardEventCount;
      Start = (mDashboardEventHead + WS_UI_EVENT_CAPACITY - Count) %
              WS_UI_EVENT_CAPACITY;
      FilteredCount = 0;
      for (Index = 0; Index < Count; Index++) {
        Slot = (Start + Index) % WS_UI_EVENT_CAPACITY;
        Event = &mDashboardEvents[Slot];
        if (mDashboardLogFilter == 1 &&
            Event->Type != PostEventWarning &&
            Event->Type != PostEventError) {
          continue;
        }
        if (mDashboardLogFilter == 2 && Event->Type != PostEventError) {
          continue;
        }
        FilteredSlots[FilteredCount++] = Slot;
      }

      VisibleEntries = (mScreenRows > 9)
                         ? (UINTN)(mScreenRows - 10) / 3
                         : 1;
      if (mDashboardLogOffset >
          ((FilteredCount > VisibleEntries)
             ? FilteredCount - VisibleEntries
             : 0)) {
        mDashboardLogOffset =
          (FilteredCount > VisibleEntries)
            ? FilteredCount - VisibleEntries
            : 0;
      }
      End = FilteredCount - mDashboardLogOffset;
      Start = (End > VisibleEntries)
                ? End - VisibleEntries
                : 0;
      for (Index = Start; Index < End; Index++) {
        CHAR16  Detail[WS_POST_EVENT_DETAIL_MAX];
        UINTN   DetailLength;
        UINTN   FieldWidth;
        UINTN   FirstPartLength;

        Slot = FilteredSlots[Index];
        Event = &mDashboardEvents[Slot];
        ElapsedUs = PostDisplayGetElapsedTimeUs (Event->TimestampUs);
        Minutes = (UINTN)(ElapsedUs / 60000000);
        Seconds = (UINTN)((ElapsedUs / 1000000) % 60);
        Milliseconds = (UINTN)((ElapsedUs / 1000) % 1000);
        Severity = (Event->Type == PostEventError) ? L'!' :
                   (Event->Type == PostEventWarning) ? L'?' : L'+';
        UnicodeSPrint (
          Line,
          sizeof (Line),
          L"%02u:%02u.%03u [%c][%02X] %-16s %-13s %s",
          Minutes,
          Seconds,
          Milliseconds,
          Severity,
          Event->PostCode,
          PostEventTypeName ((WS_POST_EVENT_TYPE)Event->Type),
          PostGetResultName ((WS_POST_RESULT)Event->Result),
          PostGetStageName ((WS_POST_STAGE)Event->Stage)
          );
        Row = 6 + (INT32)((Index - Start) * 3);
        Attribute = (Event->Type == PostEventError) ? WS_COLOR_ERROR :
                    (Event->Type == PostEventWarning) ? WS_COLOR_WARN :
                    WS_COLOR_ACCENT;
        PostDisplayWriteField (
          Row,
          4,
          mScreenCols - 9,
          Line,
          Attribute
          );
        PostDisplayCopyText (
          Detail,
          sizeof (Detail),
          Event->Detail
          );
        DetailLength = StrLen (Detail);
        FieldWidth = (UINTN)(mScreenCols - 9);
        FirstPartLength = (DetailLength > FieldWidth)
                            ? FieldWidth
                            : DetailLength;
        if (FirstPartLength < DetailLength) {
          CHAR16 SavedCharacter;

          SavedCharacter = Detail[FirstPartLength];
          Detail[FirstPartLength] = L'\0';
          PostDisplayWriteField (
            Row + 1,
            4,
            mScreenCols - 9,
            Detail,
            WS_COLOR_NORMAL
            );
          Detail[FirstPartLength] = SavedCharacter;
          PostDisplayWriteField (
            Row + 2,
            4,
            mScreenCols - 9,
            &Detail[FirstPartLength],
            WS_COLOR_NORMAL
            );
        } else {
          PostDisplayWriteField (
            Row + 1,
            4,
            mScreenCols - 9,
            Detail,
            WS_COLOR_NORMAL
            );
          PostDisplayFillRow (Row + 2, 4, mScreenCols - 6, WS_COLOR_NORMAL);
        }
      }
      if (FilteredCount == 0) {
        PostDisplayWriteField (6, 4, mScreenCols - 9, L"No events match this filter.", WS_COLOR_MUTED);
      } else {
        UnicodeSPrint (
          Line,
          sizeof (Line),
          L"Showing %u-%u of %u events",
          Start + 1,
          End,
          FilteredCount
          );
        PostDisplayWriteRight (mScreenRows - 4, mScreenCols - 4, Line, WS_COLOR_MUTED);
      }
      break;

    case 4:
      PostDisplayDrawDashboardPanel (
        1,
        3,
        mScreenCols - 2,
        mScreenRows - 3,
        L"PLATFORM SECURITY STATE (READ-ONLY)"
        );
      PostDisplayReadSecurityState (
        SecureBoot,
        sizeof (SecureBoot),
        SetupMode,
        sizeof (SetupMode),
        Tpm2,
        sizeof (Tpm2)
        );
      DEBUG ((
        DEBUG_INFO,
        "[NA] Security audit: secure-boot=%s setup-mode=%s tpm2=%s\n",
        SecureBoot,
        SetupMode,
        Tpm2
        ));
      PostDisplayWriteField (6, 4, 22, L"Secure Boot", WS_COLOR_NORMAL);
      PostDisplayWriteField (6, 28, mScreenCols - 34, SecureBoot, WS_COLOR_BRIGHT);
      PostDisplayWriteField (8, 4, 22, L"UEFI Setup Mode", WS_COLOR_NORMAL);
      PostDisplayWriteField (8, 28, mScreenCols - 34, SetupMode, WS_COLOR_BRIGHT);
      PostDisplayWriteField (10, 4, 22, L"TPM 2.0 protocol", WS_COLOR_NORMAL);
      PostDisplayWriteField (10, 28, mScreenCols - 34, Tpm2, WS_COLOR_BRIGHT);
      PostDisplayWriteField (
        13,
        4,
        mScreenCols - 9,
        L"Values are queried from standard UEFI variables and the installed TCG2 protocol.",
        WS_COLOR_MUTED
        );
      PostDisplayWriteField (
        15,
        4,
        mScreenCols - 9,
        L"This view does not enroll keys, change Secure Boot policy, or modify TPM state.",
        WS_COLOR_WARN
        );
      break;

    default:
      mDashboardPage = 0;
      PostDisplayDrawDashboardInteractivePage ();
      return;
  }

  PostDisplayDrawDashboardFooter ();
}

EFI_STATUS
PostDisplayDashboardHandleKey (
  IN CONST EFI_INPUT_KEY *Key,
  OUT BOOLEAN            *ExitRequested
  )
{
  if (Key == NULL || ExitRequested == NULL) {
    return EFI_INVALID_PARAMETER;
  }
  *ExitRequested = FALSE;
  if (Key->ScanCode == SCAN_ESC || Key->UnicodeChar == 0x1B) {
    DEBUG ((DEBUG_INFO, "[NA] Dashboard exit requested\n"));
    *ExitRequested = TRUE;
    return EFI_SUCCESS;
  }
  if (!mDashboardMode) {
    return EFI_SUCCESS;
  }

  if (Key->ScanCode == SCAN_F2) {
    mDashboardPage = 1;
    DEBUG ((DEBUG_INFO, "[NA] Dashboard view: sensor sources\n"));
  } else if (Key->ScanCode == SCAN_F3) {
    mDashboardPage = 2;
    DEBUG ((DEBUG_INFO, "[NA] Dashboard view: memory descriptor %u\n", mDashboardSelectedRegion + 1));
  } else if (Key->ScanCode == SCAN_F4) {
    mDashboardPage = 3;
    mDashboardLogFilter = (mDashboardLogFilter + 1) % 3;
    mDashboardLogOffset = 0;
    DEBUG ((DEBUG_INFO, "[NA] Dashboard view: event filter %u\n", mDashboardLogFilter));
  } else if (Key->ScanCode == SCAN_F5) {
    mDashboardPage = 4;
    DEBUG ((DEBUG_INFO, "[NA] Dashboard view: platform security state\n"));
  } else if (mDashboardPage == 2 && Key->ScanCode == SCAN_UP) {
    if (mDashboardSelectedRegion > 0) {
      mDashboardSelectedRegion--;
    }
    DEBUG ((DEBUG_INFO, "[NA] Dashboard memory selection: %u\n", mDashboardSelectedRegion + 1));
  } else if (mDashboardPage == 2 && Key->ScanCode == SCAN_DOWN) {
    if (mDashboardSelectedRegion + 1 < mDashboardMemorySnapshot.ShownCount) {
      mDashboardSelectedRegion++;
    }
    DEBUG ((DEBUG_INFO, "[NA] Dashboard memory selection: %u\n", mDashboardSelectedRegion + 1));
  } else if (mDashboardPage == 3 && Key->ScanCode == SCAN_UP) {
    if (mDashboardLogOffset < mDashboardEventCount) {
      mDashboardLogOffset++;
    }
    DEBUG ((DEBUG_INFO, "[NA] Dashboard event log: older entries offset=%u\n", mDashboardLogOffset));
  } else if (mDashboardPage == 3 && Key->ScanCode == SCAN_DOWN) {
    if (mDashboardLogOffset > 0) {
      mDashboardLogOffset--;
    }
    DEBUG ((DEBUG_INFO, "[NA] Dashboard event log: newer entries offset=%u\n", mDashboardLogOffset));
  } else if (mDashboardPage != 0) {
    mDashboardPage = 0;
    DEBUG ((DEBUG_INFO, "[NA] Dashboard view: main POST\n"));
  } else {
    return EFI_SUCCESS;
  }

  PostDisplayDrawDashboardInteractivePage ();
  return EFI_SUCCESS;
}

STATIC
VOID
PostDisplayDrawDashboard (
  IN BOOLEAN                       Final,
  IN CONST WS_POST_MANAGER_CONTEXT *Context OPTIONAL
  )
{
  EFI_STATUS              Status;
  WS_UI_MEMORY_SNAPSHOT   Snapshot;
  INT32                   RightBound;
  INT32                   RightWidth;
  INT32                   LeftWidth;
  INT32                   CpuLeft;
  INT32                   CpuRight;
  INT32                   GpuLeft;
  INT32                   GpuRight;
  UINTN                   Index;
  UINTN                   PlottedCells;
  UINTN                   MapLaneCells[8];
  UINT8                   MapTypeMask;

  RightBound = mScreenCols - 2;
  RightWidth = RightBound - 67 + 1;
  LeftWidth = RightWidth / 2;
  if (Context != NULL) {
    mDashboardOverallResult = Context->OverallResult;
    mDashboardResultKnown = TRUE;
  }
  CpuLeft = 67;
  CpuRight = CpuLeft + LeftWidth - 1;
  GpuLeft = CpuRight + 2;
  GpuRight = RightBound;

  ZeroMem (&Snapshot, sizeof (Snapshot));
  Snapshot.Status = EFI_NOT_READY;
  if (mDashboardMemoryMapAvailable) {
    CopyMem (&Snapshot, &mDashboardMemorySnapshot, sizeof (Snapshot));
  } else if (mStageCompleted[PostStageMemory]) {
    Status = PostDisplayGetMemorySnapshot (&Snapshot);
    if (EFI_ERROR (Status)) {
      Snapshot.Status = Status;
    }
  }
  PlottedCells = 0;
  ZeroMem (MapLaneCells, sizeof (MapLaneCells));
  if (!EFI_ERROR (Snapshot.Status)) {
    for (Index = 0; Index < WS_UI_MEMORY_MAP_WIDTH; Index++) {
      MapTypeMask = Snapshot.MapTypeMasks[Index];
      if (MapTypeMask != 0) {
        PlottedCells++;
      }
      if ((MapTypeMask & WS_UI_MAP_CONVENTIONAL) != 0) {
        MapLaneCells[0]++;
      }
      if ((MapTypeMask & WS_UI_MAP_BOOT_SERVICES) != 0) {
        MapLaneCells[1]++;
      }
      if ((MapTypeMask & WS_UI_MAP_LOADER) != 0) {
        MapLaneCells[2]++;
      }
      if ((MapTypeMask & WS_UI_MAP_RUNTIME) != 0) {
        MapLaneCells[3]++;
      }
      if ((MapTypeMask & WS_UI_MAP_ACPI) != 0) {
        MapLaneCells[4]++;
      }
      if ((MapTypeMask & WS_UI_MAP_MMIO) != 0) {
        MapLaneCells[5]++;
      }
      if ((MapTypeMask & WS_UI_MAP_PERSISTENT) != 0) {
        MapLaneCells[6]++;
      }
      if ((MapTypeMask & WS_UI_MAP_OTHER) != 0) {
        MapLaneCells[7]++;
      }
    }
  }
  CopyMem (&mDashboardMemorySnapshot, &Snapshot, sizeof (Snapshot));
  PostDisplayDrawDashboardHeader (Final, Context);
  if (mDashboardMemoryMapAvailable ||
      mStageCompleted[PostStageMemory]) {
    PostDisplayDrawDashboardMemory (&Snapshot);
  } else {
    PostDisplayDrawDashboardPanel (
      1,
      3,
      65,
      mScreenRows - 3,
      L"UEFI MEMORY MAP"
      );
    PostDisplayDrawDashboardMemoryTestStatus ();
    PostDisplayWriteField (
      6,
      3,
      58,
      (mCurrentStage == PostStageMemory)
        ? L"Memory phase active; preparing descriptor capture."
        : L"Memory map queued until the MEMORY phase.",
      (mCurrentStage == PostStageMemory) ? WS_COLOR_ACCENT : WS_COLOR_MUTED
      );
    if (mCurrentStage == PostStageMemory &&
        (mCurrentDetailValue[0] != L'\0')) {
      PostDisplayWriteField (
        7,
        3,
        58,
        mCurrentDetailValue,
        WS_COLOR_ACCENT
        );
    }
  }
  PostDisplayDrawDashboardDevices (CpuLeft, CpuRight, FALSE);
  PostDisplayDrawDashboardDevices (GpuLeft, GpuRight, TRUE);
  PostDisplayDrawDashboardInventory (CpuLeft, CpuRight);
  PostDisplayDrawDashboardStages (Context);
  PostDisplayDrawDashboardLogs ();
  PostDisplayDrawDashboardFooter ();

  DEBUG ((
    DEBUG_INFO,
    "[NA] POST dashboard rendered: %dx%d; UEFI descriptors=%lu; memory-status=%r\n",
    mScreenCols,
    mScreenRows,
    Snapshot.DescriptorCount,
    Snapshot.Status
    ));
  if (mStageCompleted[PostStageMemory]) {
    DEBUG ((
      DEBUG_INFO,
      "[NA] POST physical map: address=0x%016lx-0x%016lx descriptors=%u plotted-cells=%u scale=%a\n",
      0,
      (Snapshot.MaxPhysicalAddress != 0) ? Snapshot.MaxPhysicalAddress - 1 : 0,
      Snapshot.DescriptorCount,
      PlottedCells,
      (Snapshot.MaxPhysicalAddress > WS_UI_MEMORY_MAP_LOW_END)
        ? "segmented-32-16"
        : "linear-48"
      ));
    DEBUG ((
      DEBUG_INFO,
      "[NA] POST physical map lanes: conventional=%u boot=%u loader=%u runtime=%u acpi=%u mmio=%u persistent=%u other=%u\n",
      MapLaneCells[0],
      MapLaneCells[1],
      MapLaneCells[2],
      MapLaneCells[3],
      MapLaneCells[4],
      MapLaneCells[5],
      MapLaneCells[6],
      MapLaneCells[7]
      ));
    DEBUG ((
      DEBUG_INFO,
      "[NA] POST memory map MiB: conventional=%Lu loader=%Lu boot-services=%Lu runtime=%Lu acpi=%Lu mmio=%Lu persistent=%Lu reserved=%Lu\n",
      Snapshot.ConventionalPages / 256,
      Snapshot.LoaderPages / 256,
      Snapshot.BootServicesPages / 256,
      Snapshot.RuntimeServicesPages / 256,
      Snapshot.AcpiPages / 256,
      Snapshot.MmioPages / 256,
      Snapshot.PersistentPages / 256,
      Snapshot.ReservedPages / 256
      ));
  }
  DEBUG ((
    DEBUG_INFO,
    "[NA] POST dashboard events: retained=%u total=%Lu\n",
    mDashboardEventCount,
    mDashboardEventTotal
    ));
  DEBUG ((
    DEBUG_INFO,
    "[NA] POST reported inventory: platform=%u bios=%u cpu-speed-present=%u smbios-memory=%u boot-order=%u\n",
    (mPlatformName[0] != L'\0'),
    (mBiosVendor[0] != L'\0'),
    (mCpuReportedMhz[0] != L'\0'),
    (mMemorySmbios[0] != L'\0'),
    (mBootOrderSummary[0] != L'\0')
    ));
}

STATIC
VOID
PostDisplayRefreshDashboard (
  VOID
  )
{
  INT32 RightBound;
  INT32 RightWidth;
  INT32 LeftWidth;

  PostDisplayDrawDashboardHeader (FALSE, NULL);
  if (mCurrentStage >= 0 && mCurrentStage < PostStageCount) {
    PostDisplayDrawDashboardStage ((UINTN)mCurrentStage, NULL);
    RightBound = mScreenCols - 2;
    RightWidth = RightBound - 67 + 1;
    LeftWidth = RightWidth / 2;
    if (mCurrentStage == PostStageMemory) {
      if (mDashboardMemoryMapAvailable ||
          mStageCompleted[PostStageMemory]) {
        PostDisplayDrawDashboardMemory (&mDashboardMemorySnapshot);
      } else {
        PostDisplayDrawDashboardPanel (
          1,
          3,
          65,
          mScreenRows - 3,
          L"UEFI MEMORY MAP"
          );
        PostDisplayDrawDashboardMemoryTestStatus ();
        if (mCurrentDetailLabel[0] != L'\0') {
          PostDisplayWriteField (6, 3, 58, L"MEMORY MAP CAPTURE", WS_COLOR_ACCENT);
          PostDisplayWriteField (7, 3, 58, mCurrentDetailValue, WS_COLOR_ACCENT);
          PostDisplayWriteField (
            8,
            3,
            58,
            L"Descriptor map appears live during its scan.",
            WS_COLOR_MUTED
            );
        }
      }
    } else if (mCurrentStage == PostStageCpu ||
               mCurrentStage == PostStagePlatform) {
      PostDisplayDrawDashboardDevices (67, 67 + LeftWidth - 1, FALSE);
    } else if (mCurrentStage == PostStageDisplay) {
      PostDisplayDrawDashboardDevices (
        67 + LeftWidth + 1,
        RightBound,
        TRUE
        );
    } else if (mCurrentStage == PostStagePci ||
               mCurrentStage == PostStageStorage ||
               mCurrentStage == PostStageUsb ||
               mCurrentStage == PostStageNetwork) {
      PostDisplayDrawDashboardInventory (67, 67 + LeftWidth - 1);
    }
  }
  PostDisplayDrawDashboardFooter ();
}

STATIC
UINT16
PostDisplayGetBuildMonth (
  IN CONST CHAR8 *Date
  )
{
  STATIC CONST CHAR8 *Months[12] = {
    "Jan", "Feb", "Mar", "Apr", "May", "Jun",
    "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
  };
  UINTN Index;

  for (Index = 0; Index < 12; Index++) {
    if ((Date[0] == Months[Index][0]) &&
        (Date[1] == Months[Index][1]) &&
        (Date[2] == Months[Index][2])) {
      return (UINT16)(Index + 1);
    }
  }
  return 0;
}

STATIC
VOID
PostDisplayGetBuildDate (
  OUT CHAR16 *Buffer,
  IN UINTN   BufferSize
  )
{
  CONST CHAR8 *Date;
  UINT16      Month;
  UINT16      Day;
  UINT16      Year;

  Date  = __DATE__;
  Month = PostDisplayGetBuildMonth (Date);
  Day   = (UINT16)(((Date[4] == ' ') ? 0 : Date[4] - '0') * 10 + (Date[5] - '0'));
  Year  = (UINT16)((Date[7] - '0') * 1000 + (Date[8] - '0') * 100 +
                   (Date[9] - '0') * 10 + (Date[10] - '0'));
  UnicodeSPrint (Buffer, BufferSize, L"%04u-%02u-%02u", Year, Month, Day);
}

/**
  Get a monotonic microsecond timestamp from TimerLib's performance counter.
**/
UINT64
PostGetTimeUs (
  VOID
  )
{
  UINT64 Counter;
  UINT64 Start;
  UINT64 End;
  UINT64 Range;

  Counter = GetPerformanceCounter ();
  (VOID)GetPerformanceCounterProperties (&Start, &End);

  if ((End > Start) && (End != MAX_UINT64)) {
    Range = End - Start + 1;
    if (!mPerfExtended || (Range != mPerfCounterRange)) {
      mPerfExtended = TRUE;
      mPerfCounterRange = Range;
      mPerfExtension = 0;
    } else if (Counter < mPerfLastTicks) {
      if (Range > MAX_UINT64 - mPerfExtension) {
        mPerfExtension = 0;
      } else {
        mPerfExtension += Range;
      }
    }
    mPerfLastTicks = Counter;
    if (mPerfExtension <= MAX_UINT64 - Counter) {
      Counter += mPerfExtension;
    }
  }

  return GetTimeInNanoSecond (Counter) / 1000;
}

UINT64
PostDisplayGetAnimationDelayUs (
  VOID
  )
{
  return mPostAnimationDelayUs;
}

UINT64
PostDisplayGetElapsedTimeUs (
  IN UINT64  TimestampUs
  )
{
  return (TimestampUs >= mDashboardStartUs)
           ? TimestampUs - mDashboardStartUs
           : 0;
}

VOID
PostDisplaySetMode (
  IN WS_POST_MODE Mode
  )
{
  (VOID)Mode;
}

VOID
PostDisplayBanner (
  VOID
  )
{
  ZeroMem (mStageResults, sizeof (mStageResults));
  ZeroMem (mStageKnown, sizeof (mStageKnown));
  ZeroMem (mStageCompleted, sizeof (mStageCompleted));
  ZeroMem (mStageDurations, sizeof (mStageDurations));
  ZeroMem (mCurrentDetailLabel, sizeof (mCurrentDetailLabel));
  ZeroMem (mCurrentDetailValue, sizeof (mCurrentDetailValue));
  ZeroMem (mNoiseLine, sizeof (mNoiseLine));
  ZeroMem (mCpuBrand, sizeof (mCpuBrand));
  ZeroMem (mCpuLogicalCount, sizeof (mCpuLogicalCount));
  ZeroMem (mCpuFamily, sizeof (mCpuFamily));
  ZeroMem (mCpuModel, sizeof (mCpuModel));
  ZeroMem (mCpuStepping, sizeof (mCpuStepping));
  ZeroMem (mCpuCoreCount, sizeof (mCpuCoreCount));
  ZeroMem (mCpuAvx2, sizeof (mCpuAvx2));
  ZeroMem (mCpuReportedMhz, sizeof (mCpuReportedMhz));
  ZeroMem (mMemoryAddressable, sizeof (mMemoryAddressable));
  ZeroMem (mMemoryConventional, sizeof (mMemoryConventional));
  ZeroMem (mMemorySmbios, sizeof (mMemorySmbios));
  ZeroMem (mBootOrderSummary, sizeof (mBootOrderSummary));
  ZeroMem (mBootOptionCount, sizeof (mBootOptionCount));
  ZeroMem (mBootValidCount, sizeof (mBootValidCount));
  ZeroMem (mBootInvalidCount, sizeof (mBootInvalidCount));
  ZeroMem (mBootVolumeCount, sizeof (mBootVolumeCount));
  ZeroMem (mPlatformName, sizeof (mPlatformName));
  ZeroMem (mBiosVendor, sizeof (mBiosVendor));
  ZeroMem (mBiosVersion, sizeof (mBiosVersion));
  ZeroMem (mGpuPciIdentity, sizeof (mGpuPciIdentity));
  ZeroMem (mDashboardEvents, sizeof (mDashboardEvents));
  ZeroMem (&mDashboardMemorySnapshot, sizeof (mDashboardMemorySnapshot));
  mDashboardMemorySnapshot.Status = EFI_NOT_READY;
  mDashboardEventHead = 0;
  mDashboardEventCount = 0;
  mDashboardEventTotal = 0;
  mDashboardLogOffset = 0;
  mDashboardMemoryMapExpected = 0;
  mDashboardMemoryMapAvailable = FALSE;
  mDashboardMemoryMapScanning = FALSE;
  mDashboardMemoryMapSuccessful = FALSE;
  mDashboardPage = 0;
  mDashboardSelectedRegion = 0;
  mDashboardLogFilter = 0;
  mDashboardResultKnown = FALSE;
  mDashboardOverallResult = PostResultNotPerformed;
  mDashboardStartUs = PostGetTimeUs ();
  PostNvmeTelemetryReset ();
  ZeroMem (mPciDeviceLines, sizeof (mPciDeviceLines));
  mPciDeviceCount = 0;
  mPciReadErrors = 0;
  mSataControllerCount = 0;
  mNvmeControllerCount = 0;
  mUsbControllerCount = 0;
  mPciScanActive = FALSE;
  mPciScanComplete = FALSE;
  mActivityFrame = 0;
  mPostAnimationDelayUs = 0;
  mPostNumericAnimationActive = FALSE;
  mDashboardTimingAnimationStage = MAX_UINTN;
  mStageHeaderAnimationActive = FALSE;
  mMemoryStressProgressInitialized = FALSE;
  mMemoryStressPattern = 0;
  mMemoryStressVerify = FALSE;
  mMemoryStressPhaseFill = 0;
  mMemoryStressOverallFill = 0;
  mMemoryStressAnimationDelayStartUs = 0;
  mCurrentStage = -1;
  PostDisplayDrawPostPage (FALSE, NULL);
}

VOID
PostDisplaySetPreviousResults (
  IN CONST WS_POST_STAGE_RECORD *Stages OPTIONAL,
  IN UINTN                       StageCount
  )
{
  UINTN Index;

  ZeroMem (mPreviousStages, sizeof (mPreviousStages));
  mPreviousStageCount = 0;
  mPreviousResultsAvailable = FALSE;
  if ((Stages == NULL) || (StageCount == 0)) {
    return;
  }
  if (StageCount > ARRAY_SIZE (mPreviousStages)) {
    DEBUG ((
      DEBUG_WARN,
      "[NA] Ignoring invalid previous POST stage count: %u\n",
      StageCount
      ));
    return;
  }

  for (Index = 0; Index < StageCount; Index++) {
    if ((Stages[Index].Stage >= PostStageCount) ||
        (Stages[Index].Result >= PostResultCount)) {
      DEBUG ((
        DEBUG_WARN,
        "[NA] Ignoring invalid previous POST stage record at index %u\n",
        Index
        ));
      ZeroMem (mPreviousStages, sizeof (mPreviousStages));
      return;
    }
  }

  CopyMem (mPreviousStages, Stages, StageCount * sizeof (mPreviousStages[0]));
  mPreviousStageCount = StageCount;
  mPreviousResultsAvailable = TRUE;
}

VOID
PostDisplayStageHeader (
  IN UINT8        StageNumber,
  IN CONST CHAR16 *Name,
  IN UINT8        PostCode
  )
{
  (VOID)Name;
  (VOID)PostCode;
  mCurrentStage = StageNumber;
  if (StageNumber < PostStageCount) {
    mStageResults[StageNumber] = PostResultNotPerformed;
    mStageKnown[StageNumber]   = TRUE;
    mStageCompleted[StageNumber] = FALSE;
  }
  ZeroMem (mCurrentDetailLabel, sizeof (mCurrentDetailLabel));
  ZeroMem (mCurrentDetailValue, sizeof (mCurrentDetailValue));
  mActivityFrame++;
  if (mPostLive) {
    if (mDashboardMode) {
      mStageHeaderAnimationActive = TRUE;
      PostDisplayRefreshDashboard ();
      mStageHeaderAnimationActive = FALSE;
    } else {
      PostDisplayDrawLiveStatus (mFrameTop + 12, FALSE);
    }
  }
}

VOID
PostDisplayDetail (
  IN CONST CHAR16 *Label,
  IN CONST CHAR16 *Value
  )
{
  CHAR16  AnimatedDetail[WS_UI_MAX_TEXT];
  UINTN   AnimatedDetailLength;
  UINTN   AnimatedDetailWidth;

  PostDisplayCopyText (
    mCurrentDetailLabel,
    sizeof (mCurrentDetailLabel),
    Label
    );
  PostDisplayCopyText (
    mCurrentDetailValue,
    sizeof (mCurrentDetailValue),
    Value
    );
  if (mPostLive && !mPostNumericAnimationActive &&
      (Label != NULL) && (Value != NULL)) {
    PostLoggerLog (
      PostLogLevelVerbose,
      0,
      L"t=%Lu us detail stage=%s label=%s value=%s",
      PostDisplayGetElapsedTimeUs (PostGetTimeUs ()),
      (mCurrentStage >= 0 && mCurrentStage < PostStageCount)
        ? PostGetStageName ((WS_POST_STAGE)mCurrentStage)
        : PostGetStageName (PostStageEntry),
      Label,
      Value
      );
  }
  if (mPostLive && !mPostNumericAnimationActive) {
    PostDisplayRecordDetailEvent (Label, Value);
  }
  if (Label != NULL && Value != NULL) {
    if (StrCmp (Label, L"Brand") == 0) {
      PostDisplayCopyText (mCpuBrand, sizeof (mCpuBrand), Value);
    } else if (StrCmp (Label, L"Logical CPUs") == 0) {
      PostDisplayCopyText (mCpuLogicalCount, sizeof (mCpuLogicalCount), Value);
    } else if (StrCmp (Label, L"Family") == 0) {
      PostDisplayCopyText (mCpuFamily, sizeof (mCpuFamily), Value);
    } else if (StrCmp (Label, L"Model") == 0) {
      PostDisplayCopyText (mCpuModel, sizeof (mCpuModel), Value);
    } else if (StrCmp (Label, L"Stepping") == 0) {
      PostDisplayCopyText (mCpuStepping, sizeof (mCpuStepping), Value);
    } else if (StrCmp (Label, L"AVX2") == 0) {
      PostDisplayCopyText (mCpuAvx2, sizeof (mCpuAvx2), Value);
    } else if (StrCmp (Label, L"CPU Speed (MHz)") == 0) {
      UnicodeSPrint (
        mCpuReportedMhz,
        sizeof (mCpuReportedMhz),
        L"SMBIOS speed: %s MHz",
        Value
        );
    } else if (StrCmp (Label, L"CPU Cores") == 0) {
      UnicodeSPrint (
        mCpuCoreCount,
        sizeof (mCpuCoreCount),
        L"SMBIOS cores: %s",
        Value
        );
    } else if (StrCmp (Label, L"Addressable RAM (MB)") == 0) {
      PostDisplayCopyText (mMemoryAddressable, sizeof (mMemoryAddressable), Value);
    } else if (StrCmp (Label, L"Conventional RAM (MB)") == 0) {
      PostDisplayCopyText (mMemoryConventional, sizeof (mMemoryConventional), Value);
    } else if (StrCmp (Label, L"SMBIOS Memory") == 0) {
      PostDisplayCopyText (mMemorySmbios, sizeof (mMemorySmbios), Value);
    } else if (StrCmp (Label, L"Platform") == 0) {
      PostDisplayCopyText (mPlatformName, sizeof (mPlatformName), Value);
    } else if (StrCmp (Label, L"BIOS Vendor") == 0) {
      PostDisplayCopyText (mBiosVendor, sizeof (mBiosVendor), Value);
    } else if (StrCmp (Label, L"BIOS Version") == 0) {
      PostDisplayCopyText (mBiosVersion, sizeof (mBiosVersion), Value);
    } else if (StrCmp (Label, L"Boot Order") == 0) {
      PostDisplayCopyText (mBootOrderSummary, sizeof (mBootOrderSummary), Value);
    } else if (StrCmp (Label, L"Boot Options") == 0) {
      PostDisplayCopyText (mBootOptionCount, sizeof (mBootOptionCount), Value);
    } else if (StrCmp (Label, L"Valid Entries") == 0) {
      PostDisplayCopyText (mBootValidCount, sizeof (mBootValidCount), Value);
    } else if (StrCmp (Label, L"Invalid Entries") == 0) {
      PostDisplayCopyText (mBootInvalidCount, sizeof (mBootInvalidCount), Value);
    } else if (StrCmp (Label, L"Bootable Volumes") == 0) {
      PostDisplayCopyText (mBootVolumeCount, sizeof (mBootVolumeCount), Value);
    }
  }
  mActivityFrame++;
  if (mPostLive) {
    if (mDashboardMode && (Label != NULL) && (Value != NULL)) {
      UnicodeSPrint (
        AnimatedDetail,
        sizeof (AnimatedDetail),
        L"%s: %s",
        Label,
        Value
        );
      if (StrCmp (Label, L"Memory stress") != 0) {
        AnimatedDetailLength = StrLen (AnimatedDetail);
        AnimatedDetailWidth = (UINTN)(mScreenCols - 85);
        if (AnimatedDetailWidth >= ARRAY_SIZE (AnimatedDetail)) {
          AnimatedDetailWidth = ARRAY_SIZE (AnimatedDetail) - 1;
        }
        if (AnimatedDetailLength > AnimatedDetailWidth) {
          AnimatedDetail[AnimatedDetailWidth] = L'\0';
        }
        PostDisplayFillRow (1, 81, mScreenCols - 5, WS_COLOR_NORMAL);
        if (mPostNumericAnimationActive) {
          PostDisplayWriteField (
            1,
            81,
            mScreenCols - 85,
            AnimatedDetail,
            WS_COLOR_ACCENT
            );
        } else {
          PostDisplayWriteScanline (
            1,
            81,
            AnimatedDetail,
            WS_COLOR_ACCENT
            );
        }
      }
      PostDisplayDrawAnimatedDashboardDetail (Label, Value);
    } else {
      PostDisplayRefreshLive ();
    }
  } else if (Label != NULL && Value != NULL) {
    PostDisplayRefreshLive ();
  }
}

VOID
PostDisplayDetailInt (
  IN CONST CHAR16 *Label,
  IN UINT64       Value
  )
{
  UINTN  Frame;
  UINTN  FrameCount;
  UINT64 AnimatedValue;
  UINT64 Quotient;
  UINT64 Remainder;
  UINT64 AnimationStartUs;
  UINT64 AnimationDurationUs;
  CHAR16 Text[24];

  if (!mPostLive) {
    UnicodeSPrint (Text, sizeof (Text), L"%Lu", Value);
    PostDisplayDetail (Label, Text);
    return;
  }

  FrameCount = (Value == 0)
                 ? 1
                 : (Value < WS_UI_NUMERIC_MAX_FRAMES)
                     ? (UINTN)Value
                     : WS_UI_NUMERIC_MAX_FRAMES;
  Quotient = Value / FrameCount;
  Remainder = Value % FrameCount;
  AnimationStartUs = PostGetTimeUs ();
  mPostNumericAnimationActive = TRUE;
  for (Frame = 1; Frame <= FrameCount; Frame++) {
    AnimatedValue = (Quotient * Frame) +
                    ((Remainder * Frame) / FrameCount);
    if (Frame == FrameCount) {
      AnimatedValue = Value;
    }
    UnicodeSPrint (Text, sizeof (Text), L"%03Lu", AnimatedValue);
    PostDisplayDetail (Label, Text);
    if (Frame < FrameCount) {
      PostDisplayDelay (WS_UI_NUMERIC_FRAME_DELAY_US);
    }
  }
  mPostNumericAnimationActive = FALSE;
  AnimationDurationUs = PostGetTimeUs () - AnimationStartUs;
  PostDisplayRefreshLive ();
  DEBUG ((
    DEBUG_INFO,
    "[NA] POST numeric animation: %s frames=%u elapsed=%Lu us final=%s\n",
    Label,
    FrameCount,
    AnimationDurationUs,
    Text
    ));
  PostLoggerLog (
    PostLogLevelVerbose,
    0,
    L"t=%Lu us detail stage=%s label=%s value=%s",
    PostDisplayGetElapsedTimeUs (PostGetTimeUs ()),
    (mCurrentStage >= 0 && mCurrentStage < PostStageCount)
      ? PostGetStageName ((WS_POST_STAGE)mCurrentStage)
      : PostGetStageName (PostStageEntry),
    Label,
    Text
    );
  PostDisplayRecordDetailEvent (Label, Text);
}

VOID
PostDisplayStageResult (
  IN UINT8          StageNumber,
  IN UINT8          PostCode,
  IN CONST CHAR16   *Name,
  IN WS_POST_RESULT Result,
  IN UINT64         DurationUs
  )
{
  (VOID)PostCode;
  (VOID)Name;
  (VOID)DurationUs;

  if (StageNumber < PostStageCount && Result < PostResultCount) {
    mStageResults[StageNumber] = Result;
    mStageKnown[StageNumber]   = TRUE;
    mStageCompleted[StageNumber] = TRUE;
    mStageDurations[StageNumber] = DurationUs;
  }

  mActivityFrame++;
  if (mPostLive) {
    if (mDashboardMode) {
      mDashboardTimingAnimationStage =
        (StageNumber < PostStageCount) ? StageNumber : MAX_UINTN;
      PostDisplayDrawDashboard (FALSE, NULL);
      mDashboardTimingAnimationStage = MAX_UINTN;
    } else {
      PostDisplayRefreshLive ();
    }
  }
}

VOID
PostDisplayResult (
  IN WS_POST_RESULT Result,
  IN UINT64         DurationUs
  )
{
  (VOID)Result;
  (VOID)DurationUs;
}

VOID
PostDisplaySummary (
  IN WS_POST_MANAGER_CONTEXT *Context
  )
{
  if (Context == NULL) {
    return;
  }
  mCurrentStage = -1;
  PostDisplayDrawPostPage (TRUE, Context);
}

VOID
PostDisplayHandoffCountdown (
  IN UINT32 SecondsRemaining,
  IN UINT32 TotalSeconds,
  IN UINT32 AnimationFrame
  )
{
  STATIC BOOLEAN mHandoffStatusValid;
  STATIC UINT32  mHandoffDisplayedSeconds;
  STATIC UINT32  mHandoffTotalSeconds;
  CHAR16         Line[64];
  CHAR16         Track[64];
  INT32          StatusRow;
  INT32          ProgressRow;
  INT32          ProgressColumn;
  INT32          ProgressWidth;
  INT32          ScannerTitleRow;
  INT32          ScannerRow;
  INT32          ScannerWidth;
  INT32          ScannerColumn;
  INT32          ScanTravel;
  INT32          ScanCycle;
  INT32          ScanOffset;
  INT32          ScanPosition;
  INT32          PreviousOffset;
  INT32          PreviousPosition;
  INT32          Index;
  BOOLEAN        UpdateStatus;
  BOOLEAN        RefreshTrack;
  UINT8          Percent;

  if (!mPostLive && !mDashboardMode) {
    StatusRow = mFrameTop + 12;
    if (mScreenCols < 54 || mScreenRows < 22) {
      return;
    }

    ProgressRow = StatusRow + 3;
    UpdateStatus = (BOOLEAN)(
                     !mHandoffStatusValid ||
                     (mHandoffDisplayedSeconds != SecondsRemaining) ||
                     (mHandoffTotalSeconds != TotalSeconds)
                     );
    if (UpdateStatus) {
      if (TotalSeconds == 0) {
        PostDisplayWriteAt (
          StatusRow + 2,
          mFrameLeft + 2,
          L"Press Esc to continue...",
          WS_COLOR_NORMAL
          );
        PostDisplayFillRow (
          ProgressRow,
          mFrameLeft + 2,
          mFrameRight - 2,
          WS_COLOR_NORMAL
          );
      } else {
        UnicodeSPrint (
          Line,
          sizeof (Line),
          L"Boot manager resumes in %u seconds",
          SecondsRemaining
          );
        PostDisplayWriteAt (StatusRow + 2, mFrameLeft + 2, Line, WS_COLOR_ACCENT);

        if (SecondsRemaining >= TotalSeconds) {
          Percent = 0;
        } else {
          Percent = (UINT8)(100 - ((SecondsRemaining * 100) / TotalSeconds));
        }
        ProgressColumn = mFrameLeft + 2;
        ProgressWidth = mFrameRight - mFrameLeft - 4;
        UiRenderDrawProgressBar (
          ProgressRow,
          ProgressColumn,
          ProgressWidth,
          Percent
          );
      }

      mHandoffDisplayedSeconds = SecondsRemaining;
      mHandoffTotalSeconds = TotalSeconds;
      mHandoffStatusValid = TRUE;
    }

    ScannerTitleRow = mFrameBottom + 1;
    ScannerRow = ScannerTitleRow + 1;
    ScannerWidth = mScreenCols - 24;
    if (ScannerWidth > 52) {
      ScannerWidth = 52;
    }
    if (ScannerWidth < 8 || ScannerRow >= mScreenRows) {
      return;
    }

    ScannerColumn = (mScreenCols - ScannerWidth) / 2;
    ScanTravel = ScannerWidth - 4;
    ScanCycle = ScanTravel * 2;
    ScanOffset = (INT32)(AnimationFrame % (UINT32)ScanCycle);
    if (ScanOffset > ScanTravel) {
      ScanOffset = ScanCycle - ScanOffset;
    }
    ScanPosition = 1 + ScanOffset;
    RefreshTrack = (BOOLEAN)(
                     AnimationFrame == 0 ||
                     (AnimationFrame % 10) == 0 ||
                     UpdateStatus
                     );

    if (RefreshTrack) {
      PostDisplayFillRow (
        ScannerTitleRow,
        0,
        mScreenCols - 1,
        WS_COLOR_NORMAL
        );
      PostDisplayWriteAt (
        ScannerTitleRow,
        (mScreenCols - UiRenderStrLen (L"UEFI LINK  //  ROUTING TO BOOT MANAGER")) / 2,
        L"UEFI LINK  //  ROUTING TO BOOT MANAGER",
        WS_COLOR_MUTED
        );

      Track[0] = L'[';
      for (Index = 1; Index < ScannerWidth - 1; Index++) {
        Track[Index] = L'-';
      }
      Track[ScannerWidth - 1] = L']';
      Track[ScannerWidth] = L'\0';
      PostDisplayWriteAt (
        ScannerRow,
        ScannerColumn,
        Track,
        WS_COLOR_DIM
        );
    } else {
      PreviousOffset = (INT32)((AnimationFrame - 1) % (UINT32)ScanCycle);
      if (PreviousOffset > ScanTravel) {
        PreviousOffset = ScanCycle - PreviousOffset;
      }
      PreviousPosition = 1 + PreviousOffset;
      PostDisplayWriteAt (
        ScannerRow,
        ScannerColumn + PreviousPosition,
        L"-",
        WS_COLOR_DIM
        );
    }

    PostDisplayWriteAt (
      ScannerRow,
      ScannerColumn + ScanPosition,
      ((AnimationFrame & 1) == 0) ? L">" : L"=",
      WS_COLOR_CYAN
      );
    return;
  }

  if (!mDashboardMode || mScreenRows < 2) {
    return;
  }

  UpdateStatus = (BOOLEAN)(
                   !mHandoffStatusValid ||
                   (mHandoffDisplayedSeconds != SecondsRemaining) ||
                   (mHandoffTotalSeconds != TotalSeconds)
                   );
  if (UpdateStatus) {
    PostDisplayFillRow (mScreenRows - 1, 0, mScreenCols - 1, WS_COLOR_NORMAL);
    if (TotalSeconds == 0) {
      PostDisplayWriteAt (
        mScreenRows - 1,
        2,
        L"POST complete | Press Esc to continue",
        WS_COLOR_ACCENT
        );
    } else {
      UnicodeSPrint (
        Line,
        sizeof (Line),
        L"POST complete | Boot manager resumes in %u seconds",
        SecondsRemaining
        );
      PostDisplayWriteAt (mScreenRows - 1, 2, Line, WS_COLOR_ACCENT);
    }

    mHandoffDisplayedSeconds = SecondsRemaining;
    mHandoffTotalSeconds = TotalSeconds;
    mHandoffStatusValid = TRUE;
  }

  ScannerWidth = mScreenCols - 76;
  if (ScannerWidth > 52) {
    ScannerWidth = 52;
  }
  if (ScannerWidth < 8) {
    return;
  }

  ScannerColumn = 70;
  ScannerRow = mScreenRows - 1;
  ScanTravel = ScannerWidth - 4;
  ScanCycle = ScanTravel * 2;
  ScanOffset = (INT32)(AnimationFrame % (UINT32)ScanCycle);
  if (ScanOffset > ScanTravel) {
    ScanOffset = ScanCycle - ScanOffset;
  }
  ScanPosition = 1 + ScanOffset;
  RefreshTrack = (BOOLEAN)(
                   AnimationFrame == 0 ||
                   (AnimationFrame % 10) == 0 ||
                   UpdateStatus
                   );

  if (RefreshTrack) {
    Track[0] = L'[';
    for (Index = 1; Index < ScannerWidth - 1; Index++) {
      Track[Index] = L'-';
    }
    Track[ScannerWidth - 1] = L']';
    Track[ScannerWidth] = L'\0';
    PostDisplayWriteAt (ScannerRow, ScannerColumn, Track, WS_COLOR_DIM);
  } else {
    PreviousOffset = (INT32)((AnimationFrame - 1) % (UINT32)ScanCycle);
    if (PreviousOffset > ScanTravel) {
      PreviousOffset = ScanCycle - PreviousOffset;
    }
    PreviousPosition = 1 + PreviousOffset;
    PostDisplayWriteAt (
      ScannerRow,
      ScannerColumn + PreviousPosition,
      L"-",
      WS_COLOR_DIM
      );
  }

  PostDisplayWriteAt (
    ScannerRow,
    ScannerColumn + ScanPosition,
    ((AnimationFrame & 1) == 0) ? L">" : L"=",
    WS_COLOR_CYAN
    );
}

VOID
PostDisplayCompactSummary (
  IN WS_POST_MANAGER_CONTEXT *Context
  )
{
  PostDisplaySummary (Context);
}

VOID
PostDisplaySetupPage (
  IN CONST WS_POST_MANAGER_CONTEXT *Context,
  IN UINTN                         SelectedPage,
  IN CONST WS_UI_SETTINGS          *Settings,
  IN BOOLEAN                       SettingsDirty,
  IN EFI_STATUS                    SettingsStatus
  )
{
  STATIC CONST CHAR16 *Pages[] = {
    L"Main",
    L"Advanced",
    L"Security",
    L"Boot",
    L"Save & Exit"
  };
  CONST CHAR16 *CpuDetail;
  CONST CHAR16 *MemoryDetail;
  CONST CHAR16 *BootDetail;
  CHAR16       BuildDate[16];
  CHAR16       Version[16];
  CHAR16       VersionLine[48];
  CHAR16       Line[WS_UI_MAX_TEXT];
  CHAR16       SecureBoot[32];
  CHAR16       SetupMode[32];
  CHAR16       Tpm2[32];
  STATIC CONST CHAR16 *PostModes[] = {
    L"QUICK", L"NORMAL", L"EXTENDED", L"DIAGNOSTIC"
  };
  CHAR16       DelayText[32];
  CHAR16       SaveText[64];
  UINTN        Index;
  UINTN        Page;
  UINTN        VisibleStages;
  INT32        Row;
  UINT8        DefaultMode;
  UINT8        ContinueSeconds;

  if (SelectedPage >= ARRAY_SIZE (Pages)) {
    SelectedPage = 0;
  }
  Page = SelectedPage;
  DefaultMode = (Settings != NULL && Settings->DefaultPostMode < ARRAY_SIZE (PostModes))
                  ? Settings->DefaultPostMode
                  : PostModeNormal;
  ContinueSeconds = (Settings != NULL) ? Settings->ContinueSeconds : 10;

  CpuDetail = L"Not reported";
  MemoryDetail = L"Not reported";
  BootDetail = L"Not reported";
  if (Context != NULL) {
    for (Index = 0; Index < Context->StageCount; Index++) {
      switch (Context->Stages[Index].Stage) {
        case PostStageCpu:
          CpuDetail = Context->Stages[Index].Detail;
          break;
        case PostStageMemory:
          MemoryDetail = Context->Stages[Index].Detail;
          break;
        case PostStageBoot:
          BootDetail = Context->Stages[Index].Detail;
          break;
        default:
          break;
      }
    }
  }

  PostDisplayInitPage ();
  PostDisplayGetVersion (Version, sizeof (Version));
  UiRenderResetColor ();
  (VOID)UiRenderClearScreen ();
  PostDisplayWriteAt (1, 2, L"UEFI", WS_COLOR_BRIGHT);
  PostDisplayDrawFrame (1, 4, mScreenCols - 2, mScreenRows - 2, WS_COLOR_DIM);

  PostDisplayWriteAt (5, 3, L"|> North Assembly", WS_COLOR_BRIGHT);
  UnicodeSPrint (VersionLine, sizeof (VersionLine), L"NA.FIRMWARE v%s", Version);
  PostDisplayWriteRight (5, mScreenCols - 4, L"UEFI Setup Utility", WS_COLOR_NORMAL);
  PostDisplayWriteRight (6, mScreenCols - 4, VersionLine, WS_COLOR_NORMAL);
  UiRenderColor (WS_COLOR_DIM);
  UiRenderDrawHLine (7, 2, mScreenCols - 2, L'|', L'-', L'|');
  UiRenderResetColor ();

  for (Index = 0; Index < ARRAY_SIZE (Pages); Index++) {
    Row = 9 + (INT32)Index * 2;
    if (UiRenderSetCursor (3, Row)) {
      UiRenderColor ((Index == Page) ? WS_COLOR_HIGHLIGHT : WS_COLOR_NORMAL);
      UiRenderPrintf (L" %-16s", Pages[Index]);
      UiRenderResetColor ();
    }
  }

  PostDisplayDrawFrame (24, 8, mScreenCols - 4, mScreenRows - 4, WS_COLOR_ACCENT);
  switch (Page) {
    case 0:
      PostDisplayWriteAt (9, 26, L"System Information", WS_COLOR_ACCENT);
      PostDisplayWriteAt (11, 27, L"CPU Type", WS_COLOR_NORMAL);
      PostDisplayWriteAt (11, 43, CpuDetail, WS_COLOR_BRIGHT);
      PostDisplayWriteAt (13, 27, L"Total Memory", WS_COLOR_NORMAL);
      PostDisplayWriteAt (13, 43, MemoryDetail, WS_COLOR_BRIGHT);
      PostDisplayWriteAt (15, 27, L"BIOS Version", WS_COLOR_NORMAL);
      UnicodeSPrint (Line, sizeof (Line), L"NA-%s (UEFI)", Version);
      PostDisplayWriteAt (15, 43, Line, WS_COLOR_BRIGHT);
      PostDisplayGetBuildDate (BuildDate, sizeof (BuildDate));
      PostDisplayWriteAt (17, 27, L"Build Date", WS_COLOR_NORMAL);
      PostDisplayWriteAt (17, 43, BuildDate, WS_COLOR_BRIGHT);
      break;

    case 1:
      PostDisplayWriteAt (9, 26, L"POST Diagnostics", WS_COLOR_ACCENT);
      VisibleStages = (Context != NULL) ? Context->StageCount : 0;
      if (VisibleStages > 9) {
        VisibleStages = 9;
      }
      for (Index = 0; Index < VisibleStages; Index++) {
        Row = 11 + (INT32)Index;
        UnicodeSPrint (
          Line,
          sizeof (Line),
          L"%-14s  %s",
          PostGetStageName (Context->Stages[Index].Stage),
          PostDisplayResultLabel (Context->Stages[Index].Result)
          );
        PostDisplayWriteAt (
          Row,
          27,
          Line,
          PostDisplayResultColor (Context->Stages[Index].Result)
          );
      }
      break;

    case 2:
      PostDisplayWriteAt (9, 26, L"Security", WS_COLOR_ACCENT);
      PostDisplayReadSecurityState (
        SecureBoot,
        sizeof (SecureBoot),
        SetupMode,
        sizeof (SetupMode),
        Tpm2,
        sizeof (Tpm2)
        );
      PostDisplayWriteAt (11, 27, L"Secure Boot", WS_COLOR_NORMAL);
      PostDisplayWriteField (11, 48, 24, SecureBoot, WS_COLOR_BRIGHT);
      PostDisplayWriteAt (13, 27, L"UEFI Setup Mode", WS_COLOR_NORMAL);
      PostDisplayWriteField (13, 48, 24, SetupMode, WS_COLOR_BRIGHT);
      PostDisplayWriteAt (15, 27, L"TPM 2.0 protocol", WS_COLOR_NORMAL);
      PostDisplayWriteField (15, 48, 24, Tpm2, WS_COLOR_BRIGHT);
      break;

    case 3:
      PostDisplayWriteAt (9, 26, L"Boot Configuration", WS_COLOR_ACCENT);
      PostDisplayWriteAt (11, 27, L"Detected boot options", WS_COLOR_NORMAL);
      PostDisplayWriteAt (12, 27, BootDetail, WS_COLOR_BRIGHT);
      PostDisplayWriteAt (14, 27, L"Default POST mode", WS_COLOR_NORMAL);
      PostDisplayWriteAt (
        14,
        48,
        PostModes[DefaultMode],
        WS_COLOR_BRIGHT
        );
      PostDisplayWriteAt (16, 27, L"POST handoff delay", WS_COLOR_NORMAL);
      if (ContinueSeconds == 0) {
        CopyMem (DelayText, L"Wait for key", sizeof (L"Wait for key"));
      } else {
        UnicodeSPrint (DelayText, sizeof (DelayText), L"%u seconds", ContinueSeconds);
      }
      PostDisplayWriteAt (16, 48, DelayText, WS_COLOR_BRIGHT);
      if (SettingsDirty) {
        CopyMem (SaveText, L"Unsaved changes - press S to save", sizeof (L"Unsaved changes - press S to save"));
        PostDisplayWriteAt (18, 27, SaveText, WS_COLOR_WARN);
      } else if (SettingsStatus == EFI_NOT_FOUND) {
        PostDisplayWriteAt (18, 27, L"Defaults active - press S to save", WS_COLOR_WARN);
      } else if (EFI_ERROR (SettingsStatus)) {
        UnicodeSPrint (SaveText, sizeof (SaveText), L"Settings error: %r", SettingsStatus);
        PostDisplayWriteAt (18, 27, SaveText, WS_COLOR_ERROR);
      } else {
        PostDisplayWriteAt (18, 27, L"Settings are stored in NVRAM", WS_COLOR_PASS);
      }
      break;

    case 4:
      PostDisplayWriteAt (9, 26, L"Save & Exit", WS_COLOR_ACCENT);
      PostDisplayWriteAt (11, 27, L"No firmware settings were changed.", WS_COLOR_NORMAL);
      PostDisplayWriteAt (13, 27, L"Press Enter or Esc to return to the POST summary.", WS_COLOR_NORMAL);
      break;
  }

  PostDisplayWriteAt (
    mScreenRows - 3,
    3,
    L"Arrows: Page M: Mode T: Delay S: Save D: Devices L: Logs H: History",
    WS_COLOR_NORMAL
    );
}

VOID
PostDisplayBiosSetupPage (
  IN CONST WS_POST_MANAGER_CONTEXT *Context,
  IN UINTN                         SelectedPage,
  IN CONST WS_UI_SETTINGS          *Settings,
  IN BOOLEAN                       SettingsDirty,
  IN EFI_STATUS                    SettingsStatus
  )
{
  STATIC CONST CHAR16 *Pages[] = {
    L"Main",
    L"Advanced",
    L"Boot",
    L"Security",
    L"Save & Exit"
  };
  STATIC CONST INT32 TabColumns[] = { 4, 14, 27, 37, 50 };
  CONST CHAR16       *CpuDetail;
  CONST CHAR16       *MemoryDetail;
  CONST CHAR16       *BootDetail;
  EFI_TIME            CurrentTime;
  CHAR16              TimeText[16];
  CHAR16              DateText[16];
  CHAR16              BuildDate[16];
  CHAR16              Version[16];
  CHAR16              Line[WS_UI_MAX_TEXT];
  CHAR16              SecureBoot[32];
  CHAR16              SetupMode[32];
  CHAR16              Tpm2[32];
  STATIC CONST CHAR16 *PostModes[] = {
    L"QUICK", L"NORMAL", L"EXTENDED", L"DIAGNOSTIC"
  };
  CHAR16              DelayText[32];
  CHAR16              SaveText[64];
  UINTN               Index;
  UINTN               VisibleStages;
  INT32               Row;
  UINTN               BodyText;
  UINTN               BodyValue;
  UINTN               SelectedTab;
  UINT8               DefaultMode;
  UINT8               ContinueSeconds;

  BodyText  = EFI_TEXT_ATTR (EFI_BLUE, EFI_LIGHTGRAY);
  BodyValue = EFI_TEXT_ATTR (EFI_LIGHTBLUE, EFI_LIGHTGRAY);
  if (SelectedPage >= ARRAY_SIZE (Pages)) {
    SelectedPage = 0;
  }
  DefaultMode = (Settings != NULL && Settings->DefaultPostMode < ARRAY_SIZE (PostModes))
                  ? Settings->DefaultPostMode
                  : PostModeNormal;
  ContinueSeconds = (Settings != NULL) ? Settings->ContinueSeconds : 10;

  CpuDetail = L"Not reported";
  MemoryDetail = L"Not reported";
  BootDetail = L"Not reported";
  if (Context != NULL) {
    for (Index = 0; Index < Context->StageCount; Index++) {
      switch (Context->Stages[Index].Stage) {
        case PostStageCpu:
          CpuDetail = Context->Stages[Index].Detail;
          break;
        case PostStageMemory:
          MemoryDetail = Context->Stages[Index].Detail;
          break;
        case PostStageBoot:
          BootDetail = Context->Stages[Index].Detail;
          break;
        default:
          break;
      }
    }
  }

  PostDisplayInitPage ();
  UiRenderResetColor ();
  (VOID)UiRenderClearScreen ();
  PostDisplayDrawFrame (1, 4, mScreenCols - 2, mScreenRows - 2, WS_COLOR_DIM);
  PostDisplayWriteAt (1, 2, L"BIOS", WS_COLOR_BRIGHT);

  PostDisplayFillRow (
    5,
    3,
    mScreenCols - 4,
    EFI_TEXT_ATTR (EFI_WHITE, EFI_BLUE)
    );
  PostDisplayWriteAt (
    5,
    23,
    L"North Assembly - BIOS Setup Utility",
    EFI_TEXT_ATTR (EFI_WHITE, EFI_BLUE)
    );

  PostDisplayFillRow (
    7,
    3,
    mScreenCols - 4,
    EFI_TEXT_ATTR (EFI_WHITE, EFI_BLUE)
    );
  for (Index = 0; Index < ARRAY_SIZE (Pages); Index++) {
    SelectedTab = (Index == SelectedPage)
                    ? EFI_TEXT_ATTR (EFI_BLUE, EFI_LIGHTGRAY)
                    : EFI_TEXT_ATTR (EFI_WHITE, EFI_BLUE);
    if (Index == SelectedPage) {
      PostDisplayFillRow (
        7,
        TabColumns[Index],
        TabColumns[Index] + (INT32)UiRenderStrLen (Pages[Index]) + 1,
        SelectedTab
        );
    }
    PostDisplayWriteField (
      7,
      TabColumns[Index] + 1,
      (INT32)UiRenderStrLen (Pages[Index]),
      Pages[Index],
      SelectedTab
      );
  }

  for (Row = 8; Row < mScreenRows - 3; Row++) {
    PostDisplayFillRow (Row, 3, mScreenCols - 4, BodyText);
    PostDisplayWriteAt (Row, 53, L"|", BodyText);
  }

  switch (SelectedPage) {
    case 0:
      if (gRT != NULL && !EFI_ERROR (gRT->GetTime (&CurrentTime, NULL))) {
        UnicodeSPrint (
          TimeText,
          sizeof (TimeText),
          L"%02u:%02u:%02u",
          CurrentTime.Hour,
          CurrentTime.Minute,
          CurrentTime.Second
          );
        UnicodeSPrint (
          DateText,
          sizeof (DateText),
          L"%04u-%02u-%02u",
          CurrentTime.Year,
          CurrentTime.Month,
          CurrentTime.Day
          );
      } else {
        CopyMem (TimeText, L"Unavailable", sizeof (L"Unavailable"));
        CopyMem (DateText, L"Unavailable", sizeof (L"Unavailable"));
      }

      PostDisplayWriteAt (9, 5, L"System Time", BodyText);
      PostDisplayWriteField (9, 26, 26, TimeText, BodyValue);
      PostDisplayWriteAt (10, 5, L"System Date", BodyText);
      PostDisplayWriteField (10, 26, 26, DateText, BodyValue);
      PostDisplayWriteAt (13, 5, L"CPU Type", BodyText);
      PostDisplayWriteField (13, 26, 26, CpuDetail, BodyValue);
      PostDisplayWriteAt (14, 5, L"Total Memory", BodyText);
      PostDisplayWriteField (14, 26, 26, MemoryDetail, BodyValue);
      PostDisplayWriteAt (15, 5, L"BIOS Version", BodyText);
      PostDisplayGetVersion (Version, sizeof (Version));
      UnicodeSPrint (Line, sizeof (Line), L"NA-%s", Version);
      PostDisplayWriteField (15, 26, 26, Line, BodyValue);
      PostDisplayWriteAt (16, 5, L"Build Date", BodyText);
      PostDisplayGetBuildDate (BuildDate, sizeof (BuildDate));
      PostDisplayWriteField (16, 26, 26, BuildDate, BodyValue);
      break;

    case 1:
      PostDisplayWriteAt (9, 5, L"POST Stage Results", BodyValue);
      VisibleStages = (Context != NULL) ? Context->StageCount : 0;
      if (VisibleStages > 8) {
        VisibleStages = 8;
      }
      for (Index = 0; Index < VisibleStages; Index++) {
        Row = 10 + (INT32)Index;
        UnicodeSPrint (
          Line,
          sizeof (Line),
          L"%-14s %s",
          PostGetStageName (Context->Stages[Index].Stage),
          PostDisplayResultLabel (Context->Stages[Index].Result)
          );
        PostDisplayWriteField (Row, 5, 45, Line, BodyText);
      }
      break;

    case 2:
      PostDisplayWriteAt (9, 5, L"Boot Configuration", BodyValue);
      PostDisplayWriteAt (11, 5, L"Detected boot options", BodyText);
      PostDisplayWriteField (12, 5, 45, BootDetail, BodyValue);
      PostDisplayWriteAt (14, 5, L"Default POST mode", BodyText);
      PostDisplayWriteField (14, 26, 26, PostModes[DefaultMode], BodyValue);
      PostDisplayWriteAt (15, 5, L"POST handoff delay", BodyText);
      if (ContinueSeconds == 0) {
        CopyMem (DelayText, L"Wait for key", sizeof (L"Wait for key"));
      } else {
        UnicodeSPrint (DelayText, sizeof (DelayText), L"%u seconds", ContinueSeconds);
      }
      PostDisplayWriteField (15, 26, 26, DelayText, BodyValue);
      if (SettingsDirty) {
        CopyMem (SaveText, L"Unsaved - press S to save", sizeof (L"Unsaved - press S to save"));
        PostDisplayWriteField (17, 5, 45, SaveText, BodyValue);
      } else if (SettingsStatus == EFI_NOT_FOUND) {
        PostDisplayWriteField (17, 5, 45, L"Defaults active - press S to save", BodyValue);
      } else if (EFI_ERROR (SettingsStatus)) {
        UnicodeSPrint (SaveText, sizeof (SaveText), L"Settings error: %r", SettingsStatus);
        PostDisplayWriteField (17, 5, 45, SaveText, WS_COLOR_ERROR);
      } else {
        PostDisplayWriteField (17, 5, 45, L"Settings stored in NVRAM", BodyValue);
      }
      break;

    case 3:
      PostDisplayWriteAt (9, 5, L"Security Validation", BodyValue);
      PostDisplayReadSecurityState (
        SecureBoot,
        sizeof (SecureBoot),
        SetupMode,
        sizeof (SetupMode),
        Tpm2,
        sizeof (Tpm2)
        );
      PostDisplayWriteField (11, 5, 18, L"Secure Boot", BodyText);
      PostDisplayWriteField (11, 26, 28, SecureBoot, BodyValue);
      PostDisplayWriteField (13, 5, 18, L"UEFI Setup Mode", BodyText);
      PostDisplayWriteField (13, 26, 28, SetupMode, BodyValue);
      PostDisplayWriteField (15, 5, 18, L"TPM 2.0 protocol", BodyText);
      PostDisplayWriteField (15, 26, 28, Tpm2, BodyValue);
      PostDisplayWriteAt (17, 5, L"Read-only; no security state is changed.", BodyText);
      break;

    case 4:
      PostDisplayWriteAt (9, 5, L"Save & Exit", BodyValue);
      PostDisplayWriteAt (11, 5, L"Settings are read-only; no changes are pending.", BodyText);
      PostDisplayWriteAt (13, 5, L"Press Enter or Esc to return to the POST summary.", BodyText);
      break;
  }

  PostDisplayWriteAt (9, 57, L"Left/Right: Menu", BodyText);
  PostDisplayWriteAt (10, 57, L"M: POST mode", BodyText);
  PostDisplayWriteAt (11, 57, L"T: POST delay", BodyText);
  PostDisplayWriteAt (12, 57, L"S: Save settings", BodyText);
  PostDisplayWriteAt (13, 57, L"D: Devices", BodyText);
  PostDisplayWriteAt (14, 57, L"L: Logs", BodyText);
  PostDisplayWriteAt (15, 57, L"H: History", BodyText);
  PostDisplayWriteAt (16, 57, L"B: Burn-in", BodyText);
  PostDisplayWriteAt (17, 57, L"C: Clear history", BodyText);
  PostDisplayWriteAt (18, 57, L"F3: UEFI layout", BodyText);

  PostDisplayFillRow (
    mScreenRows - 3,
    3,
    mScreenCols - 4,
    EFI_TEXT_ATTR (EFI_WHITE, EFI_BLUE)
    );
  PostDisplayWriteAt (
    mScreenRows - 3,
    33,
    L"North Assembly",
    EFI_TEXT_ATTR (EFI_WHITE, EFI_BLUE)
    );
}

VOID
PostDisplayModeSelection (
  IN WS_POST_MODE CurrentMode
  )
{
  CHAR16 BuildDate[16];
  CHAR16 Version[16];
  CHAR16 VersionLine[48];
  INT32  Row;
  INT32  LogoRow;
  INT32  LogoColumn;
  INT32  MetadataColumn;
  INT32  TaglineRow;
  UINTN  PixelWidth;
  UINTN  PixelHeight;
  UINTN  LogoColumns;
  UINTN  ContentColumns;
  EFI_STATUS LogoStatus;

  (VOID)CurrentMode;
  PostDisplayInitPage ();
  UiRenderResetColor ();
  (VOID)UiRenderClearScreen ();
  PostDisplayDrawFrame (0, 0, mScreenCols - 1, mScreenRows - 2, WS_COLOR_ACCENT);

  PostDisplayWriteAt (1, 2, L"> Initial Screen", WS_COLOR_BRIGHT);
  UiRenderColor (WS_COLOR_ACCENT);
  UiRenderDrawHLine (4, 2, mScreenCols - 2, L'|', L'-', L'|');
  UiRenderResetColor ();

  Row = (mScreenRows >= 36) ? (mScreenRows - 23) / 2 : 6;
  if (Row < 5) {
    Row = 5;
  }
  LogoRow = Row;
  PixelWidth = 0;
  PixelHeight = 0;
  LogoColumns = 44;
  if (!EFI_ERROR (UiRendererGetGopResolution (&PixelWidth, &PixelHeight)) &&
      PixelWidth > 0 && PixelHeight > 0) {
    LogoColumns = ((UINTN)WS_UI_BANNER_WIDTH * (UINTN)mScreenCols +
                   PixelWidth - 1) / PixelWidth;
  }
  ContentColumns = LogoColumns + 6 + 26;
  LogoColumn = (mScreenCols > (INT32)ContentColumns)
                 ? (mScreenCols - (INT32)ContentColumns) / 2 : 2;
  MetadataColumn = LogoColumn + (INT32)LogoColumns + 6;

  PostDisplayGetBuildDate (BuildDate, sizeof (BuildDate));
  PostDisplayWriteAt (Row + 0, MetadataColumn, L"PLATFORM : PC", WS_COLOR_NORMAL);
  PostDisplayWriteAt (Row + 1, MetadataColumn, L"FIRMWARE : NA.FIRMWARE", WS_COLOR_NORMAL);
  PostDisplayGetVersion (Version, sizeof (Version));
  UnicodeSPrint (VersionLine, sizeof (VersionLine), L"VERSION  : %s", Version);
  PostDisplayWriteAt (Row + 2, MetadataColumn, VersionLine, WS_COLOR_NORMAL);
  PostDisplayWriteAt (Row + 3, MetadataColumn, L"BUILD    : ", WS_COLOR_NORMAL);
  PostDisplayWriteAt (Row + 3, MetadataColumn + 11, BuildDate, WS_COLOR_NORMAL);

  TaglineRow = LogoRow + 9;
  if (TaglineRow < mScreenRows - 8) {
    PostDisplayWriteAt (
      TaglineRow,
      (mScreenCols - UiRenderStrLen (L"Automatic hardware checks before Windows starts")) / 2,
      L"Automatic hardware checks before Windows starts",
      WS_COLOR_NORMAL
      );
  }
  PostDisplayWriteAt (
    mScreenRows - 3,
    mScreenCols - 17,
    L"F2: Diagnostic",
    WS_COLOR_DIM
    );

  LogoStatus = UiRendererDrawMonochromeBitmap (
                 mWsUiBannerBits,
                 WS_UI_BANNER_WIDTH,
                 WS_UI_BANNER_HEIGHT,
                 WS_UI_BANNER_STRIDE,
                 (UINTN)LogoColumn,
                 (UINTN)LogoRow,
                 0x00FFFFFF,
                 0x00000000
                 );
  if (EFI_ERROR (LogoStatus)) {
    PostDisplayWriteAt (LogoRow + 0, LogoColumn, L"  |\\", WS_COLOR_BRIGHT);
    PostDisplayWriteAt (LogoRow + 1, LogoColumn, L"  ||\\", WS_COLOR_BRIGHT);
    PostDisplayWriteAt (LogoRow + 2, LogoColumn, L"  || \\", WS_COLOR_BRIGHT);
    PostDisplayWriteAt (LogoRow + 3, LogoColumn, L"  ||  >", WS_COLOR_BRIGHT);
    PostDisplayWriteAt (LogoRow + 4, LogoColumn, L"  || /", WS_COLOR_BRIGHT);
    PostDisplayWriteAt (LogoRow + 5, LogoColumn, L"  ||/", WS_COLOR_BRIGHT);
    PostDisplayWriteAt (LogoRow + 6, LogoColumn, L"  |/", WS_COLOR_BRIGHT);
    PostDisplayWriteAt (LogoRow + 2, LogoColumn + 14, L"North Assembly", WS_COLOR_BRIGHT);
  }
  PostDisplayWriteAt (LogoRow + 4, LogoColumn + 14, L"NA.Firmware", WS_COLOR_NORMAL);
}

VOID
PostDisplayInitialScreen (
  VOID
  )
{
  CHAR16     BuildDate[16];
  CHAR16     Version[16];
  CHAR16     Line[96];
  INT32      LogoRow;
  INT32      LogoColumn;
  INT32      MetadataColumn;
  INT32      StatusRow;
  UINTN      PixelWidth;
  UINTN      PixelHeight;
  UINTN      LogoColumns;
  UINTN      ContentColumns;
  UINT64     AnimationStartUs;
  UINT64     AnimationDurationUs;
  EFI_STATUS LogoStatus;

  PostDisplayInitPage ();
  UiRenderResetColor ();
  (VOID)UiRenderClearScreen ();
  PostDisplayDrawFrame (0, 0, mScreenCols - 1, mScreenRows - 2, WS_COLOR_ACCENT);
  UiRenderColor (WS_COLOR_ACCENT);
  UiRenderDrawHLine (4, 2, mScreenCols - 2, L'|', L'-', L'|');
  UiRenderResetColor ();
  AnimationStartUs = PostGetTimeUs ();

  LogoRow = (mScreenRows >= 36) ? (mScreenRows - 23) / 2 : 6;
  if (LogoRow < 5) {
    LogoRow = 5;
  }
  PixelWidth = 0;
  PixelHeight = 0;
  LogoColumns = 44;
  if (!EFI_ERROR (UiRendererGetGopResolution (&PixelWidth, &PixelHeight)) &&
      PixelWidth > 0 && PixelHeight > 0) {
    LogoColumns = ((UINTN)WS_UI_BANNER_WIDTH * (UINTN)mScreenCols +
                   PixelWidth - 1) / PixelWidth;
  }
  ContentColumns = LogoColumns + 6 + 26;
  LogoColumn = (mScreenCols > (INT32)ContentColumns)
                 ? (mScreenCols - (INT32)ContentColumns) / 2 : 2;
  MetadataColumn = LogoColumn + (INT32)LogoColumns + 6;

  LogoStatus = UiRendererDrawMonochromeBitmap (
                 mWsUiBannerBits,
                 WS_UI_BANNER_WIDTH,
                 WS_UI_BANNER_HEIGHT,
                 WS_UI_BANNER_STRIDE,
                 (UINTN)LogoColumn,
                 (UINTN)LogoRow,
                 0x00FFFFFF,
                 0x00000000
                 );
  if (EFI_ERROR (LogoStatus)) {
    PostDisplayWriteScanline (LogoRow + 0, LogoColumn, L"  |\\", WS_COLOR_BRIGHT);
    PostDisplayWriteScanline (LogoRow + 1, LogoColumn, L"  ||\\", WS_COLOR_BRIGHT);
    PostDisplayWriteScanline (LogoRow + 2, LogoColumn, L"  || \\", WS_COLOR_BRIGHT);
    PostDisplayWriteScanline (LogoRow + 3, LogoColumn, L"  ||  >", WS_COLOR_BRIGHT);
    PostDisplayWriteScanline (LogoRow + 4, LogoColumn, L"  || /", WS_COLOR_BRIGHT);
    PostDisplayWriteScanline (LogoRow + 5, LogoColumn, L"  ||/", WS_COLOR_BRIGHT);
    PostDisplayWriteScanline (LogoRow + 6, LogoColumn, L"  |/", WS_COLOR_BRIGHT);
  }

  PostDisplayWriteScanline (1, 2, L"> Initial Screen", WS_COLOR_BRIGHT);
  PostDisplayWriteScanline (LogoRow + 2, LogoColumn + 14, L"North Assembly", WS_COLOR_BRIGHT);
  PostDisplayWriteScanline (LogoRow + 4, LogoColumn + 14, L"NA.Firmware", WS_COLOR_NORMAL);
  PostDisplayWriteScanline (LogoRow + 0, MetadataColumn, L"PLATFORM : PC", WS_COLOR_NORMAL);
  PostDisplayWriteScanline (LogoRow + 1, MetadataColumn, L"FIRMWARE : NA.FIRMWARE", WS_COLOR_NORMAL);
  PostDisplayGetVersion (Version, sizeof (Version));
  UnicodeSPrint (Line, sizeof (Line), L"VERSION  : %s", Version);
  PostDisplayWriteScanline (LogoRow + 2, MetadataColumn, Line, WS_COLOR_NORMAL);
  PostDisplayGetBuildDate (BuildDate, sizeof (BuildDate));
  UnicodeSPrint (Line, sizeof (Line), L"BUILD    : %s", BuildDate);
  PostDisplayWriteScanline (LogoRow + 3, MetadataColumn, Line, WS_COLOR_NORMAL);

  StatusRow = (mScreenRows >= 25) ? mScreenRows - 8 : mScreenRows - 5;
  PostDisplayWriteScanline (
    LogoRow + 9,
    (mScreenCols - UiRenderStrLen (L"Automatic hardware checks before Windows starts")) / 2,
    L"Automatic hardware checks before Windows starts",
    WS_COLOR_NORMAL
    );
  PostDisplayWriteScanline (
    StatusRow,
    (mScreenCols - UiRenderStrLen (L"DISPLAY READY  /  STARTING HARDWARE POST")) / 2,
    L"DISPLAY READY  /  STARTING HARDWARE POST",
    WS_COLOR_ACCENT
    );
  PostDisplayWriteScanline (
    StatusRow + 1,
    (mScreenCols - UiRenderStrLen (L"Diagnostics will report observed results only.")) / 2,
    L"Diagnostics will report observed results only.",
    WS_COLOR_MUTED
    );
  PostDisplayWriteScanline (mScreenRows - 3, mScreenCols - 17, L"F2: Diagnostic", WS_COLOR_DIM);

    PostDisplayDelay (200000);
    AnimationDurationUs = PostGetTimeUs () - AnimationStartUs;
    DEBUG ((
      DEBUG_INFO,
      "[NA] Initial screen scanline animation completed in %Lu us\n",
      AnimationDurationUs
      ));
}

VOID
PostDisplayDiagnosticHeader (
  IN CONST WS_POST_MANAGER_CONTEXT *Context
  )
{
  CHAR16 Line[WS_UI_MAX_TEXT];

  PostDisplayInitPage ();
  UiRenderResetColor ();
  (VOID)UiRenderClearScreen ();
  PostDisplayDrawFrame (1, 2, mScreenCols - 2, mScreenRows - 2, WS_COLOR_ACCENT);
  PostDisplayWriteAt (3, 3, L"UEFI SETUP UTILITY", WS_COLOR_BRIGHT);
  {
    CHAR16 Version[16];
    CHAR16 VersionLine[48];
    PostDisplayGetVersion (Version, sizeof (Version));
    UnicodeSPrint (VersionLine, sizeof (VersionLine), L"NA.FIRMWARE v%s", Version);
    PostDisplayWriteRight (3, mScreenCols - 4, VersionLine, WS_COLOR_NORMAL);
  }
  PostDisplayDrawRule (4);

  if (Context == NULL) {
    return;
  }

  UnicodeSPrint (
    Line,
    sizeof (Line),
    L"POST STATUS: %s",
    PostGetResultName (Context->OverallResult)
    );
  PostDisplayWriteAt (6, 4, Line, PostDisplayResultColor (Context->OverallResult));
  UnicodeSPrint (Line, sizeof (Line), L"CHECKS COMPLETED: %u", Context->Stats.StagesExecuted);
  PostDisplayWriteAt (8, 4, Line, WS_COLOR_NORMAL);
  PostDisplayWriteAt (10, 4, L"MAIN     ADVANCED     SECURITY     BOOT     SAVE & EXIT", WS_COLOR_ACCENT);
  PostDisplayWriteAt (mScreenRows - 3, 4, L"Arrow keys: Select     Enter: Open     Esc: Exit", WS_COLOR_NORMAL);
}

VOID
PostDisplayBurnInHeader (
  IN UINT8        CurrentRun,
  IN UINT8        TotalRuns,
  IN CONST CHAR16 *StageName
  )
{
  CHAR16 Line[WS_UI_MAX_TEXT];

  PostDisplayInitPage ();
  UiRenderResetColor ();
  (VOID)UiRenderClearScreen ();
  PostDisplayDrawFrame (1, 2, mScreenCols - 2, mScreenRows - 2, WS_COLOR_ACCENT);
  PostDisplayWriteAt (3, 3, L"NA.FIRMWARE / BURN-IN", WS_COLOR_BRIGHT);
  UnicodeSPrint (Line, sizeof (Line), L"RUN %02u / %02u", CurrentRun, TotalRuns);
  PostDisplayWriteAt (6, 4, Line, WS_COLOR_NORMAL);
  UnicodeSPrint (
    Line,
    sizeof (Line),
    L"STAGE: %s",
    StageName != NULL ? StageName : L"INITIALIZING"
    );
  PostDisplayWriteAt (8, 4, Line, WS_COLOR_ACCENT);
}

VOID
PostDisplayBurnInRunResult (
  IN UINT8          Run,
  IN UINT8          Total,
  IN WS_POST_RESULT Result,
  IN UINT64         DurationUs
  )
{
  CHAR16 Duration[32];
  CHAR16 Line[WS_UI_MAX_TEXT];
  INT32  Row;

  if (Run == 0 || Total == 0) {
    return;
  }

  PostDisplayFormatDuration (DurationUs, Duration, sizeof (Duration));
  UnicodeSPrint (
    Line,
    sizeof (Line),
    L"RUN %02u/%02u  %s  %s",
    Run,
    Total,
    PostDisplayResultLabel (Result),
    Duration
    );
  if (mScreenRows <= 10) {
    return;
  }

  Row = 10 + ((Run - 1) % (UINTN)((mScreenRows > 14) ? (mScreenRows - 14) : 1));
  PostDisplayWriteAt (Row, 4, Line, PostDisplayResultColor (Result));
}

VOID
PostDisplayBurnInSummary (
  IN CONST WS_POST_BURNIN_RESULT *Result
  )
{
  CHAR16 Line[WS_UI_MAX_TEXT];

  if (Result == NULL || mScreenRows < 5) {
    return;
  }

  UnicodeSPrint (
    Line,
    sizeof (Line),
    L"COMPLETE %u/%u  PASS %u  FAIL %u",
    Result->CompletedRuns,
    Result->RequestedRuns,
    Result->PassedRuns,
    Result->FailedRuns
    );
  PostDisplayWriteAt (mScreenRows - 5, 4, Line, WS_COLOR_BRIGHT);
}

VOID
PostDisplayErrorScreen (
  IN UINT8          PostCode,
  IN CONST CHAR16   *DeviceName,
  IN WS_POST_RESULT Result,
  IN CONST CHAR16   *Message
  )
{
  CHAR16 Line[WS_UI_MAX_TEXT];

  PostDisplayInitPage ();
  UiRenderResetColor ();
  (VOID)UiRenderClearScreen ();
  PostDisplayDrawFrame (1, 2, mScreenCols - 2, mScreenRows - 2, WS_COLOR_ERROR);
  PostDisplayWriteAt (4, 4, L"POST FAILURE", WS_COLOR_ERROR);
  UnicodeSPrint (Line, sizeof (Line), L"POST CODE: %02X", PostCode);
  PostDisplayWriteAt (7, 4, Line, WS_COLOR_NORMAL);
  PostDisplayWriteAt (
    9,
    4,
    DeviceName != NULL ? DeviceName : L"Unknown device",
    WS_COLOR_BRIGHT
    );
  PostDisplayWriteAt (
    11,
    4,
    Message != NULL ? Message : PostDisplayResultLabel (Result),
    WS_COLOR_NORMAL
    );
}

VOID
PostDisplayNoiseUpdate (
  IN CONST CHAR16 *Line
  )
{
  UINTN  Attribute;
  INT32  Row;

  if (Line == NULL || !mPostLive) {
    return;
  }

  PostDisplayCopyText (mNoiseLine, sizeof (mNoiseLine), Line);
  Row = (mScreenRows >= 26) ? (mScreenRows - 2) : (mScreenRows - 1);
  if (Row < 0 || Row >= mScreenRows) {
    return;
  }

  Attribute = (mCurrentStage >= 0 && mStageKnown[mCurrentStage] &&
               mStageResults[mCurrentStage] == PostResultError)
                ? WS_COLOR_ERROR : WS_COLOR_CYAN;
  PostDisplayWriteField (Row, 2, mScreenCols - 4, mNoiseLine, Attribute);
}
