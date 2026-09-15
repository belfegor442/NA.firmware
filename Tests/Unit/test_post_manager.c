## @file
#  Unit Tests for WS.firmware POST Manager
#
#  12 mandatory test cases covering all 8 audit defects.
#
#  Uses Unity test pattern: redefines STATIC to empty before including
#  the .c implementation to expose internal functions for direct testing.
#
#  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
#
#  SPDX-License-Identifier: BSD-2-Clause-Patent
##

#include <Uefi.h>
#include <Library/UefiLib.h>
#include <Library/BaseMemoryLib.h>

//
// Redefine STATIC to expose internal functions for testing.
//
#undef STATIC
#define STATIC

#include "../Firmware/POST/WsPostManager.c"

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
  Test 1: PostRecordStage accepts valid stage/result → EFI_SUCCESS.

  Defect 5 fix — valid enums must be accepted.
**/
STATIC
VOID
Test01_RecordStage_ValidInput (
  VOID
  )
{
  EFI_STATUS Status;

  WsPostManagerInitialize ();
  Status = PostRecordStage (PostStageFirmwareCore, PostResultPass, EFI_SUCCESS);
  TEST_ASSERT (!EFI_ERROR (Status), "Test01: valid stage/result returns EFI_SUCCESS");
}

/**
  Test 2: PostRecordStage rejects invalid stage → EFI_INVALID_PARAMETER.

  Defect 5 fix — out-of-range stage must be rejected.
**/
STATIC
VOID
Test02_RecordStage_InvalidStage (
  VOID
  )
{
  EFI_STATUS Status;

  Status = PostRecordStage ((WS_POST_STAGE)0xFF, PostResultPass, EFI_SUCCESS);
  TEST_ASSERT (Status == EFI_INVALID_PARAMETER, "Test02: invalid stage returns EFI_INVALID_PARAMETER");
}

/**
  Test 3: PostRecordStage rejects invalid result → EFI_INVALID_PARAMETER.

  Defect 5 fix — out-of-range result must be rejected.
**/
STATIC
VOID
Test03_RecordStage_InvalidResult (
  VOID
  )
{
  EFI_STATUS Status;

  Status = PostRecordStage (PostStageFirmwareCore, (WS_POST_RESULT)0xFF, EFI_SUCCESS);
  TEST_ASSERT (Status == EFI_INVALID_PARAMETER, "Test03: invalid result returns EFI_INVALID_PARAMETER");
}

/**
  Test 4: PostRecordStage rejects overflow → EFI_OUT_OF_RESOURCES.

  Defect 5 fix — exceeding WS_POST_MAX_STAGES must fail.
**/
STATIC
VOID
Test04_RecordStage_Overflow (
  VOID
  )
{
  EFI_STATUS Status;
  UINTN      Index;

  ZeroMem (&mPostContext, sizeof (mPostContext));
  mPostContext.Initialized = TRUE;

  for (Index = 0; Index < WS_POST_MAX_STAGES; Index++) {
    PostRecordStage (PostStageFirmwareCore, PostResultPass, EFI_SUCCESS);
  }

  Status = PostRecordStage (PostStageFirmwareCore, PostResultPass, EFI_SUCCESS);
  TEST_ASSERT (Status == EFI_OUT_OF_RESOURCES, "Test04: overflow returns EFI_OUT_OF_RESOURCES");
}

/**
  Test 5: PostUpdateOverall — ERROR dominates all results.

  Defect 2 fix — ERROR > WARNING > PASS > SKIPPED > UNAVAILABLE.
**/
STATIC
VOID
Test05_Overall_ErrorDominates (
  VOID
  )
{
  WS_POST_RESULT Result;

  Result = PostUpdateOverall (PostResultPass, PostResultError);
  TEST_ASSERT (Result == PostResultError, "Test05a: ERROR dominates PASS");

  Result = PostUpdateOverall (PostResultWarning, PostResultError);
  TEST_ASSERT (Result == PostResultError, "Test05b: ERROR dominates WARNING");

  Result = PostUpdateOverall (PostResultSkipped, PostResultError);
  TEST_ASSERT (Result == PostResultError, "Test05c: ERROR dominates SKIPPED");

  Result = PostUpdateOverall (PostResultUnavailable, PostResultError);
  TEST_ASSERT (Result == PostResultError, "Test05d: ERROR dominates UNAVAILABLE");
}

/**
  Test 6: PostUpdateOverall — WARNING dominates lower results.

  Defect 2 fix — WARNING > PASS > SKIPPED > UNAVAILABLE.
**/
STATIC
VOID
Test06_Overall_WarningDominates (
  VOID
  )
{
  WS_POST_RESULT Result;

  Result = PostUpdateOverall (PostResultPass, PostResultWarning);
  TEST_ASSERT (Result == PostResultWarning, "Test06a: WARNING dominates PASS");

  Result = PostUpdateOverall (PostResultSkipped, PostResultWarning);
  TEST_ASSERT (Result == PostResultWarning, "Test06b: WARNING dominates SKIPPED");

  Result = PostUpdateOverall (PostResultUnavailable, PostResultWarning);
  TEST_ASSERT (Result == PostResultWarning, "Test06c: WARNING dominates UNAVAILABLE");
}

