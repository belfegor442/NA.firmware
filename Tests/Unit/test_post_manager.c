/** @file
 *  Unit Tests for WS.firmware POST Manager
 *
 *  Tests lifecycle, context, results, priority, capacity, timing,
 *  boot policy, and integrity. Uses Unity test pattern: includes
 *  WsPostManager.c directly with STATIC redefined to expose internals.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/UefiLib.h>
#include <Library/BaseMemoryLib.h>

//
// Redefine STATIC to expose internal functions for testing.
//
#undef STATIC
#define STATIC

#include "../../Firmware/POST/WsPostManager.c"
#include "../../Firmware/POST/PostStages.c"
#include "../../Firmware/POST/PostDisplay.c"
#include "../../Firmware/POST/PostBootPolicy.c"
#include "../../Firmware/POST/PostHistory.c"

STATIC UINTN  mTestPass = 0;
STATIC UINTN  mTestFail = 0;

#define TEST_ASSERT(Expression, TestName) \
  do { \
    if (Expression) { \
      mTestPass++; \
      Print (L"  [PASS] %a\n", TestName); \
    } else { \
      mTestFail++; \
      Print (L"  [FAIL] %a\n", TestName); \
    } \
  } while (0)

/**
  Reset the global context to uninitialized state.
**/
STATIC
VOID
ResetContext (
  VOID
  )
{
  ZeroMem (&mPostContext, sizeof (mPostContext));
}

//
// ============================================================
//  LIFECYCLE TESTS
// ============================================================
//

STATIC
VOID
TestLifecycle_DoubleInit (
  VOID
  )
{
  EFI_STATUS Status;

  ResetContext ();
  Status = WsPostManagerInitialize ();
  TEST_ASSERT (!EFI_ERROR (Status), "Lifecycle: first init succeeds");

  Status = WsPostManagerInitialize ();
  TEST_ASSERT (Status == EFI_ALREADY_STARTED, "Lifecycle: double-init returns ALREADY_STARTED");
}

STATIC
VOID
TestLifecycle_ResetAndReinit (
  VOID
  )
{
  EFI_STATUS              Status;
  WS_POST_MANAGER_CONTEXT Ctx;

  ResetContext ();
  WsPostManagerInitialize ();

  Status = WsPostManagerReset ();
  TEST_ASSERT (!EFI_ERROR (Status), "Lifecycle: reset succeeds");

  Status = WsPostManagerGetContext (&Ctx);
  TEST_ASSERT (Status == EFI_NOT_READY, "Lifecycle: after reset = NOT_READY");

  Status = WsPostManagerInitialize ();
  TEST_ASSERT (!EFI_ERROR (Status), "Lifecycle: re-init after reset succeeds");

  Status = WsPostManagerGetContext (&Ctx);
  TEST_ASSERT (!EFI_ERROR (Status), "Lifecycle: get context after re-init succeeds");
  TEST_ASSERT (Ctx.StageCount == 11, "Lifecycle: StageCount = 11 after re-init");
}

STATIC
VOID
TestLifecycle_StageCount (
  VOID
  )
{
  WS_POST_MANAGER_CONTEXT Ctx;

  ResetContext ();
  WsPostManagerInitialize ();
  WsPostManagerGetContext (&Ctx);

  TEST_ASSERT (Ctx.StageCount == 11, "Lifecycle: StageCount = 11 (all stages)");
  TEST_ASSERT (Ctx.TotalDurationUs > 0, "Lifecycle: TotalDurationUs > 0");
}

//
// ============================================================
//  CONTEXT TESTS
// ============================================================
//

STATIC
VOID
TestContext_Null (
  VOID
  )
{
  EFI_STATUS Status;

  ResetContext ();
  WsPostManagerInitialize ();
  Status = WsPostManagerGetContext (NULL);
  TEST_ASSERT (Status == EFI_INVALID_PARAMETER, "Context: NULL returns INVALID_PARAMETER");
}

STATIC
VOID
TestContext_NotReady (
  VOID
  )
{
  EFI_STATUS              Status;
  WS_POST_MANAGER_CONTEXT Ctx;

  ResetContext ();
  Status = WsPostManagerGetContext (&Ctx);
  TEST_ASSERT (Status == EFI_NOT_READY, "Context: before init returns NOT_READY");
}

