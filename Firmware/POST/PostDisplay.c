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
#include "PostNvmeTelemetry.h"
#include "../Core/WSFirmwareCore.h"
#include "../UI/UiRenderer.h"
#include "../UI/UiTheme.h"
#include "../UI/UiBrandingData.h"
#include "../UI/UiSettings.h"

#define WS_UI_PAGE_COLUMNS       80
#define WS_UI_PAGE_ROWS          25
#define WS_UI_POST_GROUP_COUNT   8
#define WS_UI_MAX_TEXT           96
#define WS_UI_MEMORY_REGION_TILES 66
#define WS_UI_EVENT_CAPACITY     32
#define WS_UI_EVENT_TEXT_MAX     80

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
STATIC WS_POST_RESULT mStageResults[PostStageCount];
STATIC BOOLEAN       mStageKnown[PostStageCount];
STATIC BOOLEAN       mStageCompleted[PostStageCount];
STATIC UINT64         mStageDurations[PostStageCount];
STATIC CHAR16        mCurrentDetailLabel[WS_UI_MAX_TEXT];
STATIC CHAR16        mCurrentDetailValue[WS_UI_MAX_TEXT];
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
typedef struct {
  UINT64 TimestampUs;
  UINT8  PostCode;
  UINT8  Type;
  CHAR16 Detail[WS_UI_EVENT_TEXT_MAX];
} WS_UI_DASHBOARD_EVENT;
STATIC WS_UI_DASHBOARD_EVENT mDashboardEvents[WS_UI_EVENT_CAPACITY];
STATIC UINTN                 mDashboardEventHead;
STATIC UINTN                 mDashboardEventCount;
STATIC UINT64                mDashboardEventTotal;
STATIC UINT64                mDashboardStartUs;
STATIC UINTN         mActivityFrame;
STATIC BOOLEAN  mPerfExtended;
STATIC UINT64   mPerfLastTicks;
STATIC UINT64   mPerfExtension;
STATIC UINT64   mPerfCounterRange;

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
  mDashboardMode = (mScreenCols >= 140 && mScreenRows >= 42);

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
      L"POST COMPLETE",
      (Context != NULL) ? PostDisplayResultColor (Context->OverallResult) : WS_COLOR_BRIGHT
      );
    PostDisplayWriteAt (
      StatusRow + 2,
      mFrameLeft + 2,
      L"Press any key to continue...",
      WS_COLOR_NORMAL
      );
  } else {
    PostDisplayDrawLiveStatus (StatusRow, TRUE);
  }
}

