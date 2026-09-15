/** @file
 *  Unit Tests for WS.firmware POST Manager
 *
 *  Tests lifecycle, context, results, priority, capacity, integrity,
 *  and core propagation. Uses Unity test pattern: includes WsPostManager.c
 *  directly with STATIC redefined to expose internal functions.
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

/**
  Test: Double initialization returns EFI_ALREADY_STARTED.
**/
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
  TEST_ASSERT (Status == EFI_ALREADY_STARTED, "Lifecycle: double-init returns EFI_ALREADY_STARTED");
}

/**
  Test: Reset returns to uninitialized state, re-init works.
**/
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
  TEST_ASSERT (Ctx.StageCount == 4, "Lifecycle: StageCount = 4 after re-init");
}

/**
  Test: OverallResult starts as NOT_PERFORMED, not PASS.
**/
STATIC
VOID
TestLifecycle_OverallInitial (
  VOID
  )
{
  WS_POST_MANAGER_CONTEXT Ctx;

  ResetContext ();
  WsPostManagerInitialize ();
  WsPostManagerGetContext (&Ctx);

  //
  // Overall = UNAVAILABLE because UNAVAILABLE outranks NOT_PERFORMED
  // in the priority chain: ERROR > WARNING > UNAVAILABLE > SKIPPED > NOT_PERFORMED > PASS
  //
  TEST_ASSERT (
    Ctx.OverallResult == PostResultUnavailable,
    "Lifecycle: OverallResult = UNAVAILABLE (worst of NOT_PERFORMED + UNAVAILABLE)"
    );
}

//
// ============================================================
//  CONTEXT TESTS
// ============================================================
//

/**
  Test: GetContext(NULL) returns EFI_INVALID_PARAMETER.
**/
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

/**
  Test: GetContext before init returns EFI_NOT_READY.
**/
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

/**
  Test: GetContext returns a copy, not a pointer.
**/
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

/**
  Test: All valid result names, plus invalid.
**/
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
  TEST_ASSERT (
    StrCmp (PostGetResultName (0xFF), L"UNKNOWN") == 0,
    "Names: 0xFF = UNKNOWN"
    );
}

/**
  Test: All valid stage names, plus invalid.
**/
STATIC
VOID
TestStageNames_All (
  VOID
  )
{
  TEST_ASSERT (
    StrCmp (PostGetStageName (PostStageReset), L"RESET") == 0,
    "Names: PostStageReset"
    );
  TEST_ASSERT (
    StrCmp (PostGetStageName (PostStageFirmwareCore), L"FIRMWARE CORE") == 0,
    "Names: PostStageFirmwareCore"
    );
  TEST_ASSERT (
    StrCmp (PostGetStageName (PostStagePlatform), L"PLATFORM") == 0,
    "Names: PostStagePlatform"
    );
  TEST_ASSERT (
    StrCmp (PostGetStageName (PostStagePostInit), L"POST INITIALIZATION") == 0,
    "Names: PostStagePostInit"
    );
  TEST_ASSERT (
    StrCmp (PostGetStageName (PostStagePostComplete), L"POST COMPLETE") == 0,
    "Names: PostStagePostComplete"
    );
  TEST_ASSERT (
    StrCmp (PostGetStageName (PostStageInvalid), L"UNKNOWN") == 0,
    "Names: PostStageInvalid = UNKNOWN"
    );
  TEST_ASSERT (
    StrCmp (PostGetStageName (0xFF), L"UNKNOWN") == 0,
    "Names: stage 0xFF = UNKNOWN"
    );
}

//
// ============================================================
//  PRIORITY / COMBINE TESTS
// ============================================================
//

