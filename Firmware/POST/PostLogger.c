/** @file
 *  POST Logger Implementation
 *
 *  Provides leveled logging with console, debug, and memory buffer
 *  destinations.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/UefiLib.h>
#include <Library/PrintLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>

#include "PostLogger.h"

///
/// Logger state.
///
STATIC WS_POST_LOG_LEVEL  mLogLevel = PostLogLevelNormal;
STATIC UINT8              mDestFlags = WS_LOG_DEST_CONSOLE;
STATIC WS_POST_LOG_ENTRY  mLogBuffer[WS_POST_LOG_MAX_ENTRIES];
STATIC UINTN              mLogHead = 0;
STATIC UINTN              mLogCount = 0;

/**
  Normalize a log level supplied by a caller.

  Invalid values fall back to the normal level.
**/
STATIC
WS_POST_LOG_LEVEL
PostLoggerNormalizeLevel (
  IN WS_POST_LOG_LEVEL Level
  )
{
  if (Level >= PostLogLevelCount) {
    return PostLogLevelNormal;
  }

  return Level;
}

/**
  Initialize the POST logger.

  @param[in] Level     Initial log level.
  @param[in] DestFlags Bitmask of log destinations.
**/
VOID
PostLoggerInit (
  IN WS_POST_LOG_LEVEL Level,
  IN UINT8             DestFlags
  )
{
  mLogLevel   = PostLoggerNormalizeLevel (Level);
  mDestFlags  = DestFlags & (WS_LOG_DEST_CONSOLE | WS_LOG_DEST_DEBUG | WS_LOG_DEST_MEMORY | WS_LOG_DEST_SERIAL);
  mLogHead    = 0;
  mLogCount   = 0;
  ZeroMem (mLogBuffer, sizeof (mLogBuffer));
}

/**
  Set the current log level.

  @param[in] Level  New log level.
**/
VOID
PostLoggerSetLevel (
  IN WS_POST_LOG_LEVEL Level
  )
{
  mLogLevel = PostLoggerNormalizeLevel (Level);
}

/**
  Get the current log level.

  @retval WS_POST_LOG_LEVEL  Current log level.
**/
WS_POST_LOG_LEVEL
PostLoggerGetLevel (
  VOID
  )
{
  return mLogLevel;
}

/**
  Log a message at the specified level.

  @param[in] Level     Log level for this message.
  @param[in] PostCode  POST code associated with the message (0 if none).
  @param[in] Format    Printf-style format string.
  @param[in] ...       Variable arguments.
**/
VOID
PostLoggerLog (
  IN WS_POST_LOG_LEVEL Level,
  IN UINT8             PostCode,
  IN CONST CHAR16      *Format,
  ...
  )
{
  VA_LIST             Args;
  WS_POST_LOG_ENTRY   *Entry;
  UINT64              Counter;

  if (Level >= PostLogLevelCount || Level > mLogLevel || Format == NULL) {
    return;
  }

  // Store in memory only when the memory destination is enabled.
  if ((mDestFlags & WS_LOG_DEST_MEMORY) != 0) {
    if (mLogCount < WS_POST_LOG_MAX_ENTRIES) {
      Entry = &mLogBuffer[mLogCount];
    } else {
      Entry = &mLogBuffer[mLogHead];
      mLogHead = (mLogHead + 1) % WS_POST_LOG_MAX_ENTRIES;
    }

    Counter = GetPerformanceCounter ();
    Entry->TimestampUs = GetTimeInNanoSecond (Counter) / 1000;
    Entry->Level       = Level;
    Entry->PostCode    = PostCode;

    VA_START (Args, Format);
    UnicodeVSPrint (Entry->Message, sizeof (Entry->Message), Format, Args);
    VA_END (Args);

    if (mLogCount < WS_POST_LOG_MAX_ENTRIES) {
      mLogCount++;
    }
  } else {
    //
    // The formatted message is still needed by console/debug output.
    //
    Entry = &mLogBuffer[0];
    VA_START (Args, Format);
    UnicodeVSPrint (Entry->Message, sizeof (Entry->Message), Format, Args);
    VA_END (Args);
  }

  //
  // Output to console if enabled and level is appropriate.
  //
  if ((mDestFlags & WS_LOG_DEST_CONSOLE) != 0) {
    if (PostCode != 0) {
      Print (L"[POST %02X] %s\n", PostCode, Entry->Message);
    } else {
      Print (L"  %s\n", Entry->Message);
    }
  }

  //
  // Output to debug if enabled. Entry->Message is CHAR16, therefore %s is
  // required here; %a interprets the pointer as an ASCII string.
  //
  if ((mDestFlags & WS_LOG_DEST_DEBUG) != 0) {
    if (PostCode != 0) {
      DEBUG ((DEBUG_INFO, "[POST %02X] %s\n", PostCode, Entry->Message));
    } else {
      DEBUG ((DEBUG_INFO, "  %s\n", Entry->Message));
    }
  }
}

/**
  Get a log entry from the in-memory buffer.

  @param[in]  Index  Entry index (0 = oldest).
  @param[out] Entry  Pointer to receive the entry.

  @retval EFI_SUCCESS            Entry retrieved.
  @retval EFI_INVALID_PARAMETER  Entry is NULL or Index out of range.
  @retval EFI_NOT_FOUND          No entries available.
**/
EFI_STATUS
PostLoggerGetEntry (
  IN  UINTN               Index,
  OUT WS_POST_LOG_ENTRY   *Entry
  )
{
  UINTN  RealIndex;

  if (Entry == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (mLogCount == 0 || Index >= mLogCount) {
    return EFI_NOT_FOUND;
  }

  if (mLogCount < WS_POST_LOG_MAX_ENTRIES) {
    CopyMem (Entry, &mLogBuffer[Index], sizeof (WS_POST_LOG_ENTRY));
  } else {
    RealIndex = (mLogHead + Index) % WS_POST_LOG_MAX_ENTRIES;
    CopyMem (Entry, &mLogBuffer[RealIndex], sizeof (WS_POST_LOG_ENTRY));
  }

  return EFI_SUCCESS;
}

/**
  Get the number of log entries in the memory buffer.

  @retval UINTN  Number of entries.
**/
UINTN
PostLoggerGetCount (
  VOID
  )
{
  return mLogCount;
}

/**
  Clear all log entries from the memory buffer.
**/
VOID
PostLoggerClear (
  VOID
  )
{
  mLogHead  = 0;
  mLogCount = 0;
  ZeroMem (mLogBuffer, sizeof (mLogBuffer));
}
