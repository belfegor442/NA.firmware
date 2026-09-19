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
  INT32 TraceRows;

  if (Layout == NULL) {
    return;
  }

  ZeroMem (Layout, sizeof (*Layout));

  Layout->ScreenCols = (Columns > 0) ? Columns : 80;
  Layout->ScreenRows = (Rows > 0) ? Rows : 25;

  //
  // Reserve one row for the status bar and three rows for the header.
  // All section coordinates are derived from this bounded content area.
  //
  Layout->StatusRow = Layout->ScreenRows - 1;
  Layout->ContentStartRow = 3;
  Layout->ContentEndRow = Layout->StatusRow - 1;

  if (Layout->ContentEndRow < Layout->ContentStartRow) {
    Layout->ContentEndRow = Layout->ContentStartRow;
  }

  //
  // A two-column layout needs enough width and height to keep both panels
  // readable. Smaller consoles deliberately become a single-column POST UI.
  //
  if (Layout->ScreenCols < 100 || Layout->ScreenRows < 30) {
    Layout->LeftColEnd = Layout->ScreenCols - 1;
    Layout->RightColStart = Layout->ScreenCols;
  } else {
    Layout->LeftColEnd = (Layout->ScreenCols * 60) / 100;
    Layout->LeftColEnd = UiLayoutClamp (
      Layout->LeftColEnd,
      1,
      Layout->ScreenCols - 2
      );
    Layout->RightColStart = Layout->LeftColEnd + 2;
    if (Layout->RightColStart >= Layout->ScreenCols) {
      Layout->RightColStart = Layout->ScreenCols - 1;
    }
  }

  //
  // Left column:
  //   sequence title + header + rows
  //   one separator row
  //   current-operation title + three content rows
  //   one separator row
  //   trace title + trace rows
  //
  // The sequence and trace areas share the available height instead of
  // assuming a fixed 25-row terminal. This prevents overlap with the status
  // bar at 20/25/30-row consoles.
  //
  AvailRows = Layout->ContentEndRow - Layout->ContentStartRow + 1;
  SeqRows = (AvailRows - 9) / 2;
  SeqRows = UiLayoutClamp (SeqRows, 1, 12);

  if (TotalStages > 0 && SeqRows > (INT32)TotalStages) {
    SeqRows = TotalStages;
  }

  TraceRows = AvailRows - SeqRows - 9;
  if (TraceRows < 1) {
    TraceRows = 1;
    SeqRows = AvailRows - 10;
    if (SeqRows < 1) {
      SeqRows = 1;
    }
  }

  Layout->SeqTableTitleRow = Layout->ContentStartRow;
  Layout->SeqTableHeaderRow = Layout->SeqTableTitleRow + 1;
  Layout->SeqTableFirstRow = Layout->SeqTableHeaderRow + 1;
  Layout->SeqTableRowCount = SeqRows;

  Layout->CurrentOpTitleRow =
    Layout->SeqTableFirstRow + Layout->SeqTableRowCount + 1;
  Layout->CurrentOpStartRow = Layout->CurrentOpTitleRow + 1;
  Layout->CurrentOpEndRow = Layout->CurrentOpStartRow + 2;

  Layout->TraceTitleRow = Layout->CurrentOpEndRow + 2;
  Layout->TraceFirstRow = Layout->TraceTitleRow + 1;
  Layout->TraceRowCount = TraceRows;
  Layout->TraceEndRow = Layout->TraceFirstRow + TraceRows - 1;

  //
  // Right column. These sections deliberately have no artificial gaps:
  // the title row itself is the separator. This allows the complete panel
  // stack to fit on a 30-row console while leaving the renderer to clip
  // individual optional rows on shorter screens.
  //
  Layout->HwStatusTitleRow = Layout->ContentStartRow;
  Layout->HwStatusFirstRow = Layout->HwStatusTitleRow + 1;

  Layout->SysInfoFirstRow = Layout->HwStatusFirstRow + 7;

  Layout->MetricsTitleRow = Layout->SysInfoFirstRow + 7;
  Layout->MetricsFirstRow = Layout->MetricsTitleRow + 1;

  Layout->ModeTitleRow = Layout->MetricsFirstRow + 3;
  Layout->ModeFirstRow = Layout->ModeTitleRow + 1;

  Layout->QuickInfoTitleRow = Layout->ModeFirstRow + 4;
  Layout->QuickInfoFirstRow = Layout->QuickInfoTitleRow + 1;
}