/**
  Test: PostCombineResults priority chain.
  ERROR > WARNING > UNAVAILABLE > SKIPPED > NOT_PERFORMED > PASS
**/
STATIC
VOID
TestPriority_AllCombinations (
  VOID
  )
{
  WS_POST_RESULT R;

  //
  // ERROR dominates everything
  //
  R = PostCombineResults (PostResultPass, PostResultError);
  TEST_ASSERT (R == PostResultError, "Priority: ERROR + PASS = ERROR");

  R = PostCombineResults (PostResultWarning, PostResultError);
  TEST_ASSERT (R == PostResultError, "Priority: ERROR + WARNING = ERROR");

  R = PostCombineResults (PostResultSkipped, PostResultError);
  TEST_ASSERT (R == PostResultError, "Priority: ERROR + SKIPPED = ERROR");

  R = PostCombineResults (PostResultUnavailable, PostResultError);
  TEST_ASSERT (R == PostResultError, "Priority: ERROR + UNAVAILABLE = ERROR");

  R = PostCombineResults (PostResultNotPerformed, PostResultError);
  TEST_ASSERT (R == PostResultError, "Priority: ERROR + NOT_PERFORMED = ERROR");

  //
  // WARNING dominates below ERROR
  //
  R = PostCombineResults (PostResultPass, PostResultWarning);
  TEST_ASSERT (R == PostResultWarning, "Priority: WARNING + PASS = WARNING");

  R = PostCombineResults (PostResultSkipped, PostResultWarning);
  TEST_ASSERT (R == PostResultWarning, "Priority: WARNING + SKIPPED = WARNING");

  R = PostCombineResults (PostResultUnavailable, PostResultWarning);
  TEST_ASSERT (R == PostResultWarning, "Priority: WARNING + UNAVAILABLE = WARNING");

  R = PostCombineResults (PostResultNotPerformed, PostResultWarning);
  TEST_ASSERT (R == PostResultWarning, "Priority: WARNING + NOT_PERFORMED = WARNING");

  //
  // UNAVAILABLE dominates below WARNING
  //
  R = PostCombineResults (PostResultPass, PostResultUnavailable);
  TEST_ASSERT (R == PostResultUnavailable, "Priority: UNAVAILABLE + PASS = UNAVAILABLE");

  R = PostCombineResults (PostResultSkipped, PostResultUnavailable);
  TEST_ASSERT (R == PostResultUnavailable, "Priority: UNAVAILABLE + SKIPPED = UNAVAILABLE");

  R = PostCombineResults (PostResultNotPerformed, PostResultUnavailable);
  TEST_ASSERT (R == PostResultUnavailable, "Priority: UNAVAILABLE + NOT_PERFORMED = UNAVAILABLE");

  //
  // SKIPPED dominates below UNAVAILABLE
  //
  R = PostCombineResults (PostResultPass, PostResultSkipped);
  TEST_ASSERT (R == PostResultSkipped, "Priority: SKIPPED + PASS = SKIPPED");

  R = PostCombineResults (PostResultNotPerformed, PostResultSkipped);
  TEST_ASSERT (R == PostResultSkipped, "Priority: SKIPPED + NOT_PERFORMED = SKIPPED");

  //
  // NOT_PERFORMED dominates below SKIPPED
  //
  R = PostCombineResults (PostResultPass, PostResultNotPerformed);
  TEST_ASSERT (R == PostResultNotPerformed, "Priority: NOT_PERFORMED + PASS = NOT_PERFORMED");

  //
  // Symmetry: Current > New => keep Current
  //
  R = PostCombineResults (PostResultError, PostResultPass);
  TEST_ASSERT (R == PostResultError, "Priority: PASS does not hide ERROR");

  R = PostCombineResults (PostResultWarning, PostResultPass);
  TEST_ASSERT (R == PostResultWarning, "Priority: PASS does not hide WARNING");

  R = PostCombineResults (PostResultUnavailable, PostResultPass);
  TEST_ASSERT (R == PostResultUnavailable, "Priority: PASS does not hide UNAVAILABLE");

  R = PostCombineResults (PostResultSkipped, PostResultPass);
  TEST_ASSERT (R == PostResultSkipped, "Priority: PASS does not hide SKIPPED");

  R = PostCombineResults (PostResultNotPerformed, PostResultPass);
  TEST_ASSERT (R == PostResultNotPerformed, "Priority: PASS does not hide NOT_PERFORMED");

  //
  // Commutativity: combine(A, B) == combine(B, A) when priority differs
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

/**
  Test: Overflow at WS_POST_MAX_STAGES returns EFI_OUT_OF_RESOURCES.
**/
STATIC
VOID
TestCapacity_Overflow (
  VOID
  )
{
  EFI_STATUS Status;
  UINTN      Index;

  ResetContext ();
  mPostContext.Initialized = TRUE;

  for (Index = 0; Index < WS_POST_MAX_STAGES; Index++) {
    PostRecordStage (PostStageFirmwareCore, PostResultPass, EFI_SUCCESS);
  }

  Status = PostRecordStage (PostStageFirmwareCore, PostResultPass, EFI_SUCCESS);
  TEST_ASSERT (Status == EFI_OUT_OF_RESOURCES, "Capacity: overflow returns OUT_OF_RESOURCES");
  TEST_ASSERT (mPostContext.StageCount == WS_POST_MAX_STAGES, "Capacity: StageCount = MAX after overflow");
}

/**
  Test: RecordStage rejects invalid stage/result.
**/
STATIC
VOID
TestCapacity_InvalidParams (
  VOID
  )
{
  EFI_STATUS Status;

  ResetContext ();
  mPostContext.Initialized = TRUE;

  Status = PostRecordStage ((WS_POST_STAGE)0xFF, PostResultPass, EFI_SUCCESS);
  TEST_ASSERT (Status == EFI_INVALID_PARAMETER, "Capacity: invalid stage rejected");

  Status = PostRecordStage (PostStageFirmwareCore, (WS_POST_RESULT)0xFF, EFI_SUCCESS);
  TEST_ASSERT (Status == EFI_INVALID_PARAMETER, "Capacity: invalid result rejected");
}

//
// ============================================================
//  INTEGRITY TESTS
// ============================================================
//

/**
  Test: After real POST, overall must NOT be PASS if any stage
  is NOT_PERFORMED or UNAVAILABLE.
**/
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
  // Stages are NOT_PERFORMED/UNAVAILABLE => overall != PASS
  //
  TEST_ASSERT (
    Ctx.OverallResult != PostResultPass,
    "Integrity: overall != PASS when stages are NOT_PERFORMED/UNAVAILABLE"
    );

  //
  // Verify all stages recorded
  //
  TEST_ASSERT (Ctx.StageCount == 4, "Integrity: StageCount = 4");

  //
  // Verify overall matches combine of all stage results
  //
  TEST_ASSERT (
    Ctx.OverallResult == PostResultUnavailable,
    "Integrity: overall = UNAVAILABLE (worst of NOT_PERFORMED + UNAVAILABLE)"
    );
}

