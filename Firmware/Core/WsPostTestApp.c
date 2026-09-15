/** @file
 *  WS.firmware POST Manager Test Application
 *
 *  Comprehensive UEFI Shell application that exercises the POST Manager
 *  and validates all public APIs. Can be booted from a FAT16 disk in QEMU.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/PrintLib.h>
#include <Library/BaseMemoryLib.h>

#include "../POST/WsPostManager.h"

///
/// Test counters.
///
STATIC UINT32  mTestsPassed;
STATIC UINT32  mTestsFailed;

/**
  Record a test result.

  @param[in] Passed  TRUE if test passed, FALSE otherwise.
  @param[in] Name    Test name.
**/
STATIC
VOID
TestResult (
  IN BOOLEAN      Passed,
  IN CONST CHAR16 *Name
  )
{
  if (Passed) {
    mTestsPassed++;
    Print (L"  [PASS] %s\n", Name);
  } else {
    mTestsFailed++;
    Print (L"  [FAIL] %s\n", Name);
  }
}

/**
  Test: PostGetStageName returns correct names for all valid stages.
**/
STATIC
VOID
TestStageNames (
  VOID
  )
{
  TestResult (
    StrCmp (PostGetStageName (PostStageFirmwareCore), L"FIRMWARE CORE") == 0,
    L"PostGetStageName(FirmwareCore)"
    );
  TestResult (
    StrCmp (PostGetStageName (PostStagePlatform), L"PLATFORM") == 0,
    L"PostGetStageName(Platform)"
    );
  TestResult (
    StrCmp (PostGetStageName (PostStagePostInit), L"POST INITIALIZATION") == 0,
    L"PostGetStageName(PostInit)"
    );
  TestResult (
    StrCmp (PostGetStageName (PostStagePostComplete), L"POST COMPLETE") == 0,
    L"PostGetStageName(PostComplete)"
    );
  TestResult (
    StrCmp (PostGetStageName (PostStageReset), L"RESET") == 0,
    L"PostGetStageName(Reset)"
    );
  TestResult (
    StrCmp (PostGetStageName (0xFF), L"UNKNOWN") == 0,
    L"PostGetStageName(Invalid)"
    );
}

/**
  Test: PostGetResultName returns correct names for all valid results.
**/
STATIC
VOID
TestResultNames (
  VOID
  )
{
  TestResult (
    StrCmp (PostGetResultName (PostResultPass), L"PASS") == 0,
    L"PostGetResultName(Pass)"
    );
  TestResult (
    StrCmp (PostGetResultName (PostResultWarning), L"WARNING") == 0,
    L"PostGetResultName(Warning)"
    );
  TestResult (
    StrCmp (PostGetResultName (PostResultError), L"ERROR") == 0,
    L"PostGetResultName(Error)"
    );
  TestResult (
    StrCmp (PostGetResultName (PostResultSkipped), L"SKIPPED") == 0,
    L"PostGetResultName(Skipped)"
    );
  TestResult (
    StrCmp (PostGetResultName (PostResultUnavailable), L"UNAVAILABLE") == 0,
    L"PostGetResultName(Unavailable)"
    );
  TestResult (
    StrCmp (PostGetResultName (PostResultNotPerformed), L"NOT PERFORMED") == 0,
    L"PostGetResultName(NotPerformed)"
    );
  TestResult (
    StrCmp (PostGetResultName (0xFF), L"UNKNOWN") == 0,
    L"PostGetResultName(Invalid)"
    );
}

/**
  Test: GetContext before initialization returns EFI_NOT_READY.
**/
STATIC
VOID
TestGetContextNotReady (
  VOID
  )
{
  EFI_STATUS              Status;
  WS_POST_MANAGER_CONTEXT Context;

  Status = WsPostManagerGetContext (&Context);
  TestResult (Status == EFI_NOT_READY, L"GetContext before init = EFI_NOT_READY");
}