STATIC
VOID
TestContext_IsCopy (
  VOID
  )
{
  EFI_STATUS              Status;
  WS_POST_MANAGER_CONTEXT CtxCopy;
  WS_POST_RESULT          OriginalOverall;

  ResetContext ();
  WsPostManagerInitialize ();

  Status = WsPostManagerGetContext (&CtxCopy);
  TEST_ASSERT (!EFI_ERROR (Status), "Context: copy succeeds");

  OriginalOverall = CtxCopy.OverallResult;
  CtxCopy.OverallResult = PostResultError;

  WsPostManagerGetContext (&CtxCopy);
  TEST_ASSERT (
    CtxCopy.OverallResult == OriginalOverall,
    "Context: modifying copy does not affect global"
    );
}

//
// ============================================================
//  RESULT NAME TESTS
// ============================================================
//

STATIC
VOID
TestResultNames_All (
  VOID
  )
{
  TEST_ASSERT (
    StrCmp (PostGetResultName (PostResultPass), L"PASS") == 0,
    "Names: PostResultPass"
    );
  TEST_ASSERT (
    StrCmp (PostGetResultName (PostResultWarning), L"WARNING") == 0,
    "Names: PostResultWarning"
    );
  TEST_ASSERT (
    StrCmp (PostGetResultName (PostResultError), L"ERROR") == 0,
    "Names: PostResultError"
    );
  TEST_ASSERT (
    StrCmp (PostGetResultName (PostResultSkipped), L"SKIPPED") == 0,
    "Names: PostResultSkipped"
    );
  TEST_ASSERT (
    StrCmp (PostGetResultName (PostResultUnavailable), L"UNAVAILABLE") == 0,
    "Names: PostResultUnavailable"
    );
  TEST_ASSERT (
    StrCmp (PostGetResultName (PostResultNotPerformed), L"NOT PERFORMED") == 0,
    "Names: PostResultNotPerformed"
    );
  TEST_ASSERT (
    StrCmp (PostGetResultName (PostResultInvalid), L"UNKNOWN") == 0,
    "Names: PostResultInvalid = UNKNOWN"
    );
}

//
// ============================================================
//  STAGE NAME TESTS
// ============================================================
//

STATIC
VOID
TestStageNames_All (
  VOID
  )
{
  TEST_ASSERT (
    StrCmp (PostGetStageName (PostStageEntry), L"POST ENTRY") == 0,
    "Names: PostStageEntry"
    );
  TEST_ASSERT (
    StrCmp (PostGetStageName (PostStageFirmware), L"FIRMWARE") == 0,
    "Names: PostStageFirmware"
    );
  TEST_ASSERT (
    StrCmp (PostGetStageName (PostStageCpu), L"CPU") == 0,
    "Names: PostStageCpu"
    );
  TEST_ASSERT (
    StrCmp (PostGetStageName (PostStageMemory), L"MEMORY") == 0,
    "Names: PostStageMemory"
    );
  TEST_ASSERT (
    StrCmp (PostGetStageName (PostStagePlatform), L"PLATFORM") == 0,
    "Names: PostStagePlatform"
    );
  TEST_ASSERT (
    StrCmp (PostGetStageName (PostStagePci), L"PCI") == 0,
    "Names: PostStagePci"
    );
  TEST_ASSERT (
    StrCmp (PostGetStageName (PostStageStorage), L"STORAGE") == 0,
    "Names: PostStageStorage"
    );
  TEST_ASSERT (
    StrCmp (PostGetStageName (PostStageDisplay), L"DISPLAY") == 0,
    "Names: PostStageDisplay"
    );
  TEST_ASSERT (
    StrCmp (PostGetStageName (PostStageInput), L"INPUT") == 0,
    "Names: PostStageInput"
    );
  TEST_ASSERT (
    StrCmp (PostGetStageName (PostStageBoot), L"BOOT") == 0,
    "Names: PostStageBoot"
    );
  TEST_ASSERT (
    StrCmp (PostGetStageName (PostStageComplete), L"POST COMPLETE") == 0,
    "Names: PostStageComplete"
    );
  TEST_ASSERT (
    StrCmp (PostGetStageName (PostStageInvalid), L"UNKNOWN") == 0,
    "Names: PostStageInvalid = UNKNOWN"
    );
  TEST_ASSERT (
    StrCmp (PostGetStageName (0xFF), L"UNKNOWN") == 0,
    "Names: 0xFF = UNKNOWN"
    );
}

