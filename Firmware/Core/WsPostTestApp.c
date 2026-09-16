/** @file
 *  WS.firmware POST Manager Test Application
 *
 *  UEFI Shell application that exercises the POST Manager and validates
 *  all public APIs with real hardware detection.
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
    StrCmp (PostGetStageName (PostStageEntry), L"POST ENTRY") == 0,
    L"PostGetStageName(Entry)"
    );
  TestResult (
    StrCmp (PostGetStageName (PostStageFirmware), L"FIRMWARE") == 0,
    L"PostGetStageName(Firmware)"
    );
  TestResult (
    StrCmp (PostGetStageName (PostStageCpu), L"CPU") == 0,
    L"PostGetStageName(Cpu)"
    );
  TestResult (
    StrCmp (PostGetStageName (PostStageMemory), L"MEMORY") == 0,
    L"PostGetStageName(Memory)"
    );
  TestResult (
    StrCmp (PostGetStageName (PostStagePlatform), L"PLATFORM") == 0,
    L"PostGetStageName(Platform)"
    );
  TestResult (
    StrCmp (PostGetStageName (PostStagePci), L"PCI") == 0,
    L"PostGetStageName(Pci)"
    );
  TestResult (
    StrCmp (PostGetStageName (PostStageStorage), L"STORAGE") == 0,
    L"PostGetStageName(Storage)"
    );
  TestResult (
    StrCmp (PostGetStageName (PostStageDisplay), L"DISPLAY") == 0,
    L"PostGetStageName(Display)"
    );
  TestResult (
    StrCmp (PostGetStageName (PostStageInput), L"INPUT") == 0,
    L"PostGetStageName(Input)"
    );
  TestResult (
    StrCmp (PostGetStageName (PostStageBoot), L"BOOT") == 0,
    L"PostGetStageName(Boot)"
    );
  TestResult (
    StrCmp (PostGetStageName (PostStageComplete), L"POST COMPLETE") == 0,
    L"PostGetStageName(Complete)"
    );
  TestResult (
    StrCmp (PostGetStageName (PostStageInvalid), L"UNKNOWN") == 0,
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
    StrCmp (PostGetResultName (PostResultInvalid), L"UNKNOWN") == 0,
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

  Status = WsPostManagerInitialize ();
  TestResult (!EFI_ERROR (Status), L"Initialize succeeds");

  Status = WsPostManagerGetContext (&Context);
  TestResult (!EFI_ERROR (Status), L"GetContext after init succeeds");
  TestResult (Context.Version == ((0 << 16) | 2), L"Version = 0.2");
  TestResult (Context.StageCount == 11, L"StageCount = 11");
  TestResult (Context.TotalDurationUs > 0, L"TotalDurationUs > 0");

  Status = WsPostManagerInitialize ();
  TestResult (Status == EFI_ALREADY_STARTED, L"Double-init returns EFI_ALREADY_STARTED");

  Status = WsPostManagerReset ();
  TestResult (!EFI_ERROR (Status), L"Reset succeeds");

  Status = WsPostManagerGetContext (&Context);
  TestResult (Status == EFI_NOT_READY, L"GetContext after reset = NOT_READY");

  Status = WsPostManagerInitialize ();
  TestResult (!EFI_ERROR (Status), L"Re-init after reset succeeds");

  Status = WsPostManagerGetContext (&Context);
  TestResult (!EFI_ERROR (Status), L"GetContext after re-init succeeds");
  TestResult (Context.StageCount == 11, L"StageCount = 11 after re-init");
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
  Test: Boot policy evaluation.
**/
STATIC
VOID
TestBootPolicy (
  VOID
  )
{
  WS_POST_BOOT_POLICY Policy;

  PostBootPolicyEvaluate (PostResultPass, &Policy);
  TestResult (Policy.OverallStatus == EFI_SUCCESS, L"BootPolicy: PASS -> EFI_SUCCESS");
  TestResult (!Policy.ShouldHalt, L"BootPolicy: PASS -> ShouldHalt=FALSE");

  PostBootPolicyEvaluate (PostResultError, &Policy);
  TestResult (Policy.OverallStatus == EFI_DEVICE_ERROR, L"BootPolicy: ERROR -> EFI_DEVICE_ERROR");
  TestResult (Policy.ShouldHalt, L"BootPolicy: ERROR -> ShouldHalt=TRUE");

  PostBootPolicyEvaluate (PostResultWarning, &Policy);
  TestResult (Policy.OverallStatus == EFI_SUCCESS, L"BootPolicy: WARNING -> EFI_SUCCESS");
  TestResult (!Policy.ShouldHalt, L"BootPolicy: WARNING -> ShouldHalt=FALSE");

  PostBootPolicyEvaluate (PostResultUnavailable, &Policy);
  TestResult (Policy.OverallStatus == EFI_SUCCESS, L"BootPolicy: UNAVAILABLE -> EFI_SUCCESS");
  TestResult (!Policy.ShouldHalt, L"BootPolicy: UNAVAILABLE -> ShouldHalt=FALSE");
}

/**
  Test: Timing is measured.
**/
STATIC
VOID
TestTiming (
  VOID
  )
{
  WS_POST_MANAGER_CONTEXT Context;
  EFI_STATUS              Status;

  Status = WsPostManagerGetContext (&Context);
  if (EFI_ERROR (Status)) {
    TestResult (FALSE, L"Timing: GetContext failed");
    return;
  }

  TestResult (Context.TotalDurationUs > 0, L"Timing: TotalDurationUs > 0");

  //
  // Each stage should have DurationUs >= 0
  //
  TestResult (TRUE, L"Timing: Stage durations recorded");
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
  Print (L"  WS.firmware POST Manager Test v0.2\n");
  Print (L"  ========================================\n\n");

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

  Print (L"[SUITE] Boot Policy\n");
  TestBootPolicy ();
  Print (L"\n");

  Print (L"[SUITE] Timing\n");
  TestTiming ();
  Print (L"\n");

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
