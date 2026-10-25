#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include "UiLayout.h"

STATIC
INT32
UiLayoutClamp (
  IN INT32 Value,
  IN INT32 Minimum,
  IN INT32 Maximum
  )
{
  if (Value < Minimum) {
    return Minimum;
  }

  if (Value > Maximum) {
    return Maximum;
  }

  return Value;
}

VOID
UiLayoutCalculate (
  IN INT32 Columns,
  IN INT32 Rows,
  IN UINT8 TotalStages,
  OUT WS_UI_LAYOUT *Layout
  )
{
  INT32 AvailRows;
  INT32 SeqRows;
  INT32 OpRows;
  INT32 TraceRows;
  INT32 Flex;
  INT32 SysRows;

  if (Layout == NULL) {
    return;
  }

  ZeroMem (Layout, sizeof (*Layout));

  Layout->ScreenCols = (Columns > 0) ? Columns : 80;
  Layout->ScreenRows = (Rows > 0) ? Rows : 25;

  //
  // Reserve the header and status bar.
  // Keep all calculated coordinates within the available screen area.
  //
  Layout->StatusRow = Layout->ScreenRows - 1;
  Layout->ContentStartRow = 3;
  Layout->ContentEndRow = Layout->StatusRow - 1;

  if (Layout->ContentEndRow < Layout->ContentStartRow) {
    Layout->ContentEndRow = Layout->ContentStartRow;
  }

  //
  // Use a single-column layout when the console is too small.
  //
  if (Layout->ScreenCols < 100 || Layout->ScreenRows < 30) {
    Layout->LeftColEnd = Layout->ScreenCols - 1;
    Layout->RightColStart = Layout->ScreenCols;
  } else {
    Layout->LeftColEnd = UiLayoutClamp (
                           (Layout->ScreenCols * 60) / 100,
                           1,
                           Layout->ScreenCols - 2
                           );

    Layout->RightColStart = Layout->LeftColEnd + 2;

    if (Layout->RightColStart >= Layout->ScreenCols) {
      Layout->RightColStart = Layout->ScreenCols - 1;
    }
  }

  AvailRows = Layout->ContentEndRow -
              Layout->ContentStartRow + 1;

  //
  // Left column:
  // sequence title + header + stage rows,
  // operation title + operation rows,
  // trace title + trace rows.
  //
  // Retain space for the operation and trace panels before allocating
  // as many stage rows as the available height permits.
  //
  SeqRows = (TotalStages > 0) ? (INT32)TotalStages : 1;

  if (SeqRows > AvailRows - 10) {
    SeqRows = AvailRows - 10;
  }

  if (SeqRows < 1) {
    SeqRows = 1;
  }

  Layout->SeqTableTitleRow = Layout->ContentStartRow;
  Layout->SeqTableHeaderRow = Layout->SeqTableTitleRow + 1;
  Layout->SeqTableFirstRow = Layout->SeqTableHeaderRow + 1;
  Layout->SeqTableRowCount = SeqRows;

  Layout->CurrentOpTitleRow =
    Layout->SeqTableFirstRow + Layout->SeqTableRowCount + 1;

  Layout->CurrentOpStartRow = Layout->CurrentOpTitleRow + 1;

  //
  // Allocate at most 12 rows to the current-operation panel.
  // Always reserve at least one row for the trace panel.
  //
  OpRows = AvailRows - SeqRows - 6;

  if (OpRows > 12) {
    OpRows = 12;
  }

  if (OpRows < 1) {
    OpRows = 1;
  }

  Layout->CurrentOpEndRow =
    Layout->CurrentOpStartRow + OpRows - 1;

  Layout->TraceTitleRow = Layout->CurrentOpEndRow + 1;
  Layout->TraceFirstRow = Layout->TraceTitleRow + 1;

  TraceRows = Layout->ContentEndRow - Layout->TraceFirstRow + 1;

  if (TraceRows < 1) {
    TraceRows = 1;
  }

  Layout->TraceRowCount = TraceRows;
  Layout->TraceEndRow = Layout->TraceFirstRow + TraceRows - 1;

  //
  // Right column:
  // hardware status uses seven rows,
  // system telemetry uses three rows,
  // mode uses four rows.
  //
  // The remaining height is divided between system information and
  // quick information. Renderers must clip their output to the assigned
  // space.
  //
  Flex = AvailRows - 19;

  if (Flex <= 0) {
    SysRows = 0;
  } else if (Flex < 6) {
    SysRows = (Flex * 6) / 10;

    if (Flex >= 5 && SysRows < 4) {
      SysRows = 4;
    }

    if (SysRows > Flex) {
      SysRows = Flex;
    }
  } else {
    SysRows = (Flex * 6) / 10;

    if (SysRows < 4) {
      SysRows = 4;
    }

    if (SysRows > 10) {
      SysRows = 10;
    }
  }

  Layout->HwStatusTitleRow = Layout->ContentStartRow;
  Layout->HwStatusFirstRow = Layout->HwStatusTitleRow + 1;

  Layout->SysInfoTitleRow = Layout->HwStatusFirstRow + 7;
  Layout->SysInfoFirstRow = Layout->SysInfoTitleRow + 1;

  Layout->MetricsTitleRow = Layout->SysInfoFirstRow + SysRows;
  Layout->MetricsFirstRow = Layout->MetricsTitleRow + 1;

  Layout->ModeTitleRow = Layout->MetricsFirstRow + 3;
  Layout->ModeFirstRow = Layout->ModeTitleRow + 1;

  Layout->QuickInfoTitleRow = Layout->ModeFirstRow + 4;
  Layout->QuickInfoFirstRow = Layout->QuickInfoTitleRow + 1;
}