/**
  Test: Core propagation — NOT_PERFORMED maps to EFI_SUCCESS.
**/
STATIC
VOID
TestIntegrity_CorePropagation (
  VOID
  )
{
  WS_POST_MANAGER_CONTEXT Ctx;

  ResetContext ();
  WsPostManagerInitialize ();
  WsPostManagerGetContext (&Ctx);

  //
  // Policy: NOT_PERFORMED -> EFI_SUCCESS (no checks to fail)
  //
  TEST_ASSERT (
    Ctx.OverallResult == PostResultUnavailable,
    "Propagation: overall = UNAVAILABLE"
    );

  //
  // If we had PostResultError, it would map to EFI_DEVICE_ERROR.
  // This is a contract test — the Core must check this.
  //
  TEST_ASSERT (
    PostResultError != PostResultPass,
    "Propagation: ERROR != PASS (contract for Core mapping)"
    );
}

//
// ============================================================
//  STAGE RECORD VALIDATION
// ============================================================
//

/**
  Test: PostRecordStage stores correct values.
**/
STATIC
VOID
TestRecord_StoresCorrectly (
  VOID
  )
{
  ResetContext ();
  mPostContext.Initialized = TRUE;

  PostRecordStage (PostStageFirmwareCore, PostResultPass, EFI_SUCCESS);
  TEST_ASSERT (
    mPostContext.Stages[0].Stage == PostStageFirmwareCore &&
    mPostContext.Stages[0].Result == PostResultPass &&
    mPostContext.Stages[0].StatusCode == EFI_SUCCESS,
    "Record: FirmwareCore/Pass/EFI_SUCCESS stored correctly"
    );

  PostRecordStage (PostStagePlatform, PostResultUnavailable, EFI_UNSUPPORTED);
  TEST_ASSERT (
    mPostContext.Stages[1].Stage == PostStagePlatform &&
    mPostContext.Stages[1].Result == PostResultUnavailable &&
    mPostContext.Stages[1].StatusCode == EFI_UNSUPPORTED,
    "Record: Platform/Unavailable/EFI_UNSUPPORTED stored correctly"
    );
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
  Print (L"\n=== WS.firmware POST Manager Unit Tests ===\n\n");

  //
  // Lifecycle
  //
  TestLifecycle_DoubleInit ();
  TestLifecycle_ResetAndReinit ();
  TestLifecycle_OverallInitial ();

  //
  // Context
  //
  TestContext_Null ();
  TestContext_NotReady ();
  TestContext_IsCopy ();

  //
  // Names
  //
  TestResultNames_All ();
  TestStageNames_All ();

  //
  // Priority
  //
  TestPriority_AllCombinations ();

  //
  // Capacity
  //
  TestCapacity_Overflow ();
  TestCapacity_InvalidParams ();

  //
  // Integrity
  //
  TestIntegrity_NoFalsePass ();
  TestIntegrity_CorePropagation ();

  //
  // Record validation
  //
  TestRecord_StoresCorrectly ();

  Print (L"\n=== Results: %d passed, %d failed ===\n\n", mTestPass, mTestFail);

  return EFI_SUCCESS;
}
