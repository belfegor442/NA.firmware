## @file
#  POST Result Definitions for WS.firmware
#
#  Defines the possible outcomes of each POST stage.
#
#  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
##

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
  PostResultMax          = 0xFF
} WS_POST_RESULT;

///
/// Human-readable names for POST results.
///
#define WS_POST_RESULT_NAME_PASS         "PASS"
#define WS_POST_RESULT_NAME_WARNING      "WARNING"
#define WS_POST_RESULT_NAME_ERROR        "ERROR"
#define WS_POST_RESULT_NAME_SKIPPED      "SKIPPED"
#define WS_POST_RESULT_NAME_UNAVAILABLE  "UNAVAILABLE"

#endif /* WS_POST_RESULT_H_ */
