#ifndef WS_UI_LAYOUT_H_
#define WS_UI_LAYOUT_H_

#include <Uefi.h>

typedef struct {
  INT32 ScreenCols;
  INT32 ScreenRows;

  INT32 LeftColEnd;
  INT32 RightColStart;

  INT32 ContentStartRow;
  INT32 ContentEndRow;
  INT32 StatusRow;

  INT32 SeqTableTitleRow;
  INT32 SeqTableHeaderRow;
  INT32 SeqTableFirstRow;
  INT32 SeqTableRowCount;

  INT32 CurrentOpTitleRow;
  INT32 CurrentOpStartRow;
  INT32 CurrentOpEndRow;

  INT32 TraceTitleRow;
  INT32 TraceFirstRow;
  INT32 TraceEndRow;
  INT32 TraceRowCount;

  INT32 HwStatusTitleRow;
  INT32 HwStatusFirstRow;

  INT32 SysInfoTitleRow;
  INT32 SysInfoFirstRow;

  INT32 MetricsTitleRow;
  INT32 MetricsFirstRow;

  INT32 ModeTitleRow;
  INT32 ModeFirstRow;

  INT32 QuickInfoTitleRow;
  INT32 QuickInfoFirstRow;
} WS_UI_LAYOUT;

/**
  Calculates the coordinates and dimensions of the firmware UI panels.

  @param[in]  Columns      Console width in columns.
  @param[in]  Rows         Console height in rows.
  @param[in]  TotalStages  Number of POST stages to display.
  @param[out] Layout       Receives the calculated layout. May be NULL.
**/
VOID
EFIAPI
UiLayoutCalculate (
  IN  INT32         Columns,
  IN  INT32         Rows,
  IN  UINT8         TotalStages,
  OUT WS_UI_LAYOUT  *Layout
  );

#endif /* WS_UI_LAYOUT_H_ */