typedef struct {
  EFI_STATUS Status;
  UINTN      DescriptorCount;
  UINTN      ShownCount;
  UINT8     Types[96];
  UINT64     Pages[96];
  EFI_PHYSICAL_ADDRESS Starts[96];
  UINT64     Attributes[96];
  UINT64     ConventionalPages;
  UINT64     LoaderPages;
  UINT64     BootServicesPages;
  UINT64     RuntimeServicesPages;
  UINT64     AcpiPages;
  UINT64     MmioPages;
  UINT64     ReservedPages;
} WS_UI_MEMORY_SNAPSHOT;
STATIC WS_UI_MEMORY_SNAPSHOT mDashboardMemorySnapshot;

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
  Map          = NULL;
  MapCapacity  = 0;
  MapSize      = 0;
  DescriptorSize = 0;
  DescriptorVersion = 0;
  Status       = EFI_BUFFER_TOO_SMALL;
  MapReady     = FALSE;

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
          Descriptor->NumberOfPages >
            (MAX_UINT64 - Descriptor->PhysicalStart) / EFI_PAGE_SIZE) {
        Status = EFI_COMPROMISED_DATA;
        break;
      }

      Snapshot->DescriptorCount++;
      if (Snapshot->ShownCount < ARRAY_SIZE (Snapshot->Types)) {
        Snapshot->Types[Snapshot->ShownCount] = (UINT8)Descriptor->Type;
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
UINTN
PostDisplayGetMemoryTypeColor (
  IN UINT8 Type
  )
{
  switch (Type) {
    case EfiConventionalMemory:
      return WS_COLOR_PASS;
    case EfiBootServicesCode:
    case EfiBootServicesData:
    case EfiLoaderCode:
    case EfiLoaderData:
      return WS_COLOR_ACCENT;
    case EfiRuntimeServicesCode:
    case EfiRuntimeServicesData:
      return WS_COLOR_WARN;
    default:
      return WS_COLOR_MUTED;
  }
}

STATIC
CONST CHAR16 *
PostDisplayGetMemoryTypeName (
  IN UINT8 Type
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
      L"POST RUNNING  |  %u/%u stages complete  |  CHECK: %s %c",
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
    Line,
    (mBiosVendor[0] != L'\0') ? WS_COLOR_NORMAL : WS_COLOR_MUTED
    );

  PostDisplayFillRow (2, 1, mScreenCols - 2, WS_COLOR_NORMAL);
  UnicodeSPrint (
    Metric,
    sizeof (Metric),
    (mCpuLogicalCount[0] != L'\0')
      ? L"CPU: %s logical" : L"CPU: probing",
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
  } else {
    UnicodeSPrint (Metric, sizeof (Metric), L"RAM: measuring");
  }
  PostDisplayDrawDashboardMetric (1, UiIconMemory, Metric, WS_COLOR_NORMAL);

  Status = UiRendererGetGopResolution (&Width, &Height);
  if (!EFI_ERROR (Status)) {
    UnicodeSPrint (Metric, sizeof (Metric), L"GOP: %ux%u", Width, Height);
  } else {
    UnicodeSPrint (Metric, sizeof (Metric), L"GOP: unavailable");
  }
  PostDisplayDrawDashboardMetric (2, UiIconGraphics, Metric, WS_COLOR_NORMAL);

  if (EFI_ERROR (PostDisplayGetProtocolCount (&gEfiBlockIoProtocolGuid, &BlockCount))) {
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
PostDisplayDrawDashboardMemory (
  IN CONST WS_UI_MEMORY_SNAPSHOT *Snapshot
  )
{
  UINTN   Index;
  INT32   Row;
  INT32   Column;
  CHAR16  Tile[12];
  CHAR16  Line[96];
  UINT64  ConventionalMb;
  UINT64  RegionBytes;
  UINTN   Selected;

  PostDisplayDrawDashboardPanel (1, 3, 65, mScreenRows - 3, L"UEFI MEMORY MAP");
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

  for (Index = 0; Index < Snapshot->ShownCount && Index < WS_UI_MEMORY_REGION_TILES; Index++) {
    Row = 6 + (INT32)(Index / 6);
    Column = 3 + (INT32)(Index % 6) * 10;
    UnicodeSPrint (
      Tile,
      sizeof (Tile),
      L"[%02u%c%03u]",
      Index + 1,
      PostDisplayGetMemoryTypeCode (Snapshot->Types[Index]),
      (Snapshot->Pages[Index] / 256 > 999)
        ? 999 : (UINTN)(Snapshot->Pages[Index] / 256)
      );
    PostDisplayWriteField (
      Row,
      Column,
      8,
      Tile,
      PostDisplayGetMemoryTypeColor (Snapshot->Types[Index])
      );
  }

  UnicodeSPrint (
    Line,
    sizeof (Line),
    L"Rendering %u of %u descriptors",
    (Snapshot->ShownCount < WS_UI_MEMORY_REGION_TILES)
      ? Snapshot->ShownCount : WS_UI_MEMORY_REGION_TILES,
    Snapshot->DescriptorCount
    );
  PostDisplayWriteField (18, 3, 58, Line, WS_COLOR_NORMAL);
  PostDisplayWriteField (
    19,
    3,
    58,
    L"C=Conventional B=Boot Services L=Loader",
    WS_COLOR_MUTED
    );
  PostDisplayWriteField (
    20,
    3,
    58,
    L"R=Runtime A=ACPI X=Other/Reserved",
    WS_COLOR_MUTED
    );
  PostDisplayWriteField (
    21,
    3,
    58,
    L"Tiles: first 66 descriptors; F3: first 96 details.",
    WS_COLOR_MUTED
    );

  ConventionalMb = Snapshot->ConventionalPages / 256;
  UnicodeSPrint (
    Line,
    sizeof (Line),
    L"Conventional available: %lu MiB",
    ConventionalMb
    );
  PostDisplayWriteField (22, 3, 58, Line, WS_COLOR_BRIGHT);
  UnicodeSPrint (
    Line,
    sizeof (Line),
    L"Conventional pages: %lu",
    Snapshot->ConventionalPages
    );
  PostDisplayWriteField (23, 3, 58, Line, WS_COLOR_NORMAL);
  UnicodeSPrint (Line, sizeof (Line), L"Loader: %lu MiB", Snapshot->LoaderPages / 256);
  PostDisplayWriteField (24, 3, 58, Line, WS_COLOR_NORMAL);
  UnicodeSPrint (Line, sizeof (Line), L"Boot services: %lu MiB", Snapshot->BootServicesPages / 256);
  PostDisplayWriteField (25, 3, 58, Line, WS_COLOR_NORMAL);
  UnicodeSPrint (Line, sizeof (Line), L"Runtime services: %lu MiB", Snapshot->RuntimeServicesPages / 256);
  PostDisplayWriteField (26, 3, 58, Line, WS_COLOR_NORMAL);
  UnicodeSPrint (Line, sizeof (Line), L"ACPI: %lu MiB", Snapshot->AcpiPages / 256);
  PostDisplayWriteField (27, 3, 58, Line, WS_COLOR_NORMAL);
  UnicodeSPrint (Line, sizeof (Line), L"MMIO: %lu MiB", Snapshot->MmioPages / 256);
  PostDisplayWriteField (28, 3, 58, Line, WS_COLOR_NORMAL);
  UnicodeSPrint (Line, sizeof (Line), L"Reserved / other: %lu MiB", Snapshot->ReservedPages / 256);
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
    Snapshot->DescriptorCount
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
  CHAR16         Line[96];
  STATIC CONST CHAR16 ActivityFrames[] = L"|/-\\";

  if (StageIndex >= PostStageCount) {
    return;
  }

  Result = mStageKnown[StageIndex] ? mStageResults[StageIndex] : PostResultNotPerformed;
  DurationUs = mStageDurations[StageIndex];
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
  if (mPostLive && mCurrentStage == (INT32)StageIndex &&
      !mStageCompleted[StageIndex]) {
    UnicodeSPrint (
      Line,
      sizeof (Line),
      L"%c %-12s CHECKING",
      ActivityFrames[mActivityFrame % (ARRAY_SIZE (ActivityFrames) - 1)],
      PostGetStageName ((WS_POST_STAGE)StageIndex)
      );
    PostDisplayWriteField (
      Row,
      Column,
      ColumnWidth - 2,
      Line,
      WS_COLOR_ACCENT
      );
    return;
  }

  if (DurationUs != 0 && DurationUs < 1000) {
    UnicodeSPrint (
      Line,
      sizeof (Line),
      L"%-14s %-4s %4lu us",
      PostGetStageName ((WS_POST_STAGE)StageIndex),
      PostDisplayResultLabel (Result),
      DurationUs
      );
  } else {
    UnicodeSPrint (
      Line,
      sizeof (Line),
      L"%-14s %-4s %4lu ms",
      PostGetStageName ((WS_POST_STAGE)StageIndex),
      PostDisplayResultLabel (Result),
      DurationUs / 1000
      );
  }
  PostDisplayWriteField (
    Row,
    TextColumn,
    ColumnWidth - 2 - (TextColumn - Column),
    Line,
    PostDisplayResultColor (Result)
    );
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
  WS_UI_DASHBOARD_EVENT   *Event;
  CHAR16                  Line[192];
  CHAR16                  Title[64];

  //
  // Keep the ring-buffer view safe even if state is corrupted or partially
  // initialized. The event total is monotonic, but never trust subtraction
  // when displaying diagnostics.
  //
  Count = mDashboardEventCount;
  if (Count > WS_UI_EVENT_CAPACITY) {
    Count = WS_UI_EVENT_CAPACITY;
  }

  UnicodeSPrint (
    Title,
    sizeof (Title),
    L"POST EVENT LOG (%u/%u, DROPPED %Lu)",
    Count,
    WS_UI_EVENT_CAPACITY,
    (mDashboardEventTotal >= Count)
      ? (mDashboardEventTotal - Count)
      : 0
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
    ElapsedUs = (Event->TimestampUs >= mDashboardStartUs)
                  ? Event->TimestampUs - mDashboardStartUs
                  : 0;
    Minutes = (UINTN)(ElapsedUs / 60000000);
    Seconds = (UINTN)((ElapsedUs / 1000000) % 60);
    Milliseconds = (UINTN)((ElapsedUs / 1000) % 1000);
    UnicodeSPrint (
      Line,
      sizeof (Line),
      L"%02u:%02u.%03u %-15s %s",
      Minutes,
      Seconds,
      Milliseconds,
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

  FieldWidth = Right - Left - 1;
  if (Graphics) {
    PostDisplayDrawDashboardPanel (Left, 3, Right, 11, L"GRAPHICS / GOP");
    Status = UiRendererGetGopResolution (&Width, &Height);
    if (EFI_ERROR (Status)) {
      PostDisplayWriteField (
        5,
        Left + 2,
        FieldWidth,
        L"Graphics Output: unavailable",
        WS_COLOR_WARN
        );
    } else {
      UnicodeSPrint (Line, sizeof (Line), L"Framebuffer: %u x %u", Width, Height);
      PostDisplayWriteField (5, Left + 2, FieldWidth, Line, WS_COLOR_NORMAL);
    }
    UnicodeSPrint (
      Line,
      sizeof (Line),
      L"PCI adapter: %s",
      (mGpuPciIdentity[0] != L'\0') ? mGpuPciIdentity : L"not reported"
      );
    PostDisplayWriteField (6, Left + 2, FieldWidth, Line, WS_COLOR_NORMAL);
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
    (mCpuBrand[0] != L'\0') ? mCpuBrand : L"Processor identity: not reported",
    WS_COLOR_NORMAL
    );
  UnicodeSPrint (
    Line,
    sizeof (Line),
    L"Family %s  Model %s  Stepping %s",
    (mCpuFamily[0] != L'\0') ? mCpuFamily : L"N/A",
    (mCpuModel[0] != L'\0') ? mCpuModel : L"N/A",
    (mCpuStepping[0] != L'\0') ? mCpuStepping : L"N/A"
    );
  PostDisplayWriteField (6, Left + 2, FieldWidth, Line, WS_COLOR_NORMAL);
  UnicodeSPrint (
    Line,
    sizeof (Line),
    L"Logical processors: %s",
    (mCpuLogicalCount[0] != L'\0') ? mCpuLogicalCount : L"N/A"
    );
  PostDisplayWriteField (7, Left + 2, FieldWidth, Line, WS_COLOR_NORMAL);
  PostDisplayWriteField (
    8,
    Left + 2,
    FieldWidth,
    (mCpuCoreCount[0] != L'\0') ? mCpuCoreCount : L"Core count: N/A",
    WS_COLOR_MUTED
    );
  PostDisplayWriteField (
    9,
    Left + 2,
    FieldWidth,
    (mCpuReportedMhz[0] != L'\0') ? mCpuReportedMhz : L"SMBIOS speed: N/A",
    WS_COLOR_NORMAL
    );
  (VOID)UiRendererDrawIcon (UiIconTemperature, (UINTN)(Left + 2), 10);
  UnicodeSPrint (
    Line,
    sizeof (Line),
    L"%s | CPU load / temperature: N/A",
    (mCpuAvx2[0] != L'\0') ? mCpuAvx2 : L"AVX2: N/A"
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

  PostDisplayDrawDashboardPanel (Left, 12, Right, 19, L"UEFI DEVICE PROTOCOLS");
  if (mPciScanComplete) {
    UnicodeSPrint (
      Line,
      sizeof (Line),
      L"PCI %u devices / %u read errors",
      mPciDeviceCount,
      mPciReadErrors
      );
  } else {
    UnicodeSPrint (Line, sizeof (Line), L"PCI scan: %s", mPciScanActive ? L"RUNNING" : L"WAITING");
  }
  PostDisplayWriteField (13, Left + 2, Right - Left - 1, Line, WS_COLOR_ACCENT);

  for (Index = 0; Index < ARRAY_SIZE (mPciDeviceLines); Index++) {
    if (mPciDeviceLines[Index][0] != L'\0') {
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

  Status = PostDisplayGetProtocolCount (&gEfiBlockIoProtocolGuid, &Count);
  if (EFI_ERROR (Status)) {
    UnicodeSPrint (Line, sizeof (Line), L"B:ERR");
  } else {
    UnicodeSPrint (Line, sizeof (Line), L"B:%u", Count);
  }
  (VOID)UiRendererDrawIcon (UiIconHdd, (UINTN)(Left + 2), 17);
  PostDisplayWriteField (17, Left + 5, 8, Line, WS_COLOR_NORMAL);

  Status = PostDisplayGetProtocolCount (&gEfiUsbIoProtocolGuid, &Count);
  if (EFI_ERROR (Status)) {
    UnicodeSPrint (Line, sizeof (Line), L"U:ERR");
  } else {
    UnicodeSPrint (Line, sizeof (Line), L"U:%u", Count);
  }
  (VOID)UiRendererDrawIcon (UiIconUsb, (UINTN)(Left + 14), 17);
  PostDisplayWriteField (17, Left + 17, 7, Line, WS_COLOR_NORMAL);

  Status = PostDisplayGetProtocolCount (&gEfiSimpleNetworkProtocolGuid, &Count);
  if (EFI_ERROR (Status)) {
    UnicodeSPrint (Line, sizeof (Line), L"N:ERR");
  } else {
    UnicodeSPrint (Line, sizeof (Line), L"N:%u", Count);
  }
  PostDisplayWriteField (17, Left + 26, 8, Line, WS_COLOR_NORMAL);

  UnicodeSPrint (
    Line,
    sizeof (Line),
    mPciScanComplete ? L"SATA %u" : L"SATA --",
    mSataControllerCount
    );
  (VOID)UiRendererDrawIcon (UiIconSata, (UINTN)(Left + 2), 18);
  PostDisplayWriteField (18, Left + 5, 10, Line, WS_COLOR_NORMAL);
  UnicodeSPrint (
    Line,
    sizeof (Line),
    mPciScanComplete ? L"NVMe %u" : L"NVMe --",
    mNvmeControllerCount
    );
  (VOID)UiRendererDrawIcon (UiIconSsd, (UINTN)(Left + 16), 18);
  PostDisplayWriteField (18, Left + 19, 11, Line, WS_COLOR_NORMAL);
  UnicodeSPrint (
    Line,
    sizeof (Line),
    mPciScanComplete ? L"USB HC %u" : L"USB HC --",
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

  ElapsedUs = (Event->TimestampUs >= mDashboardStartUs)
                ? Event->TimestampUs - mDashboardStartUs
                : 0;
  DEBUG ((
    DEBUG_INFO,
    "[NA] POST event clock: %s +%Lu us\n",
    PostEventTypeName (Event->Type),
    ElapsedUs
    ));

  Entry = &mDashboardEvents[mDashboardEventHead];
  Entry->TimestampUs = Event->TimestampUs;
  Entry->PostCode = Event->PostCode;
  Entry->Type = (UINT8)Event->Type;
  PostDisplayCopyText (Entry->Detail, sizeof (Entry->Detail), Event->Detail);

  mDashboardEventHead = (mDashboardEventHead + 1) % WS_UI_EVENT_CAPACITY;
  if (mDashboardEventCount < WS_UI_EVENT_CAPACITY) {
    mDashboardEventCount++;
  }
  if (mDashboardEventTotal < MAX_UINT64) {
    mDashboardEventTotal++;
  }

  if (mDashboardMode && mPostLive) {
    PostDisplayDrawDashboardLogs ();
  }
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
  UINTN                   Rendered;
  UINTN                   Start;
  UINTN                   End;
  UINTN                   Minutes;
  UINTN                   Seconds;
  UINTN                   Milliseconds;
  UINT64                  ElapsedUs;
  UINT64                  RegionBytes;
  INT32                   Row;
  CHAR16                  Line[192];
  CHAR16                  Title[72];
  CHAR16                  SecureBoot[32];
  CHAR16                  SetupMode[32];
  CHAR16                  Tpm2[32];
  INT16                   MinimumTemperatureC;
  INT16                   MaximumTemperatureC;
  UINTN                   TemperatureControllersRead;
  UINTN                   TemperatureControllersFailed;
  WS_UI_DASHBOARD_EVENT   *Event;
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
      PostDisplayWriteField (
        4,
        4,
        mScreenCols - 9,
        L"F4 cycles the filter. Retained events are ordered oldest to newest.",
        WS_COLOR_MUTED
        );
      Count = mDashboardEventCount;
      if (Count > WS_UI_EVENT_CAPACITY) {
        Count = WS_UI_EVENT_CAPACITY;
      }
      Start = (mDashboardEventHead + WS_UI_EVENT_CAPACITY - Count) %
              WS_UI_EVENT_CAPACITY;
      Rendered = 0;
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
        Rendered++;
      }

      Start = (Rendered > 15) ? Rendered - 15 : 0;
      End = 0;
      Rendered = 0;
      for (Index = 0; Index < Count; Index++) {
        Slot = (mDashboardEventHead + WS_UI_EVENT_CAPACITY - Count + Index) %
               WS_UI_EVENT_CAPACITY;
        Event = &mDashboardEvents[Slot];
        if (mDashboardLogFilter == 1 &&
            Event->Type != PostEventWarning &&
            Event->Type != PostEventError) {
          continue;
        }
        if (mDashboardLogFilter == 2 && Event->Type != PostEventError) {
          continue;
        }
        if (Rendered++ < Start) {
          continue;
        }
        if (End >= 15) {
          break;
        }
        ElapsedUs = (Event->TimestampUs >= mDashboardStartUs)
                      ? Event->TimestampUs - mDashboardStartUs : 0;
        Minutes = (UINTN)(ElapsedUs / 60000000);
        Seconds = (UINTN)((ElapsedUs / 1000000) % 60);
        Milliseconds = (UINTN)((ElapsedUs / 1000) % 1000);
        UnicodeSPrint (
          Line,
          sizeof (Line),
          L"%02u:%02u.%03u %-15s %s",
          Minutes,
          Seconds,
          Milliseconds,
          PostEventTypeName ((WS_POST_EVENT_TYPE)Event->Type),
          Event->Detail
          );
        Row = 6 + (INT32)End;
        PostDisplayWriteField (
          Row,
          4,
          mScreenCols - 9,
          Line,
          (Event->Type == PostEventError) ? WS_COLOR_ERROR :
          (Event->Type == PostEventWarning) ? WS_COLOR_WARN : WS_COLOR_NORMAL
          );
        End++;
      }
      if (End == 0) {
        PostDisplayWriteField (6, 4, mScreenCols - 9, L"No events match this filter.", WS_COLOR_MUTED);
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
  UINTN                   CompletedStages;
  UINTN                   TotalStages;
  UINTN                   ProgressPercent;
  INT32                   ProgressWidth;
  INT32                   ProgressColumn;
  UINTN                   ProgressIndex;
  STATIC CONST CHAR16     ActivityFrames[] = L"|/-\\";

  if (Context != NULL) {
    mDashboardOverallResult = Context->OverallResult;
    mDashboardResultKnown = TRUE;
  }

  //
  // The full dashboard is a fixed two-column composition with its right
  // pane starting at column 67. Do not calculate negative pane widths or
  // let that layout overlap on 80-column firmware consoles.
  //
  if (mScreenCols < 100 || mScreenRows < 30) {
    UINTN  Index;
    UINTN  VisibleStages;
    CHAR16 Line[128];
    CHAR16 Version[16];

    Status = PostDisplayGetMemorySnapshot (&Snapshot);
    if (EFI_ERROR (Status)) {
      Snapshot.Status = Status;
    }
    CopyMem (&mDashboardMemorySnapshot, &Snapshot, sizeof (Snapshot));

    UiRenderResetColor ();
    (VOID)UiRenderClearScreen ();
    PostDisplayGetVersion (Version, sizeof (Version));

    //
    // Compact, information-dense console layout. Keep the footer reserved
    // and never let the stage list overwrite platform telemetry or controls.
    //
    PostDisplayWriteAt (0, 1, L"NORTH ASSEMBLY  /  NA.FIRMWARE", WS_COLOR_BRIGHT);
    UnicodeSPrint (
      Line, sizeof (Line), L"POST DIAGNOSTIC SYSTEM  |  BUILD %s",
      Version
      );
    PostDisplayWriteAt (1, 1, Line, WS_COLOR_ACCENT);
    PostDisplayWriteAt (
      2, 1,
      L"============================================================================",
      WS_COLOR_DIM
      );

    //
    // Compact animated progress strip. Percentages are derived from recorded
    // stage completion, never from animation frames or estimated time.
    //
    CompletedStages = 0;
    TotalStages = (Context != NULL && Context->StageCount != 0)
                    ? Context->StageCount : PostStageCount;
    for (ProgressIndex = 0; ProgressIndex < PostStageCount; ProgressIndex++) {
      if (mStageCompleted[ProgressIndex]) {
        CompletedStages++;
      }
    }
    if (Context != NULL) {
      CompletedStages = Context->Stats.StagesExecuted;
    }
    if (TotalStages == 0) {
      ProgressPercent = 0;
    } else {
      ProgressPercent = (CompletedStages >= TotalStages)
                          ? 100 : (CompletedStages * 100) / TotalStages;
    }
    ProgressWidth = mScreenCols - 8;
    if (ProgressWidth > 68) {
      ProgressWidth = 68;
    }
    if (ProgressWidth >= 8 && mScreenRows > 15) {
      ProgressColumn = (mScreenCols - ProgressWidth) / 2;
      UiRenderDrawProgressBar (
        3,
        ProgressColumn,
        ProgressWidth,
        (UINT8)ProgressPercent
        );
      UnicodeSPrint (
        Line,
        sizeof (Line),
        L"%c  POST PROGRESS  %u%%  |  %u/%u STAGES",
        ActivityFrames[mActivityFrame % (ARRAY_SIZE (ActivityFrames) - 1)],
        ProgressPercent,
        CompletedStages,
        TotalStages
        );
      PostDisplayFillRow (4, 0, mScreenCols - 1, WS_COLOR_NORMAL);
      PostDisplayWriteAt (
        4,
        (mScreenCols - (INT32)UiRenderStrLen (Line)) / 2,
        Line,
        Final ? WS_COLOR_BRIGHT : WS_COLOR_ACCENT
        );
      if (ProgressWidth >= 12 && mScreenRows > 6) {
        INT32 SweepWidth;
        INT32 SweepOffset;

        SweepWidth = (ProgressWidth >= 18) ? 9 : 3;
        SweepOffset = (INT32)(
          (mActivityFrame % (UINTN)(ProgressWidth - SweepWidth + 1))
          );
        PostDisplayFillRow (
          5, ProgressColumn, ProgressColumn + ProgressWidth - 1,
          WS_COLOR_NORMAL
          );
        if (UiRenderSetCursor (ProgressColumn + SweepOffset, 5)) {
          UiRenderColor (WS_COLOR_ACCENT);
          UiRenderRepeatChar (L'=', SweepWidth);
          UiRenderResetColor ();
        }
      }
    }

    if (Context != NULL) {
      UnicodeSPrint (
        Line, sizeof (Line), L"STATE: %-10s  RESULT: %-8s  STAGES: %u/%u",
        Final ? L"COMPLETE" : L"RUNNING",
        PostDisplayDashboardResultLabel (Context->OverallResult),
        Context->Stats.StagesExecuted,
        Context->StageCount
        );
    } else {
      UnicodeSPrint (
        Line, sizeof (Line), L"STATE: %-10s  RESULT: %-8s",
        Final ? L"COMPLETE" : L"RUNNING",
        mDashboardResultKnown
          ? PostDisplayDashboardResultLabel (mDashboardOverallResult) : L"N/A"
        );
    }
    PostDisplayWriteAt (
      4, 1, Line,
      (Context != NULL)
        ? PostDisplayResultColor (Context->OverallResult)
        : (mDashboardResultKnown
            ? PostDisplayResultColor (mDashboardOverallResult)
            : (Final ? WS_COLOR_WARN : WS_COLOR_BRIGHT))
      );

    UnicodeSPrint (
      Line, sizeof (Line), L"PLATFORM  %s",
      (mPlatformName[0] != L'\0') ? mPlatformName : L"Platform information unavailable"
      );
    PostDisplayWriteAt (5, 1, Line, WS_COLOR_NORMAL);

    UnicodeSPrint (
      Line, sizeof (Line), L"CPU       %s",
      (mCpuBrand[0] != L'\0') ? mCpuBrand : L"Not reported"
      );
    PostDisplayWriteAt (6, 1, Line, WS_COLOR_NORMAL);

    UnicodeSPrint (
      Line, sizeof (Line), L"GPU PCI   %s",
      (mGpuPciIdentity[0] != L'\0') ? mGpuPciIdentity : L"Not reported"
      );
    PostDisplayWriteAt (7, 1, Line, WS_COLOR_NORMAL);

    UnicodeSPrint (
      Line, sizeof (Line), L"FIRMWARE  %s %s",
      (mBiosVendor[0] != L'\0') ? mBiosVendor : L"Vendor N/A",
      (mBiosVersion[0] != L'\0') ? mBiosVersion : L"Version N/A"
      );
    PostDisplayWriteAt (8, 1, Line, WS_COLOR_NORMAL);

    if (!EFI_ERROR (Snapshot.Status)) {
      UnicodeSPrint (
        Line, sizeof (Line), L"MEMORY    %Lu MiB conventional  |  %u descriptors",
        Snapshot.ConventionalPages / 256,
        Snapshot.DescriptorCount
        );
      PostDisplayWriteAt (9, 1, Line, WS_COLOR_NORMAL);
    } else {
      UnicodeSPrint (Line, sizeof (Line), L"MEMORY MAP  %r", Snapshot.Status);
      PostDisplayWriteAt (9, 1, Line, WS_COLOR_WARN);
    }

    UnicodeSPrint (
      Line, sizeof (Line), L"BOOT ORDER  %s",
      (mBootOrderSummary[0] != L'\0') ? mBootOrderSummary : L"Not reported"
      );
    PostDisplayWriteAt (10, 1, Line, WS_COLOR_NORMAL);

    PostDisplayWriteAt (
      11, 1,
      L"----------------------------------------------------------------------------",
      WS_COLOR_DIM
      );
    PostDisplayWriteAt (12, 1, L"POST SEQUENCE  /  STAGE RESULTS", WS_COLOR_ACCENT);

    VisibleStages = (Context != NULL) ? Context->StageCount : 0;
    // Reserve the third-last row for the animated active-check indicator.
    if (mScreenRows > 16) {
      if (VisibleStages > (UINTN)(mScreenRows - 16)) {
        VisibleStages = (UINTN)(mScreenRows - 16);
      }
    } else {
      VisibleStages = 0;
    }

    for (Index = 0; Index < VisibleStages; Index++) {
      if (mPostLive &&
          mCurrentStage == (INT32)Context->Stages[Index].Stage) {
        UnicodeSPrint (
          Line, sizeof (Line), L"  %02u  %c %-18s  CHECKING",
          Index + 1,
          ActivityFrames[mActivityFrame % (ARRAY_SIZE (ActivityFrames) - 1)],
          PostGetStageName (Context->Stages[Index].Stage)
          );
        PostDisplayWriteAt (
          13 + (INT32)Index, 1, Line, WS_COLOR_ACCENT
          );
      } else {
        UnicodeSPrint (
          Line, sizeof (Line), L"  %02u    %-18s  %s",
          Index + 1,
          PostGetStageName (Context->Stages[Index].Stage),
          PostDisplayResultLabel (Context->Stages[Index].Result)
          );
        PostDisplayWriteAt (
          13 + (INT32)Index, 1, Line,
          PostDisplayResultColor (Context->Stages[Index].Result)
          );
      }
    }

    if (Context != NULL && VisibleStages < Context->StageCount &&
        mScreenRows >= 18) {
      UnicodeSPrint (
        Line, sizeof (Line), L"  ... %u additional stages omitted",
        Context->StageCount - VisibleStages
        );
      PostDisplayWriteAt (
        mScreenRows - 2, 1, Line, WS_COLOR_DIM
        );
    }

    PostDisplayWriteAt (
      mScreenRows - 1, 1,
      L"F2 DIAGNOSTICS   F3 DETAILS   ESC EXIT",
      WS_COLOR_ACCENT
      );
    DEBUG ((
      DEBUG_INFO,
      "[NA] Compact POST dashboard rendered: %dx%d; memory-status=%r; visible-stages=%u\n",
      mScreenCols,
      mScreenRows,
      Snapshot.Status,
      VisibleStages
      ));
    return;
  }

  RightBound = mScreenCols - 2;
  RightWidth = RightBound - 67 + 1;
  LeftWidth = RightWidth / 2;
  CpuLeft = 67;
  CpuRight = CpuLeft + LeftWidth - 1;
  GpuLeft = CpuRight + 2;
  GpuRight = RightBound;

  Status = PostDisplayGetMemorySnapshot (&Snapshot);
  if (EFI_ERROR (Status)) {
    Snapshot.Status = Status;
  }
  CopyMem (&mDashboardMemorySnapshot, &Snapshot, sizeof (Snapshot));
  PostDisplayDrawDashboardHeader (Final, Context);
  PostDisplayDrawDashboardMemory (&Snapshot);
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
  DEBUG ((
    DEBUG_INFO,
    "[NA] POST dashboard memory tiles: visible=%u total=%u\n",
    (Snapshot.ShownCount < WS_UI_MEMORY_REGION_TILES)
      ? Snapshot.ShownCount : WS_UI_MEMORY_REGION_TILES,
    Snapshot.DescriptorCount
    ));
  DEBUG ((
    DEBUG_INFO,
    "[NA] POST memory map MiB: conventional=%Lu loader=%Lu boot-services=%Lu runtime=%Lu acpi=%Lu mmio=%Lu reserved=%Lu\n",
    Snapshot.ConventionalPages / 256,
    Snapshot.LoaderPages / 256,
    Snapshot.BootServicesPages / 256,
    Snapshot.RuntimeServicesPages / 256,
    Snapshot.AcpiPages / 256,
    Snapshot.MmioPages / 256,
    Snapshot.ReservedPages / 256
    ));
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
  UINTN  Index;
  UINTN  CompletedStages;
  UINTN  ProgressPercent;
  INT32  ProgressWidth;
  INT32  ProgressColumn;
  CHAR16 Line[128];
  STATIC CONST CHAR16 ActivityFrames[] = L"|/-\\";

  //
  // Compact mode uses a different row map; update its live status in place
  // instead of drawing the wide dashboard header over the compact layout.
  //
  if (mScreenCols < 100 || mScreenRows < 30) {
    CompletedStages = 0;
    for (Index = 0; Index < PostStageCount; Index++) {
      if (mStageCompleted[Index]) {
        CompletedStages++;
      }
    }
    ProgressPercent = (PostStageCount == 0) ? 0 :
                      ((CompletedStages >= PostStageCount)
                        ? 100 : (CompletedStages * 100) / PostStageCount);
    ProgressWidth = mScreenCols - 8;
    if (ProgressWidth > 68) {
      ProgressWidth = 68;
    }
    if (ProgressWidth >= 8 && mScreenRows > 15) {
      ProgressColumn = (mScreenCols - ProgressWidth) / 2;
      PostDisplayFillRow (3, ProgressColumn, ProgressColumn + ProgressWidth - 1, WS_COLOR_NORMAL);
      UiRenderDrawProgressBar (
        3,
        ProgressColumn,
        ProgressWidth,
        (UINT8)ProgressPercent
        );
      UnicodeSPrint (
        Line,
        sizeof (Line),
        L"%c  POST PROGRESS  %u%%  |  %u/%u STAGES",
        ActivityFrames[mActivityFrame % (ARRAY_SIZE (ActivityFrames) - 1)],
        ProgressPercent,
        CompletedStages,
        PostStageCount
        );
      PostDisplayFillRow (4, 0, mScreenCols - 1, WS_COLOR_NORMAL);
      PostDisplayWriteAt (
        4,
        (mScreenCols - (INT32)UiRenderStrLen (Line)) / 2,
        Line,
        WS_COLOR_ACCENT
        );
      if (ProgressWidth >= 12 && mScreenRows > 6) {
        INT32 SweepWidth;
        INT32 SweepOffset;

        SweepWidth = (ProgressWidth >= 18) ? 9 : 3;
        SweepOffset = (INT32)(
          (mActivityFrame % (UINTN)(ProgressWidth - SweepWidth + 1))
          );
        PostDisplayFillRow (
          5, ProgressColumn, ProgressColumn + ProgressWidth - 1,
          WS_COLOR_NORMAL
          );
        if (UiRenderSetCursor (ProgressColumn + SweepOffset, 5)) {
          UiRenderColor (WS_COLOR_ACCENT);
          UiRenderRepeatChar (L'=', SweepWidth);
          UiRenderResetColor ();
        }
      }
    }
    if (mCurrentStage >= 0 && mCurrentStage < PostStageCount && mScreenRows > 14) {
      UnicodeSPrint (
        Line,
        sizeof (Line),
        L"ACTIVE CHECK  %c  %s",
        ActivityFrames[mActivityFrame % (ARRAY_SIZE (ActivityFrames) - 1)],
        PostGetStageName ((WS_POST_STAGE)mCurrentStage)
        );
      PostDisplayWriteAt (mScreenRows - 3, 1, Line, WS_COLOR_ACCENT);
    }
    return;
  }

  PostDisplayDrawDashboardHeader (FALSE, NULL);
  if (mCurrentStage >= 0 && mCurrentStage < PostStageCount) {
    PostDisplayDrawDashboardStage ((UINTN)mCurrentStage, NULL);
  }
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
  mDashboardEventHead = 0;
  mDashboardEventCount = 0;
  mDashboardEventTotal = 0;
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
  mCurrentStage = -1;
  PostDisplayDrawPostPage (FALSE, NULL);
}

VOID
PostDisplayStageHeader (
  IN UINT8        StageNumber,
  IN CONST CHAR16 *Name,
  IN UINT8        PostCode
  )
{
  UINTN Frame;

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
      PostDisplayRefreshDashboard ();
    } else {
      PostDisplayDrawLiveStatus (mFrameTop + 12, FALSE);
    }

    for (Frame = 0; Frame < 3; Frame++) {
      mActivityFrame++;
      if (mDashboardMode) {
        PostDisplayRefreshDashboard ();
      } else {
        PostDisplayDrawLiveStatus (mFrameTop + 12, FALSE);
      }
      if (gBS != NULL && gBS->Stall != NULL) {
        gBS->Stall (100000);
      }
    }
  }
}

VOID
PostDisplayDetail (
  IN CONST CHAR16 *Label,
  IN CONST CHAR16 *Value
  )
{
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
    PostDisplayRefreshLive ();
    if (mDashboardMode && Label != NULL) {
      INT32 RightBound;
      INT32 RightWidth;
      INT32 LeftWidth;

      RightBound = mScreenCols - 2;
      RightWidth = RightBound - 67 + 1;
      LeftWidth = RightWidth / 2;
      if (StrCmp (Label, L"Brand") == 0 ||
          StrCmp (Label, L"Logical CPUs") == 0 ||
          StrCmp (Label, L"Family") == 0 ||
          StrCmp (Label, L"Model") == 0 ||
          StrCmp (Label, L"Stepping") == 0 ||
          StrCmp (Label, L"AVX2") == 0 ||
          StrCmp (Label, L"CPU Cores") == 0 ||
          StrCmp (Label, L"CPU Speed (MHz)") == 0) {
        PostDisplayDrawDashboardDevices (67, 67 + LeftWidth - 1, FALSE);
      }
      if (StrCmp (Label, L"SMBIOS Memory") == 0) {
        PostDisplayDrawDashboardMemory (&mDashboardMemorySnapshot);
      }
      if (StrCmp (Label, L"Platform") == 0 ||
          StrCmp (Label, L"BIOS Vendor") == 0 ||
          StrCmp (Label, L"BIOS Version") == 0) {
        PostDisplayDrawDashboardHeader (FALSE, NULL);
      }
      PostDisplayDrawDashboardFooter ();
    }
  }
}

VOID
PostDisplayDetailInt (
  IN CONST CHAR16 *Label,
  IN UINT64       Value
  )
{
  CHAR16 Text[24];

  UnicodeSPrint (Text, sizeof (Text), L"%Lu", Value);
  PostDisplayDetail (Label, Text);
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
      PostDisplayDrawDashboardStage (StageNumber, NULL);
      PostDisplayDrawDashboardLogs ();
      PostDisplayRefreshDashboard ();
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

  //
  // Keep setup usable on low-resolution GOP modes. The full split-pane
  // layout assumes at least 64 columns and 22 rows; smaller modes get a
  // clipped, single-column page instead of drawing panels off-screen.
  //
  if (mScreenCols < 100 || mScreenRows < 22) {
    PostDisplayWriteAt (0, 1, L"NA.FIRMWARE SETUP", WS_COLOR_BRIGHT);
    PostDisplayWriteAt (2, 1, Pages[Page], WS_COLOR_ACCENT);

    switch (Page) {
      case 0:
        PostDisplayWriteAt (4, 1, L"CPU:", WS_COLOR_NORMAL);
        PostDisplayWriteAt (4, 7, CpuDetail, WS_COLOR_BRIGHT);
        PostDisplayWriteAt (5, 1, L"Memory:", WS_COLOR_NORMAL);
        PostDisplayWriteAt (5, 9, MemoryDetail, WS_COLOR_BRIGHT);
        UnicodeSPrint (Line, sizeof (Line), L"Version: %s", Version);
        PostDisplayWriteAt (6, 1, Line, WS_COLOR_BRIGHT);
        break;

      case 1:
        UnicodeSPrint (Line, sizeof (Line), L"POST mode: %s", PostModes[DefaultMode]);
        PostDisplayWriteAt (4, 1, Line, WS_COLOR_BRIGHT);
        UnicodeSPrint (Line, sizeof (Line), L"Continue delay: %u sec", ContinueSeconds);
        PostDisplayWriteAt (5, 1, Line, WS_COLOR_BRIGHT);
        PostDisplayWriteAt (7, 1, L"Diagnostics are read-only.", WS_COLOR_NORMAL);
        break;

      case 2:
        PostDisplayReadSecurityState (
          SecureBoot, sizeof (SecureBoot),
          SetupMode, sizeof (SetupMode),
          Tpm2, sizeof (Tpm2)
          );
        UnicodeSPrint (Line, sizeof (Line), L"Secure Boot: %s", SecureBoot);
        PostDisplayWriteAt (4, 1, Line, WS_COLOR_BRIGHT);
        UnicodeSPrint (Line, sizeof (Line), L"Setup Mode: %s", SetupMode);
        PostDisplayWriteAt (5, 1, Line, WS_COLOR_BRIGHT);
        UnicodeSPrint (Line, sizeof (Line), L"TPM 2.0: %s", Tpm2);
        PostDisplayWriteAt (6, 1, Line, WS_COLOR_BRIGHT);
        break;

      case 3:
        PostDisplayWriteAt (4, 1, L"Boot options:", WS_COLOR_NORMAL);
        PostDisplayWriteAt (5, 1, BootDetail, WS_COLOR_BRIGHT);
        UnicodeSPrint (Line, sizeof (Line), L"POST mode: %s", PostModes[DefaultMode]);
        PostDisplayWriteAt (7, 1, Line, WS_COLOR_BRIGHT);
        break;

      default:
        PostDisplayWriteAt (4, 1, L"Settings are read-only.", WS_COLOR_NORMAL);
        PostDisplayWriteAt (5, 1, L"No firmware variables will be changed.", WS_COLOR_NORMAL);
        break;
    }

    PostDisplayWriteAt (
      mScreenRows - 1, 1, L"Left/Right: page  Esc: return", WS_COLOR_ACCENT
      );
    return;
  }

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

  //
  // The BIOS-style page uses fixed tab and split-pane coordinates. Use a
  // compact single-column view when the active GOP grid cannot fit them.
  //
  if (mScreenCols < 100 || mScreenRows < 22) {
    PostDisplayWriteAt (0, 1, L"NA.FIRMWARE BIOS", WS_COLOR_BRIGHT);
    PostDisplayWriteAt (2, 1, Pages[SelectedPage], WS_COLOR_ACCENT);

    switch (SelectedPage) {
      case 0:
        PostDisplayWriteAt (4, 1, L"System Information", WS_COLOR_NORMAL);
        PostDisplayWriteAt (5, 1, CpuDetail, WS_COLOR_BRIGHT);
        PostDisplayWriteAt (6, 1, MemoryDetail, WS_COLOR_BRIGHT);
        PostDisplayGetVersion (Version, sizeof (Version));
        UnicodeSPrint (Line, sizeof (Line), L"Version: %s", Version);
        PostDisplayWriteAt (7, 1, Line, WS_COLOR_BRIGHT);
        break;

      case 1:
        PostDisplayWriteAt (4, 1, L"POST Stage Results", WS_COLOR_NORMAL);
        VisibleStages = (Context != NULL) ? Context->StageCount : 0;
        if (VisibleStages > 5) {
          VisibleStages = 5;
        }
        for (Index = 0; Index < VisibleStages && Index + 5 < (UINTN)mScreenRows - 1; Index++) {
          UnicodeSPrint (
            Line, sizeof (Line), L"%-10s %s",
            PostGetStageName (Context->Stages[Index].Stage),
            PostDisplayResultLabel (Context->Stages[Index].Result)
            );
          PostDisplayWriteAt (5 + (INT32)Index, 1, Line, WS_COLOR_NORMAL);
        }
        break;

      case 2:
        PostDisplayWriteAt (4, 1, L"Boot Configuration", WS_COLOR_NORMAL);
        PostDisplayWriteAt (5, 1, BootDetail, WS_COLOR_BRIGHT);
        UnicodeSPrint (Line, sizeof (Line), L"POST mode: %s", PostModes[DefaultMode]);
        PostDisplayWriteAt (7, 1, Line, WS_COLOR_BRIGHT);
        break;

      case 3:
        PostDisplayReadSecurityState (
          SecureBoot, sizeof (SecureBoot),
          SetupMode, sizeof (SetupMode),
          Tpm2, sizeof (Tpm2)
          );
        UnicodeSPrint (Line, sizeof (Line), L"Secure Boot: %s", SecureBoot);
        PostDisplayWriteAt (4, 1, Line, WS_COLOR_BRIGHT);
        UnicodeSPrint (Line, sizeof (Line), L"Setup Mode: %s", SetupMode);
        PostDisplayWriteAt (5, 1, Line, WS_COLOR_BRIGHT);
        UnicodeSPrint (Line, sizeof (Line), L"TPM 2.0: %s", Tpm2);
        PostDisplayWriteAt (6, 1, Line, WS_COLOR_BRIGHT);
        break;

      default:
        PostDisplayWriteAt (4, 1, L"Read-only setup; no changes pending.", WS_COLOR_NORMAL);
        PostDisplayWriteAt (6, 1, L"Esc: return to POST summary", WS_COLOR_NORMAL);
        break;
    }

    PostDisplayWriteAt (
      mScreenRows - 1, 1, L"Left/Right: page  Esc: return", WS_COLOR_ACCENT
      );
    return;
  }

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

  //
  // The branded splash uses a wide logo/metadata composition. On compact
  // GOP modes that composition would be clipped, so retain the identity,
  // build information and diagnostic hint in a legible single-column view.
  //
  if (mScreenCols < 100 || mScreenRows < 22) {
    PostDisplayWriteAt (0, 1, L"NORTH ASSEMBLY", WS_COLOR_BRIGHT);
    PostDisplayWriteAt (2, 1, L"NA.FIRMWARE", WS_COLOR_ACCENT);
    PostDisplayGetVersion (Version, sizeof (Version));
    UnicodeSPrint (VersionLine, sizeof (VersionLine), L"Version: %s", Version);
    PostDisplayWriteAt (4, 1, VersionLine, WS_COLOR_NORMAL);
    PostDisplayGetBuildDate (BuildDate, sizeof (BuildDate));
    PostDisplayWriteAt (5, 1, L"Build:", WS_COLOR_NORMAL);
    PostDisplayWriteAt (5, 8, BuildDate, WS_COLOR_BRIGHT);
    PostDisplayWriteAt (
      mScreenRows - 2, 1, L"F2: Diagnostics", WS_COLOR_ACCENT
      );
    return;
  }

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
  STATIC CONST CHAR16 Frames[] = L"|/-\\";
  STATIC CONST CHAR16 *Phases[] = {
    L"PREPARING POST INTERFACE",
    L"INITIALIZING DIAGNOSTIC VIEW",
    L"SETTING UP HARDWARE CHECKS",
    L"READY TO START POST"
  };
  UINTN                Frame;
  UINTN                Phase;
  INT32                HelpRow;
  INT32                StatusRow;
  INT32                ProgressColumn;
  INT32                ProgressWidth;
  INT32                SweepColumn;
  INT32                SweepWidth;
  CHAR16               Status[80];

  PostDisplayModeSelection (PostModeDiagnostic);
  HelpRow = mScreenRows - 3;
  StatusRow = (mScreenRows >= 36) ? mScreenRows - 9 :
              ((mScreenRows >= 25) ? mScreenRows - 8 : mScreenRows - 5);
  ProgressWidth = mScreenCols - 12;
  if (ProgressWidth > 60) {
    ProgressWidth = 60;
  }
  if (ProgressWidth > 0) {
    ProgressColumn = (mScreenCols - ProgressWidth) / 2;
  } else {
    ProgressColumn = 0;
  }
  SweepWidth = (ProgressWidth >= 12) ? 9 : 3;
  PostDisplayFillRow (HelpRow, mScreenCols - 20, mScreenCols - 1, WS_COLOR_NORMAL);

  //
  // This is an interface-startup animation, not a measurement of hardware
  // progress. The real POST result and stage counters replace it immediately
  // when the diagnostic manager starts.
  //
  for (Frame = 0; Frame < 20; Frame++) {
    Phase = Frame / 5;
    UnicodeSPrint (
      Status,
      sizeof (Status),
      L"%c  %s",
      Frames[Frame % (ARRAY_SIZE (Frames) - 1)],
      Phases[Phase]
      );
    PostDisplayFillRow (StatusRow, 0, mScreenCols - 1, WS_COLOR_NORMAL);
    PostDisplayWriteAt (
      StatusRow,
      (mScreenCols - UiRenderStrLen (Status)) / 2,
      Status,
      (Frame >= 19) ? WS_COLOR_BRIGHT : WS_COLOR_ACCENT
      );

    if (ProgressWidth >= 8) {
      PostDisplayFillRow (
        StatusRow + 1,
        ProgressColumn,
        ProgressColumn + ProgressWidth - 1,
        WS_COLOR_NORMAL
        );
      UiRenderDrawProgressBar (
        StatusRow + 1,
        ProgressColumn,
        ProgressWidth,
        (UINT8)(((Frame + 1) * 100) / 20)
        );

      PostDisplayFillRow (
        StatusRow + 2,
        ProgressColumn,
        ProgressColumn + ProgressWidth - 1,
        WS_COLOR_NORMAL
        );
      SweepColumn = ProgressColumn +
                    (INT32)((Frame * (UINTN)(ProgressWidth - SweepWidth)) / 19);
      if (UiRenderSetCursor (SweepColumn, StatusRow + 2)) {
        UiRenderColor (WS_COLOR_ACCENT);
        UiRenderRepeatChar (L'#', SweepWidth);
        UiRenderResetColor ();
      }
    }
    if (gBS != NULL && gBS->Stall != NULL) {
      gBS->Stall (80000);
    }
  }

  DEBUG ((DEBUG_INFO, "[NA] Initial Screen displayed before live POST\n"));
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

  if (mScreenCols < 100 || mScreenRows < 22) {
    PostDisplayWriteAt (0, 1, L"NA.FIRMWARE DIAGNOSTICS", WS_COLOR_BRIGHT);
    if (Context != NULL) {
      UnicodeSPrint (
        Line, sizeof (Line), L"POST STATUS: %s",
        PostGetResultName (Context->OverallResult)
        );
      PostDisplayWriteAt (2, 1, Line, PostDisplayResultColor (Context->OverallResult));
      UnicodeSPrint (
        Line, sizeof (Line), L"CHECKS COMPLETED: %u",
        Context->Stats.StagesExecuted
        );
      PostDisplayWriteAt (4, 1, Line, WS_COLOR_NORMAL);
    } else {
      PostDisplayWriteAt (2, 1, L"POST results unavailable", WS_COLOR_WARN);
    }
    PostDisplayWriteAt (
      mScreenRows - 1, 1, L"Esc: return", WS_COLOR_ACCENT
      );
    return;
  }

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

  if (mScreenCols < 100 || mScreenRows < 22) {
    PostDisplayWriteAt (0, 1, L"NA.FIRMWARE / BURN-IN", WS_COLOR_BRIGHT);
    UnicodeSPrint (Line, sizeof (Line), L"RUN %02u / %02u", CurrentRun, TotalRuns);
    PostDisplayWriteAt (2, 1, Line, WS_COLOR_NORMAL);
    UnicodeSPrint (
      Line, sizeof (Line), L"STAGE: %s",
      StageName != NULL ? StageName : L"INITIALIZING"
      );
    PostDisplayWriteAt (4, 1, Line, WS_COLOR_ACCENT);
    return;
  }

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

  if (mScreenCols < 100 || mScreenRows < 22) {
    PostDisplayWriteAt (0, 1, L"POST FAILURE", WS_COLOR_ERROR);
    UnicodeSPrint (Line, sizeof (Line), L"POST CODE: %02X", PostCode);
    PostDisplayWriteAt (2, 1, Line, WS_COLOR_NORMAL);
    PostDisplayWriteAt (
      4, 1, DeviceName != NULL ? DeviceName : L"Unknown device",
      WS_COLOR_BRIGHT
      );
    PostDisplayWriteAt (
      6, 1, Message != NULL ? Message : PostDisplayResultLabel (Result),
      WS_COLOR_NORMAL
      );
    return;
  }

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
  // Raw register and bus traces are retained in the log, not on the main UI.
  (VOID)Line;
}