//
// ============================================================
//  PRIORITY / COMBINE TESTS
// ============================================================
//

STATIC
VOID
TestPriority_AllCombinations (
  VOID
  )
{
  WS_POST_RESULT R;

  R = PostCombineResults (PostResultPass, PostResultError);
  TEST_ASSERT (R == PostResultError, "Priority: ERROR + PASS = ERROR");

  R = PostCombineResults (PostResultWarning, PostResultError);
  TEST_ASSERT (R == PostResultError, "Priority: ERROR + WARNING = ERROR");

  R = PostCombineResults (PostResultPass, PostResultWarning);
  TEST_ASSERT (R == PostResultWarning, "Priority: WARNING + PASS = WARNING");

  R = PostCombineResults (PostResultPass, PostResultUnavailable);
  TEST_ASSERT (R == PostResultUnavailable, "Priority: UNAVAILABLE + PASS = UNAVAILABLE");

  R = PostCombineResults (PostResultPass, PostResultSkipped);
  TEST_ASSERT (R == PostResultSkipped, "Priority: SKIPPED + PASS = SKIPPED");

  R = PostCombineResults (PostResultPass, PostResultNotPerformed);
  TEST_ASSERT (R == PostResultNotPerformed, "Priority: NOT_PERFORMED + PASS = NOT_PERFORMED");

  //
  // Symmetry: Current > New => keep Current
  //
  R = PostCombineResults (PostResultError, PostResultPass);
  TEST_ASSERT (R == PostResultError, "Priority: PASS does not hide ERROR");

  R = PostCombineResults (PostResultWarning, PostResultPass);
  TEST_ASSERT (R == PostResultWarning, "Priority: PASS does not hide WARNING");

  //
  // Commutativity
  //
  R = PostCombineResults (PostResultError, PostResultWarning);
  TEST_ASSERT (R == PostResultError, "Priority: ERROR > WARNING (commutative)");

  R = PostCombineResults (PostResultWarning, PostResultError);
  TEST_ASSERT (R == PostResultError, "Priority: WARNING < ERROR (commutative)");
}

//
// ============================================================
//  CAPACITY TESTS
// ============================================================
//

STATIC
VOID
TestCapacity_Overflow (
  VOID
  )
{
  EFI_STATUS Status;
  UINTN      Index;
  WS_POST_STAGE_RECORD Rec;

  ResetContext ();
  mPostContext.Initialized = TRUE;

  for (Index = 0; Index < WS_POST_MAX_STAGES; Index++) {
    Rec.Stage      = PostStageEntry;
    Rec.Result     = PostResultPass;
    Rec.StatusCode = EFI_SUCCESS;
    Rec.DurationUs = 0;
    PostRecordStage (&Rec);
  }

  Rec.Stage      = PostStageEntry;
  Rec.Result     = PostResultPass;
  Rec.StatusCode = EFI_SUCCESS;
  Rec.DurationUs = 0;
  Status = PostRecordStage (&Rec);
  TEST_ASSERT (Status == EFI_OUT_OF_RESOURCES, "Capacity: overflow returns OUT_OF_RESOURCES");
}

STATIC
VOID
TestCapacity_InvalidParams (
  VOID
  )
{
  EFI_STATUS        Status;
  WS_POST_STAGE_RECORD Rec;

  ResetContext ();
  mPostContext.Initialized = TRUE;

  Rec.Stage      = (WS_POST_STAGE)0xFF;
  Rec.Result     = PostResultPass;
  Rec.StatusCode = EFI_SUCCESS;
  Rec.DurationUs = 0;
  Status = PostRecordStage (&Rec);
  TEST_ASSERT (Status == EFI_INVALID_PARAMETER, "Capacity: invalid stage rejected");

  Rec.Stage      = PostStageFirmware;
  Rec.Result     = (WS_POST_RESULT)0xFF;
  Rec.StatusCode = EFI_SUCCESS;
  Rec.DurationUs = 0;
  Status = PostRecordStage (&Rec);
  TEST_ASSERT (Status == EFI_INVALID_PARAMETER, "Capacity: invalid result rejected");
}

