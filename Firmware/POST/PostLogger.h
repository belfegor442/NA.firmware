/** @file
 *  POST Logger for WS.firmware
 *
 *  Provides leveled logging for the POST sequence.
 *  Supports console, debug, and memory buffer destinations.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#ifndef WS_POST_LOGGER_H_
#define WS_POST_LOGGER_H_

#include <Uefi.h>

///
/// Log levels (quietest to most verbose).
///
typedef enum {
  PostLogLevelQuiet   = 0,  ///< No output.
  PostLogLevelNormal  = 1,  ///< Standard POST output.
  PostLogLevelVerbose = 2,  ///< Detailed stage information.
  PostLogLevelDebug   = 3,  ///< Debug-level information.
  PostLogLevelTrace   = 4,  ///< Maximum detail.
  PostLogLevelCount   = 5   ///< Sentinel.
} WS_POST_LOG_LEVEL;

///
/// Log destination flags (can be ORed).
/// Serial is reserved for a platform backend and is not included in ALL.
///
#define WS_LOG_DEST_CONSOLE   0x01
#define WS_LOG_DEST_DEBUG     0x02
#define WS_LOG_DEST_MEMORY    0x04
#define WS_LOG_DEST_SERIAL    0x08

#define WS_LOG_DEST_ALL ( \
  WS_LOG_DEST_CONSOLE |   \
  WS_LOG_DEST_DEBUG   |   \
  WS_LOG_DEST_MEMORY    \
  )

///
/// Maximum number of log entries retained in memory.
///
#define WS_POST_LOG_MAX_ENTRIES  64

///
/// Maximum formatted message length, including the terminating NUL.
///
#define WS_POST_LOG_MESSAGE_MAX  128

///
/// Single log entry stored in memory buffer.
///
typedef struct {
  UINT64            TimestampUs;
  WS_POST_LOG_LEVEL Level;
  UINT8             PostCode;
  CHAR16            Message[WS_POST_LOG_MESSAGE_MAX];
} WS_POST_LOG_ENTRY;

/**
  Initialize the POST logger.

  @param[in] Level     Initial log level.
  @param[in] DestFlags Bitmask of log destinations.
**/
VOID
EFIAPI
PostLoggerInit (
  IN WS_POST_LOG_LEVEL Level,
  IN UINT8             DestFlags
  );

/**
  Set the current log level.

  @param[in] Level  New log level.
**/
VOID
EFIAPI
PostLoggerSetLevel (
  IN WS_POST_LOG_LEVEL Level
  );

/**
  Get the current log level.

  @retval WS_POST_LOG_LEVEL  Current log level.
**/
WS_POST_LOG_LEVEL
EFIAPI
PostLoggerGetLevel (
  VOID
  );

/**
  Log a message at the specified level.

  @param[in] Level     Log level for this message.
  @param[in] PostCode  POST code associated with the message (0 if none).
  @param[in] Format    Printf-style format string.
  @param[in] ...       Variable arguments.
**/
VOID
EFIAPI
PostLoggerLog (
  IN WS_POST_LOG_LEVEL Level,
  IN UINT8             PostCode,
  IN CONST CHAR16      *Format,
  ...
  );

/**
  Get a log entry from the in-memory buffer.

  @param[in]  Index  Entry index (0 = oldest).
  @param[out] Entry  Pointer to receive the entry.

  @retval EFI_SUCCESS            Entry retrieved.
  @retval EFI_INVALID_PARAMETER  Entry is NULL.
  @retval EFI_NOT_FOUND          No entries available or Index is out of range.
**/
EFI_STATUS
EFIAPI
PostLoggerGetEntry (
  IN  UINTN              Index,
  OUT WS_POST_LOG_ENTRY  *Entry
  );

/**
  Get the number of log entries in the memory buffer.

  @retval UINTN  Number of entries.
**/
UINTN
EFIAPI
PostLoggerGetCount (
  VOID
  );

/**
  Clear all log entries from the memory buffer.
**/
VOID
EFIAPI
PostLoggerClear (
  VOID
  );

#endif /* WS_POST_LOGGER_H_ */