/**
  Test: Initialize, verify context, double-init, reset, re-init.
**/
STATIC
VOID
TestInitializeAndReset (
  VOID
  )
{
  EFI_STATUS              Status;
  WS_POST_MANAGER_CONTEXT Context;

  //
  // Initialize
  //
  Status = WsPostManagerInitialize ();
  TestResult (!EFI_ERROR (Status), L"Initialize succeeds");

  //
  // Get context
  //
  Status = WsPostManagerGetContext (&Context);
  TestResult (!EFI_ERROR (Status), L"GetContext after init succeeds");
  TestResult (Context.Version == ((0 << 16) | 1), L"Version = 0.1");
  TestResult (Context.StageCount == 4, L"StageCount = 4");
  TestResult (Context.OverallResult == PostResultPass, L"Overall = PASS");

  //
  // Double-init is no-op
  //
  Status = WsPostManagerInitialize ();
  TestResult (!EFI_ERROR (Status), L"Double-init returns EFI_SUCCESS");
  TestResult (Context.StageCount == 4, L"StageCount unchanged after double-init");

  //
  // Reset
  //
  Status = WsPostManagerReset ();
  TestResult (!EFI_ERROR (Status), L"Reset succeeds");

  //
  // GetContext after reset = NOT_READY
  //
  Status = WsPostManagerGetContext (&Context);
  TestResult (Status == EFI_NOT_READY, L"GetContext after reset = NOT_READY");

  //
  // Re-initialize after reset
  //
  Status = WsPostManagerInitialize ();
  TestResult (!EFI_ERROR (Status), L"Re-init after reset succeeds");
  Status = WsPostManagerGetContext (&Context);
  TestResult (!EFI_ERROR (Status), L"GetContext after re-init succeeds");
  TestResult (Context.StageCount == 4, L"StageCount = 4 after re-init");
}

/**
  Test: NULL parameter handling.
**/
STATIC
VOID
TestNullParameters (
  VOID
  )
{
  EFI_STATUS Status;

  Status = WsPostManagerGetContext (NULL);
  TestResult (Status == EFI_INVALID_PARAMETER, L"GetContext(NULL) = INVALID_PARAMETER");
}

/**
  Test: Stage results are recorded correctly.
**/
STATIC
VOID
TestStageResults (
  VOID
  )
{
  WS_POST_MANAGER_CONTEXT Context;
  EFI_STATUS              Status;

  Status = WsPostManagerGetContext (&Context);
  if (EFI_ERROR (Status)) {
    TestResult (FALSE, L"StageResults: GetContext failed");
    return;
  }

  //
  // Verify each stage was recorded with expected result
  //
  TestResult (
    Context.Stages[0].Stage == PostStageFirmwareCore &&
    Context.Stages[0].Result == PostResultNotPerformed,
    L"Stage[0] = FirmwareCore/NotPerformed"
    );
  TestResult (
    Context.Stages[1].Stage == PostStagePlatform &&
    Context.Stages[1].Result == PostResultUnavailable,
    L"Stage[1] = Platform/Unavailable"
    );
  TestResult (
    Context.Stages[2].Stage == PostStagePostInit &&
    Context.Stages[2].Result == PostResultNotPerformed,
    L"Stage[2] = PostInit/NotPerformed"
    );
  TestResult (
    Context.Stages[3].Stage == PostStagePostComplete &&
    Context.Stages[3].Result == PostResultNotPerformed,
    L"Stage[3] = PostComplete/NotPerformed"
    );
}

/**
  Entry point for the POST Manager test application.

  @param[in] ImageHandle  The firmware allocated handle for the UEFI image.
  @param[in] SystemTable  A pointer to the EFI System Table.

  @retval EFI_SUCCESS  The application executed successfully.
**/
EFI_STATUS
EFIAPI
PostTestAppEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  mTestsPassed = 0;
  mTestsFailed = 0;

  Print (L"\n");
  Print (L"  ========================================\n");
  Print (L"  WS.firmware POST Manager Test\n");
  Print (L"  ========================================\n\n");

  //
  // Run all test suites
  //
  Print (L"[SUITE] Stage Names\n");
  TestStageNames ();
  Print (L"\n");

  Print (L"[SUITE] Result Names\n");
  TestResultNames ();
  Print (L"\n");

  Print (L"[SUITE] Not Ready State\n");
  TestGetContextNotReady ();
  Print (L"\n");

  Print (L"[SUITE] Initialize and Reset\n");
  TestInitializeAndReset ();
  Print (L"\n");

  Print (L"[SUITE] NULL Parameters\n");
  TestNullParameters ();
  Print (L"\n");

  Print (L"[SUITE] Stage Results\n");
  TestStageResults ();
  Print (L"\n");

  //
  // Summary
  //
  Print (L"  ========================================\n");
  Print (L"  Results: %d passed, %d failed\n", mTestsPassed, mTestsFailed);
  Print (L"  ========================================\n\n");

  Print (L"Press any key to exit...\n");

  {
    EFI_INPUT_KEY  Key;
    UINTN          WaitIndex;
    gBS->WaitForEvent (1, &gST->ConIn->WaitForKey, &WaitIndex);
    gST->ConIn->ReadKeyStroke (gST->ConIn, &Key);
  }

  return EFI_SUCCESS;
}