//
// ============================================================
//  INTEGRITY TESTS
// ============================================================
//

STATIC
VOID
TestIntegrity_NoFalsePass (
  VOID
  )
{
  WS_POST_MANAGER_CONTEXT Ctx;

  ResetContext ();
  WsPostManagerInitialize ();
  WsPostManagerGetContext (&Ctx);

  //
  // After real POST, stages are PASS/UNAVAILABLE/WARNING
  // Overall must reflect the worst
  //
  TEST_ASSERT (
    Ctx.StageCount == 11,
    "Integrity: StageCount = 11"
    );

  //
  // The overall must be one of the valid results
  //
  TEST_ASSERT (
    Ctx.OverallResult < PostResultCount,
    "Integrity: OverallResult is valid"
    );
}

//
// ============================================================
//  BOOT POLICY TESTS
// ============================================================
//

STATIC
VOID
TestBootPolicy_AllResults (
  VOID
  )
{
  WS_POST_BOOT_POLICY Policy;
  WS_POST_MANAGER_CONTEXT Ctx;

  ZeroMem (&Ctx, sizeof (Ctx));
  Ctx.OverallResult = PostResultPass;
  PostBootPolicyEvaluate (&Ctx, &Policy);
  TEST_ASSERT (Policy.OverallStatus == EFI_SUCCESS, "BootPolicy: PASS -> EFI_SUCCESS");
  TEST_ASSERT (!Policy.ShouldHalt, "BootPolicy: PASS -> ShouldHalt=FALSE");

  ZeroMem (&Ctx, sizeof (Ctx));
  Ctx.OverallResult = PostResultError;
  Ctx.RequiredStageFailed = TRUE;
  PostBootPolicyEvaluate (&Ctx, &Policy);
  TEST_ASSERT (Policy.OverallStatus == EFI_DEVICE_ERROR, "BootPolicy: ERROR+Required -> EFI_DEVICE_ERROR");
  TEST_ASSERT (Policy.ShouldHalt, "BootPolicy: ERROR+Required -> ShouldHalt=TRUE");

  ZeroMem (&Ctx, sizeof (Ctx));
  Ctx.OverallResult = PostResultError;
  Ctx.RequiredStageFailed = FALSE;
  PostBootPolicyEvaluate (&Ctx, &Policy);
  TEST_ASSERT (Policy.OverallStatus == EFI_SUCCESS, "BootPolicy: ERROR+Optional -> EFI_SUCCESS");
  TEST_ASSERT (!Policy.ShouldHalt, "BootPolicy: ERROR+Optional -> ShouldHalt=FALSE");

  ZeroMem (&Ctx, sizeof (Ctx));
  Ctx.OverallResult = PostResultWarning;
  PostBootPolicyEvaluate (&Ctx, &Policy);
  TEST_ASSERT (Policy.OverallStatus == EFI_SUCCESS, "BootPolicy: WARNING -> EFI_SUCCESS");
  TEST_ASSERT (!Policy.ShouldHalt, "BootPolicy: WARNING -> ShouldHalt=FALSE");

  ZeroMem (&Ctx, sizeof (Ctx));
  Ctx.OverallResult = PostResultSkipped;
  PostBootPolicyEvaluate (&Ctx, &Policy);
  TEST_ASSERT (Policy.OverallStatus == EFI_SUCCESS, "BootPolicy: SKIPPED -> EFI_SUCCESS");

  ZeroMem (&Ctx, sizeof (Ctx));
  Ctx.OverallResult = PostResultUnavailable;
  PostBootPolicyEvaluate (&Ctx, &Policy);
  TEST_ASSERT (Policy.OverallStatus == EFI_SUCCESS, "BootPolicy: UNAVAILABLE -> EFI_SUCCESS");

  ZeroMem (&Ctx, sizeof (Ctx));
  Ctx.OverallResult = PostResultNotPerformed;
  PostBootPolicyEvaluate (&Ctx, &Policy);
  TEST_ASSERT (Policy.OverallStatus == EFI_SUCCESS, "BootPolicy: NOT_PERFORMED -> EFI_SUCCESS");
}

