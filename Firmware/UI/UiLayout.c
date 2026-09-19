#include <Uefi.h>
#include <Library/BaseMemoryLib.h>
#include "UiLayout.h"

VOID UiLayoutCalculate(IN INT32 Columns, IN INT32 Rows, IN UINT8 TotalStages, OUT WS_UI_LAYOUT *Layout)
{
  INT32 AvailRows;
  INT32 LeftAvail;

  if (Layout == NULL) return;
  ZeroMem(Layout, sizeof(*Layout));
  Layout->ScreenCols = (Columns > 0) ? Columns : 80;
  Layout->ScreenRows = (Rows > 0) ? Rows : 25;
  Layout->StatusRow = Layout->ScreenRows - 1;
  Layout->ContentStartRow = 3;
  Layout->ContentEndRow = Layout->StatusRow - 1;
  if (Layout->ContentEndRow < Layout->ContentStartRow)
    Layout->ContentEndRow = Layout->ContentStartRow;

  if (Layout->ScreenCols < 100 || Layout->ScreenRows < 30) {
    Layout->LeftColEnd = Layout->ScreenCols - 1;
    Layout->RightColStart = Layout->ScreenCols;
  } else {
    Layout->LeftColEnd = (Layout->ScreenCols * 60) / 100;
    if (Layout->LeftColEnd < 1) Layout->LeftColEnd = 1;
    if (Layout->LeftColEnd >= Layout->ScreenCols) Layout->LeftColEnd = Layout->ScreenCols - 1;
    Layout->RightColStart = Layout->LeftColEnd + 2;
    if (Layout->RightColStart >= Layout->ScreenCols) Layout->RightColStart = Layout->ScreenCols - 1;
  }

  AvailRows = Layout->ContentEndRow - Layout->ContentStartRow + 1;
  Layout->SeqTableTitleRow = Layout->ContentStartRow;
  Layout->SeqTableHeaderRow = Layout->SeqTableTitleRow + 1;
  Layout->SeqTableFirstRow = Layout->SeqTableHeaderRow + 1;
  Layout->SeqTableRowCount = AvailRows - 11;
  if (Layout->SeqTableRowCount < 1) Layout->SeqTableRowCount = 1;
  if (Layout->SeqTableRowCount > 12) Layout->SeqTableRowCount = 12;
  if (TotalStages > 0 && Layout->SeqTableRowCount > TotalStages) Layout->SeqTableRowCount = TotalStages;

  Layout->CurrentOpTitleRow = Layout->SeqTableFirstRow + Layout->SeqTableRowCount + 1;
  Layout->CurrentOpStartRow = Layout->CurrentOpTitleRow + 1;
  Layout->CurrentOpEndRow = Layout->CurrentOpStartRow + 3;
  Layout->TraceTitleRow = Layout->CurrentOpEndRow + 2;
  Layout->TraceFirstRow = Layout->TraceTitleRow + 1;
  LeftAvail = Layout->ContentEndRow - Layout->TraceFirstRow + 1;
  if (LeftAvail < 1) LeftAvail = 1;
  Layout->TraceEndRow = Layout->TraceFirstRow + LeftAvail - 1;
  Layout->TraceRowCount = LeftAvail;

  Layout->HwStatusTitleRow = Layout->ContentStartRow;
  Layout->HwStatusFirstRow = Layout->HwStatusTitleRow + 1;
  Layout->SysInfoFirstRow = Layout->HwStatusFirstRow + 8;
  Layout->MetricsTitleRow = Layout->SysInfoFirstRow + 8;
  Layout->MetricsFirstRow = Layout->MetricsTitleRow + 1;
  Layout->ModeTitleRow = Layout->MetricsFirstRow + 4;
  Layout->ModeFirstRow = Layout->ModeTitleRow + 1;
  Layout->QuickInfoTitleRow = Layout->ModeFirstRow + 5;
  Layout->QuickInfoFirstRow = Layout->QuickInfoTitleRow + 1;
}
