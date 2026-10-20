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
  // Left column: the sequence list, the current-operation panel and the
  // trace must tile the content area exactly so no dead rows are left and
  // nothing spills onto the status bar.
  //
  //   title + header + N stage rows + gap + title + M op rows + gap +
  //   title + T trace rows = AvailRows   with  6 non-content rows.
  //
  // All 13 stages are shown whenever they fit; the current-operation panel
  // is capped at 12 rows (badge + details + progress bar); the trace gets
  // whatever remains but never less than 3 rows.
  //
  AvailRows = Layout->ContentEndRow - Layout->ContentStartRow + 1;

  SeqRows = (TotalStages > 0) ? (INT32)TotalStages : 1;
  if (SeqRows > AvailRows - 13) {
    SeqRows = AvailRows - 13;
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

  OpRows = AvailRows - 6 - SeqRows - 3;
  if (OpRows > 12) {
    OpRows = 12;
  }
  if (OpRows < 1) {
    OpRows = 1;
  }
  Layout->CurrentOpEndRow = Layout->CurrentOpStartRow + OpRows - 1;

  Layout->TraceTitleRow = Layout->CurrentOpEndRow + 2;
  Layout->TraceFirstRow = Layout->TraceTitleRow + 1;
  TraceRows = AvailRows - 6 - SeqRows - OpRows;
  if (TraceRows < 1) {
    TraceRows = 1;
  }
  Layout->TraceRowCount = TraceRows;
  Layout->TraceEndRow = Layout->TraceFirstRow + TraceRows - 1;

  //
  // Right column: five panel titles plus the fixed HARDWARE STATUS (7),
  // SYSTEM TELEMETRY (3) and MODE (4) rows consume 19 rows. What remains
  // (Flex) is split between SYSTEM INFO and QUICK INFO so the stack always
  // ends exactly on the content end row. Both renderers clip their item
  // lists to the height the layout grants them.
  //
  {
    INT32 Flex;
    INT32 SysRows;

    Flex = AvailRows - 19;
    if (Flex < 6) {
      SysRows = (Flex > 0) ? ((Flex * 6) / 10) : 0;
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
}