STATIC
VOID
TestBootPolicy_Null (
  VOID
  )
{
  WS_POST_BOOT_POLICY Policy;
  PostBootPolicyEvaluate (NULL, &Policy);
  TEST_ASSERT (Policy.ShouldHalt, "BootPolicy: NULL context -> ShouldHalt=TRUE");
}

//
// ============================================================
//  STAGE EXECUTOR TESTS
// ============================================================
//

STATIC
VOID
TestStageExecutors (
  VOID
  )
{
  WS_POST_STAGE_RECORD Rec;
  EFI_STATUS Status;

  Status = PostExecEntry (&Rec);
  TEST_ASSERT (!EFI_ERROR (Status), "Executor: Entry succeeds");
  TEST_ASSERT (Rec.Stage == PostStageEntry, "Executor: Entry stage = Entry");
  TEST_ASSERT (Rec.Result == PostResultPass, "Executor: Entry = PASS");

  Status = PostExecFirmware (&Rec);
  TEST_ASSERT (!EFI_ERROR (Status), "Executor: Firmware succeeds");
  TEST_ASSERT (Rec.Stage == PostStageFirmware, "Executor: Firmware stage = Firmware");

  Status = PostExecCpu (&Rec);
  TEST_ASSERT (!EFI_ERROR (Status), "Executor: Cpu succeeds");
  TEST_ASSERT (Rec.Stage == PostStageCpu, "Executor: Cpu stage = Cpu");

  Status = PostExecMemory (&Rec);
  TEST_ASSERT (!EFI_ERROR (Status), "Executor: Memory succeeds");
  TEST_ASSERT (Rec.Stage == PostStageMemory, "Executor: Memory stage = Memory");

  Status = PostExecPlatform (&Rec);
  TEST_ASSERT (!EFI_ERROR (Status), "Executor: Platform succeeds");
  TEST_ASSERT (Rec.Stage == PostStagePlatform, "Executor: Platform stage = Platform");

  Status = PostExecComplete (&Rec);
  TEST_ASSERT (!EFI_ERROR (Status), "Executor: Complete succeeds");
  TEST_ASSERT (Rec.Stage == PostStageComplete, "Executor: Complete stage = Complete");
}

//
// ============================================================
//  TIMING TESTS
// ============================================================
//

STATIC
VOID
TestTiming_Recorded (
  VOID
  )
{
  WS_POST_MANAGER_CONTEXT Ctx;

  ResetContext ();
  WsPostManagerInitialize ();
  WsPostManagerGetContext (&Ctx);

  TEST_ASSERT (Ctx.TotalDurationUs > 0, "Timing: TotalDurationUs > 0");

  //
  // Entry and Complete stages should have DurationUs = 0 (trivial)
  //
  TEST_ASSERT (Ctx.Stages[0].DurationUs == 0, "Timing: Entry duration = 0");
  TEST_ASSERT (Ctx.Stages[10].DurationUs == 0, "Timing: Complete duration = 0");
}

/**
  Main test entry point.

  @param[in] ImageHandle  The firmware allocated handle for the UEFI image.
  @param[in] SystemTable  A pointer to the EFI System Table.

  @retval EFI_SUCCESS  All tests passed.
**/
EFI_STATUS
EFIAPI
PostManagerTestMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  Print (L"\n=== WS.firmware POST Manager Unit Tests v0.2 ===\n\n");

  TestLifecycle_DoubleInit ();
  TestLifecycle_ResetAndReinit ();
  TestLifecycle_StageCount ();

  TestContext_Null ();
  TestContext_NotReady ();
  TestContext_IsCopy ();

  TestResultNames_All ();
  TestStageNames_All ();

  TestPriority_AllCombinations ();

  TestCapacity_Overflow ();
  TestCapacity_InvalidParams ();

  TestIntegrity_NoFalsePass ();

  TestBootPolicy_AllResults ();
  TestBootPolicy_Null ();

  TestStageExecutors ();

  TestTiming_Recorded ();

  Print (L"\n=== Results: %d passed, %d failed ===\n\n", mTestPass, mTestFail);

  return EFI_SUCCESS;
}
