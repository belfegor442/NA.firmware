/** @file
 *  POST Result Definitions for WS.firmware
 *
 *  Defines the possible outcomes of each POST stage.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#ifndef WS_POST_RESULT_H_
#define WS_POST_RESULT_H_

///
/// POST Result codes.
///
typedef enum {
  PostResultPass         = 0x00,
  PostResultWarning      = 0x01,
  PostResultError        = 0x02,
  PostResultSkipped      = 0x03,
  PostResultUnavailable  = 0x04,
  PostResultNotPerformed = 0x05,
  PostResultMax          = 0xFF
} WS_POST_RESULT;

///
/// Human-readable names for POST results.
///
#define WS_POST_RESULT_NAME_PASS         L"PASS"
#define WS_POST_RESULT_NAME_WARNING      L"WARNING"
#define WS_POST_RESULT_NAME_ERROR        L"ERROR"
#define WS_POST_RESULT_NAME_SKIPPED      L"SKIPPED"
#define WS_POST_RESULT_NAME_UNAVAILABLE  L"UNAVAILABLE"
#define WS_POST_RESULT_NAME_NOT_PERFORMED L"NOT PERFORMED"

#endif /* WS_POST_RESULT_H_ */
