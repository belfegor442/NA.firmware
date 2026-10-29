/** @file
 *  POST Logger Implementation
 *
 *  Provides leveled logging with console, serial, debug, and memory buffer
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
#include <Library/UefiBootServicesTableLib.h>
#include <Library/SerialPortLib.h>

#include "PostDisplay.h"
#include "PostLogger.h"
#include "../UI/UiRenderer.h"

///
/// Logger state.
///
STATIC WS_POST_LOG_LEVEL  mLogLevel = PostLogLevelNormal;
STATIC UINT8              mDestFlags = WS_LOG_DEST_CONSOLE;
STATIC WS_POST_LOG_ENTRY  mLogBuffer[WS_POST_LOG_MAX_ENTRIES];
STATIC UINTN              mLogHead = 0;
STATIC UINTN              mLogCount = 0;

STATIC
VOID
PostLoggerWriteSerial (
  IN WS_POST_LOG_LEVEL Level,
  IN UINT8             PostCode,
  IN CONST CHAR16      *Message
  )
{
  STATIC CONST CHAR8 *LevelNames[PostLogLevelCount] = {
    "QUIET", "INFO", "VERBOSE", "DEBUG", "TRACE"
  };
  CHAR8  Buffer[WS_POST_LOG_MESSAGE_MAX + 32];
  UINTN  Index;
  UINTN  Length;
  UINTN  Written;
  CHAR16 Character;

  if (PostCode != 0) {
    Length = (UINTN)AsciiSPrint (
                      Buffer,
                      sizeof (Buffer),
                      "[POST %02X %a] ",
                      PostCode,
                      LevelNames[Level]
                      );
  } else {
    Length = (UINTN)AsciiSPrint (
                      Buffer,
                      sizeof (Buffer),
                      "[POST %a] ",
                      LevelNames[Level]
                      );
  }
  if (Length >= sizeof (Buffer)) {
    Length = sizeof (Buffer) - 1;
  }

  for (Index = 0;
       Message[Index] != L'\0' && Length < sizeof (Buffer) - 3;
       Index++) {
    Character = Message[Index];
    Buffer[Length++] = (Character <= 0x7F) ? (CHAR8)Character : '?';
  }
  Buffer[Length++] = '\r';
  Buffer[Length++] = '\n';

  Written = SerialPortWrite ((UINT8 *)Buffer, Length);
  if (Written != Length) {
    DEBUG ((
      DEBUG_WARN,
      "[POST] Serial log write incomplete: wrote %u of %u bytes\n",
      Written,
      Length
      ));
  }
}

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
  if ((INT32)Level < 0 || Level >= PostLogLevelCount) {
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
  mLogLevel  = PostLoggerNormalizeLevel (Level);
  mDestFlags = DestFlags & (
                 WS_LOG_DEST_CONSOLE |
                 WS_LOG_DEST_DEBUG   |
                 WS_LOG_DEST_MEMORY  |
                 WS_LOG_DEST_SERIAL
                 );

  mLogHead  = 0;
  mLogCount = 0;

  ZeroMem (mLogBuffer, sizeof (mLogBuffer));

  if ((mDestFlags & WS_LOG_DEST_SERIAL) != 0) {
    RETURN_STATUS SerialStatus;

    SerialStatus = SerialPortInitialize ();
    if (RETURN_ERROR (SerialStatus)) {
      DEBUG ((
        DEBUG_WARN,
        "[POST] Serial logger initialization failed: %r\n",
        SerialStatus
        ));
    }
  }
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
  VA_LIST            Args;
  WS_POST_LOG_ENTRY  LocalEntry;
  WS_POST_LOG_ENTRY  *Entry;
  UINTN              MessageSize;

  if (Format == NULL ||
      (INT32)Level < 0 ||
      Level >= PostLogLevelCount ||
      Level > mLogLevel)
  {
    return;
  }

  //
  // Format the message into a local entry first. This avoids using the
  // memory buffer as temporary storage when memory logging is disabled.
  //
  ZeroMem (&LocalEntry, sizeof (LocalEntry));

  LocalEntry.TimestampUs = PostGetTimeUs ();
  LocalEntry.Level       = Level;
  LocalEntry.PostCode    = PostCode;

  VA_START (Args, Format);
  MessageSize = sizeof (LocalEntry.Message);
  UnicodeVSPrint (
    LocalEntry.Message,
    MessageSize,
    Format,
    Args
    );
  VA_END (Args);

  //
  // Store the entry only when memory logging is enabled and the buffer
  // has a nonzero capacity.
  //
  if (((mDestFlags & WS_LOG_DEST_MEMORY) != 0) &&
      (WS_POST_LOG_MAX_ENTRIES > 0))
  {
    if (mLogCount < WS_POST_LOG_MAX_ENTRIES) {
      Entry = &mLogBuffer[(mLogHead + mLogCount) % WS_POST_LOG_MAX_ENTRIES];
      mLogCount++;
    } else {
      Entry = &mLogBuffer[mLogHead];
      mLogHead = (mLogHead + 1) % WS_POST_LOG_MAX_ENTRIES;
    }

    CopyMem (Entry, &LocalEntry, sizeof (*Entry));
  }

  //
  // Send the formatted message to the console when enabled.
  //
  if ((mDestFlags & WS_LOG_DEST_CONSOLE) != 0) {
    if (PostCode != 0) {
      UiRenderPrintf (
        L"[POST %02X] %s\n",
        PostCode,
        LocalEntry.Message
        );
    } else {
      UiRenderPrintf (L"  %s\n", LocalEntry.Message);
    }
  }

  //
  // Send the formatted message to the debug output when enabled.
  //
  if ((mDestFlags & WS_LOG_DEST_DEBUG) != 0) {
    if (PostCode != 0) {
      DEBUG ((
        DEBUG_INFO,
        "[POST %02X] %s\n",
        PostCode,
        LocalEntry.Message
        ));
    } else {
      DEBUG ((DEBUG_INFO, "  %s\n", LocalEntry.Message));
    }
  }

  if ((mDestFlags & WS_LOG_DEST_SERIAL) != 0) {
    PostLoggerWriteSerial (Level, PostCode, LocalEntry.Message);
  }
}

/**
  Get a log entry from the in-memory buffer.

  @param[in]  Index  Entry index (0 = oldest).
  @param[out] Entry  Pointer to receive the entry.

  @retval EFI_SUCCESS            Entry retrieved.
  @retval EFI_INVALID_PARAMETER  Entry is NULL.
  @retval EFI_NOT_FOUND          No entries available or Index is out of range.
**/
EFI_STATUS
PostLoggerGetEntry (
  IN  UINTN              Index,
  OUT WS_POST_LOG_ENTRY  *Entry
  )
{
  UINTN RealIndex;

  if (Entry == NULL) {
    return EFI_INVALID_PARAMETER;
  }

  if (mLogCount == 0 || Index >= mLogCount) {
    return EFI_NOT_FOUND;
  }

  if (WS_POST_LOG_MAX_ENTRIES == 0) {
    return EFI_NOT_FOUND;
  }

  RealIndex = (mLogHead + Index) % WS_POST_LOG_MAX_ENTRIES;

  CopyMem (
    Entry,
    &mLogBuffer[RealIndex],
    sizeof (WS_POST_LOG_ENTRY)
    );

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