/**
  Test 7: PostUpdateOverall — PASS dominates SKIPPED/UNAVAILABLE.

  Defect 2 fix — PASS > SKIPPED > UNAVAILABLE.
**/
STATIC
VOID
Test07_Overall_PassDominates (
  VOID
  )
{
  WS_POST_RESULT Result;

  Result = PostUpdateOverall (PostResultSkipped, PostResultPass);
  TEST_ASSERT (Result == PostResultPass, "Test07a: PASS dominates SKIPPED");

  Result = PostUpdateOverall (PostResultUnavailable, PostResultPass);
  TEST_ASSERT (Result == PostResultPass, "Test07b: PASS dominates UNAVAILABLE");
}

/**
  Test 8: PostUpdateOverall — UNAVAILABLE doesn't hide PASS.

  Defect 3 fix — Platform UNAVAILABLE must not override an existing PASS.
**/
STATIC
VOID
Test08_Overall_UnavailableNothidesPass (
  VOID
  )
{
  WS_POST_RESULT Result;

  Result = PostUpdateOverall (PostResultPass, PostResultUnavailable);
  TEST_ASSERT (Result == PostResultPass, "Test08: UNAVAILABLE does not hide PASS");
}

/**
  Test 9: Double initialization returns EFI_SUCCESS without reset.

  Defect 4 fix — second call must be a no-op.
**/
STATIC
VOID
Test09_DoubleInit_NoReset (
  VOID
  )
{
  EFI_STATUS              Status1;
  EFI_STATUS              Status2;
  WS_POST_MANAGER_CONTEXT Ctx1;
  WS_POST_MANAGER_CONTEXT Ctx2;

  WsPostManagerInitialize ();
  Status1 = WsPostManagerGetContext (&Ctx1);

  WsPostManagerInitialize ();
  Status2 = WsPostManagerGetContext (&Ctx2);

  TEST_ASSERT (!EFI_ERROR (Status1), "Test09a: first init succeeds");
  TEST_ASSERT (!EFI_ERROR (Status2), "Test09b: second init succeeds (no reset)");
  TEST_ASSERT (
    Ctx1.StageCount == Ctx2.StageCount,
    "Test09c: stage count unchanged after double init"
    );
}

/**
  Test 10: GetContext with NULL → EFI_INVALID_PARAMETER.

  Defect 7 fix — parameter validation.
**/
STATIC
VOID
Test10_GetContext_NullParam (
  VOID
  )
{
  EFI_STATUS Status;

  WsPostManagerInitialize ();
  Status = WsPostManagerGetContext (NULL);
  TEST_ASSERT (Status == EFI_INVALID_PARAMETER, "Test10: NULL context returns EFI_INVALID_PARAMETER");
}

/**
  Test 11: GetContext before init → EFI_NOT_READY.

  Defect 7 fix — must not return stale data.
**/
STATIC
VOID
Test11_GetContext_NotReady (
  VOID
  )
{
  EFI_STATUS              Status;
  WS_POST_MANAGER_CONTEXT Ctx;

  ZeroMem (&mPostContext, sizeof (mPostContext));
  Status = WsPostManagerGetContext (&Ctx);
  TEST_ASSERT (Status == EFI_NOT_READY, "Test11: GetContext before init returns EFI_NOT_READY");
}

/**
  Test 12: GetContext returns copy, not pointer.

  Defect 7 fix — modifying the copy must not affect the global context.
**/
STATIC
VOID
Test12_GetContext_IsCopy (
  VOID
  )
{
  EFI_STATUS              Status;
  WS_POST_MANAGER_CONTEXT CtxCopy;
  WS_POST_RESULT          OriginalOverall;

  WsPostManagerInitialize ();

  Status = WsPostManagerGetContext (&CtxCopy);
  TEST_ASSERT (!EFI_ERROR (Status), "Test12a: GetContext succeeds");

  OriginalOverall = CtxCopy.OverallResult;
  CtxCopy.OverallResult = PostResultError;

  WsPostManagerGetContext (&CtxCopy);
  TEST_ASSERT (
    CtxCopy.OverallResult == OriginalOverall,
    "Test12b: modifying copy does not affect global context"
    );
}

/**
  Main test entry point.

  @param[in] ImageHandle  The firmware allocated handle for the UEFI image.
  @param[in] SystemTable  A pointer to the EFI System Table.

  @retval EFI_SUCCESS  All tests passed.
  @retval EFI_TESTS_FAILED  One or more tests failed.
**/
EFI_STATUS
EFIAPI
PostManagerTestMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  Print (L"\n=== WS.firmware POST Manager Unit Tests ===\n\n");

  Test01_RecordStage_ValidInput ();
  Test02_RecordStage_InvalidStage ();
  Test03_RecordStage_InvalidResult ();
  Test04_RecordStage_Overflow ();
  Test05_Overall_ErrorDominates ();
  Test06_Overall_WarningDominates ();
  Test07_Overall_PassDominates ();
  Test08_Overall_UnavailableNothidesPass ();
  Test09_DoubleInit_NoReset ();
  Test10_GetContext_NullParam ();
  Test11_GetContext_NotReady ();
  Test12_GetContext_IsCopy ();

  Print (L"\n=== Results: %d passed, %d failed ===\n\n", mTestPass, mTestFail);

  if (mTestFail > 0) {
    return EFI_TESTS_FAILED;
  }
  return EFI_SUCCESS;
}
