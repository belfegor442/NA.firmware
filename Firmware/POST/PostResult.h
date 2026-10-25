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
/// Priority chain (worst to best) for combining stage results:
///   ERROR > WARNING > UNAVAILABLE > SKIPPED > NOT_PERFORMED > PASS
///
/// An empty or incomplete POST must never result in PASS.
///
typedef enum {
  PostResultPass         = 0x00,  ///< Stage passed all checks.
  PostResultWarning      = 0x01,  ///< Stage completed with a non-critical issue.
  PostResultError        = 0x02,  ///< Stage failed.
  PostResultSkipped      = 0x03,  ///< Stage was intentionally skipped.
  PostResultUnavailable  = 0x04,  ///< Stage cannot run (hardware/driver not present).
  PostResultNotPerformed = 0x05,  ///< Stage was not executed (no real check exists yet).
  PostResultCount        = 0x06,  ///< Number of valid result values (sentinel).
  PostResultInvalid      = 0xFF   ///< Invalid/uninitialized result.
} WS_POST_RESULT;

///
/// Human-readable names for POST results.
///
#define WS_POST_RESULT_NAME_PASS          L"PASS"
#define WS_POST_RESULT_NAME_WARNING       L"WARNING"
#define WS_POST_RESULT_NAME_ERROR         L"ERROR"
#define WS_POST_RESULT_NAME_SKIPPED       L"SKIPPED"
#define WS_POST_RESULT_NAME_UNAVAILABLE   L"UNAVAILABLE"
#define WS_POST_RESULT_NAME_NOT_PERFORMED L"NOT PERFORMED"

#endif /* WS_POST_RESULT_H_ */