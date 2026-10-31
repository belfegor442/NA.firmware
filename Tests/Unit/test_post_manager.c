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
#include <Library/DebugLib.h>
#include <Library/UefiLib.h>
#include <Library/BaseMemoryLib.h>

//
// MSVC x64 __chkstk stub - no-op for UEFI environment.
//
#ifdef _MSC_VER
void __chkstk(void) { }
#endif

//
// Redefine STATIC to expose internal functions for testing.
//
#undef STATIC
#define STATIC

#include "../../Firmware/POST/WsPostManager.c"
#include "../../Firmware/POST/Stages/PostStagesCommon.c"
#include "../../Firmware/POST/Stages/PostStageEntry.c"
#include "../../Firmware/POST/Stages/PostStageFirmware.c"
#include "../../Firmware/POST/Stages/PostStageCpu.c"
#include "../../Firmware/POST/Stages/PostStageMemory.c"
#include "../../Firmware/POST/Stages/PostStagePlatform.c"
#include "../../Firmware/POST/Stages/PostStagePci.c"
#include "../../Firmware/POST/Stages/PostStageStorage.c"
#include "../../Firmware/POST/Stages/PostStageDisplay.c"
#include "../../Firmware/POST/Stages/PostStageInput.c"
#include "../../Firmware/POST/Stages/PostStageUsb.c"
#include "../../Firmware/POST/Stages/PostStageNetwork.c"
#include "../../Firmware/POST/Stages/PostStageBoot.c"
#include "../../Firmware/POST/Stages/PostStageComplete.c"
#include "../../Firmware/POST/PostDisplayFormat.c"
#include "../../Firmware/POST/PostDisplay.c"
#include "../../Firmware/POST/PostNvmeTelemetry.c"
#include "../../Firmware/POST/PostBootPolicy.c"
#include "../../Firmware/POST/PostHistory.c"
#include "../../Firmware/POST/PostEvents.c"
#include "../../Firmware/POST/PostDisplayEvents.c"
#include "../../Firmware/POST/PostLogger.c"

STATIC UINTN  mTestPass = 0;
STATIC UINTN  mTestFail = 0;

#define TEST_ASSERT(Expression, TestName) \
  do { \
    if (Expression) { \
      mTestPass++; \
      Print (L"  [PASS] %a\n", TestName); \
      DEBUG ((DEBUG_INFO, "[UNIT][PASS] %a\n", TestName)); \
    } else { \
      mTestFail++; \
      Print (L"  [FAIL] %a\n", TestName); \
      DEBUG ((DEBUG_ERROR, "[UNIT][FAIL] %a\n", TestName)); \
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
TestRegistry_Integrity (
  VOID
  )
{
  TEST_ASSERT (PostValidateRegistry (), "Registry: stage table is internally consistent");
}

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
  TEST_ASSERT (Ctx.StageCount == PostStageCount, "Lifecycle: StageCount = PostStageCount after re-init");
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

  TEST_ASSERT (Ctx.StageCount == PostStageCount, "Lifecycle: StageCount = PostStageCount (all stages)");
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
    StrCmp (PostGetStageName (PostStageUsb), L"USB") == 0,
    "Names: PostStageUsb"
    );
  TEST_ASSERT (
    StrCmp (PostGetStageName (PostStageNetwork), L"NETWORK") == 0,
    "Names: PostStageNetwork"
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
    Ctx.StageCount == PostStageCount,
    "Integrity: StageCount = PostStageCount"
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
TestBootPolicy_RequiredCounts (
  VOID
  )
{
  WS_POST_MANAGER_CONTEXT Ctx;
  WS_POST_BOOT_POLICY    Policy;

  ZeroMem (&Ctx, sizeof (Ctx));
  Ctx.StageCount = 3;
  Ctx.Stages[0].Required = TRUE;
  Ctx.Stages[0].Result   = PostResultPass;
  Ctx.Stages[1].Required = TRUE;
  Ctx.Stages[1].Result   = PostResultError;
  Ctx.Stages[2].Required = FALSE;
  Ctx.Stages[2].Result   = PostResultPass;
  Ctx.OverallResult = PostResultError;
  Ctx.RequiredStageFailed = TRUE;

  PostBootPolicyEvaluate (&Ctx, &Policy);
  TEST_ASSERT (Policy.RequiredTotal == 2, "BootPolicy: RequiredTotal counts required stages");
  TEST_ASSERT (Policy.RequiredPassed == 1, "BootPolicy: RequiredPassed counts PASS stages");
}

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
  TEST_ASSERT (Ctx.Stages[PostStageCount - 1].DurationUs == 0, "Timing: Complete duration = 0");
}

//
// ============================================================
//  MODE TESTS
// ============================================================
//

STATIC
VOID
TestMode_All (
  VOID
  )
{
  TEST_ASSERT (
    StrCmp (PostGetModeName (PostModeQuick), L"QUICK") == 0,
    "Mode: Quick"
    );
  TEST_ASSERT (
    StrCmp (PostGetModeName (PostModeNormal), L"NORMAL") == 0,
    "Mode: Normal"
    );
  TEST_ASSERT (
    StrCmp (PostGetModeName (PostModeExtended), L"EXTENDED") == 0,
    "Mode: Extended"
    );
  TEST_ASSERT (
    StrCmp (PostGetModeName (PostModeDiagnostic), L"DIAGNOSTIC") == 0,
    "Mode: Diagnostic"
    );
  TEST_ASSERT (
    StrCmp (PostGetModeName ((WS_POST_MODE)0xFF), L"UNKNOWN") == 0,
    "Mode: Invalid = UNKNOWN"
    );
}

STATIC
VOID
TestMode_InvalidMode (
  VOID
  )
{
  EFI_STATUS Status;

  ResetContext ();
  Status = WsPostManagerInitializeMode ((WS_POST_MODE)0xFF);
  TEST_ASSERT (Status == EFI_INVALID_PARAMETER, "Mode: invalid mode rejected");
}

STATIC
VOID
TestMode_InitializeMode (
  VOID
  )
{
  EFI_STATUS              Status;
  WS_POST_MANAGER_CONTEXT Ctx;

  ResetContext ();
  Status = WsPostManagerInitializeMode (PostModeExtended);
  TEST_ASSERT (!EFI_ERROR (Status), "Mode: InitializeMode(Extended) succeeds");

  Status = WsPostManagerGetContext (&Ctx);
  TEST_ASSERT (!EFI_ERROR (Status), "Mode: GetContext after InitializeMode succeeds");
  TEST_ASSERT (Ctx.Mode == PostModeExtended, "Mode: Mode = Extended");

  //
  // Double-init should fail.
  //
  Status = WsPostManagerInitializeMode (PostModeDiagnostic);
  TEST_ASSERT (Status == EFI_ALREADY_STARTED, "Mode: double-init returns ALREADY_STARTED");

  WsPostManagerReset ();
}

//
// ============================================================
//  CATEGORY TESTS
// ============================================================
//

STATIC
VOID
TestCategory_All (
  VOID
  )
{
  TEST_ASSERT (
    StrCmp (PostGetCategoryName (PostCategorySystem), L"System") == 0,
    "Category: System"
    );
  TEST_ASSERT (
    StrCmp (PostGetCategoryName (PostCategoryProcessor), L"Processor") == 0,
    "Category: Processor"
    );
  TEST_ASSERT (
    StrCmp (PostGetCategoryName (PostCategoryMemory), L"Memory") == 0,
    "Category: Memory"
    );
  TEST_ASSERT (
    StrCmp (PostGetCategoryName (PostCategoryPlatform), L"Platform") == 0,
    "Category: Platform"
    );
  TEST_ASSERT (
    StrCmp (PostGetCategoryName (PostCategoryBus), L"Bus") == 0,
    "Category: Bus"
    );
  TEST_ASSERT (
    StrCmp (PostGetCategoryName (PostCategoryStorage), L"Storage") == 0,
    "Category: Storage"
    );
  TEST_ASSERT (
    StrCmp (PostGetCategoryName (PostCategoryDisplay), L"Display") == 0,
    "Category: Display"
    );
  TEST_ASSERT (
    StrCmp (PostGetCategoryName (PostCategoryInput), L"Input") == 0,
    "Category: Input"
    );
  TEST_ASSERT (
    StrCmp (PostGetCategoryName (PostCategoryBoot), L"Boot") == 0,
    "Category: Boot"
    );
  TEST_ASSERT (
    StrCmp (PostGetCategoryName ((WS_POST_STAGE_CATEGORY)0xFF), L"UNKNOWN") == 0,
    "Category: Invalid = UNKNOWN"
    );
}

//
// ============================================================
//  STAGE DESCRIPTOR TESTS
// ============================================================
//

STATIC
VOID
TestStageDescriptor_All (
  VOID
  )
{
  CONST WS_POST_STAGE_DESCRIPTOR *Desc;
  EFI_STATUS Status;

  ResetContext ();
  WsPostManagerInitialize ();

  Status = PostGetStageDescriptor (PostStageEntry, &Desc);
  TEST_ASSERT (!EFI_ERROR (Status), "Descriptor: Entry found");
  TEST_ASSERT (Desc->Stage == PostStageEntry, "Descriptor: Entry stage");
  TEST_ASSERT (Desc->PostCode == 0x10, "Descriptor: Entry POST code");
  TEST_ASSERT (Desc->Required == FALSE, "Descriptor: Entry not required");

  Status = PostGetStageDescriptor (PostStageCpu, &Desc);
  TEST_ASSERT (!EFI_ERROR (Status), "Descriptor: CPU found");
  TEST_ASSERT (Desc->PostCode == 0x30, "Descriptor: CPU POST code");
  TEST_ASSERT (Desc->Required == TRUE, "Descriptor: CPU required");

  Status = PostGetStageDescriptor (PostStageMemory, &Desc);
  TEST_ASSERT (!EFI_ERROR (Status), "Descriptor: Memory found");
  TEST_ASSERT (Desc->PostCode == 0x40, "Descriptor: Memory POST code");

  //
  // NULL descriptor pointer.
  //
  Status = PostGetStageDescriptor (PostStageEntry, NULL);
  TEST_ASSERT (Status == EFI_INVALID_PARAMETER, "Descriptor: NULL out = INVALID_PARAMETER");

  //
  // Invalid stage.
  //
  Status = PostGetStageDescriptor ((WS_POST_STAGE)0xFF, &Desc);
  TEST_ASSERT (Status == EFI_NOT_FOUND, "Descriptor: Invalid stage = NOT_FOUND");
}

//
// ============================================================
//  EVENT TESTS
// ============================================================
//

STATIC
VOID
TestEvent_TypeName (
  VOID
  )
{
  TEST_ASSERT (
    StrCmp (PostEventTypeName (PostEventStarted), L"POST_STARTED") == 0,
    "Event: POST started"
    );
  TEST_ASSERT (
    StrCmp (PostEventTypeName (PostEventStageStarted), L"STAGE_STARTED") == 0,
    "Event: StageStarted"
    );
  TEST_ASSERT (
    StrCmp (PostEventTypeName (PostEventStageCompleted), L"STAGE_COMPLETED") == 0,
    "Event: StageCompleted"
    );
  TEST_ASSERT (
    StrCmp (PostEventTypeName (PostEventError), L"ERROR") == 0,
    "Event: Error"
    );
  TEST_ASSERT (
    StrCmp (PostEventTypeName ((WS_POST_EVENT_TYPE)0xFF), L"UNKNOWN") == 0,
    "Event: Invalid = UNKNOWN"
    );
}

//
// ============================================================
//  LOGGER TESTS
// ============================================================
//

STATIC
VOID
TestLogger_InitAndLog (
  VOID
  )
{
  WS_POST_LOG_ENTRY Entry;

  PostLoggerInit (PostLogLevelNormal, WS_LOG_DEST_MEMORY);

  TEST_ASSERT (PostLoggerGetLevel () == PostLogLevelNormal, "Logger: Level = Normal");
  TEST_ASSERT (PostLoggerGetCount () == 0, "Logger: Empty after init");

  PostLoggerSetLevel (PostLogLevelVerbose);
  TEST_ASSERT (PostLoggerGetLevel () == PostLogLevelVerbose, "Logger: SetLevel = Verbose");

  TEST_ASSERT (PostLoggerGetCount () == 0, "Logger: Count = 0 (no log call)");
  TEST_ASSERT (
    PostLoggerGetEntry (0, &Entry) == EFI_NOT_FOUND,
    "Logger: GetEntry when empty = NOT_FOUND"
    );

  //
  // NULL parameter checks.
  //
  TEST_ASSERT (
    PostLoggerGetEntry (0, NULL) == EFI_INVALID_PARAMETER,
    "Logger: GetEntry(0, NULL) = INVALID_PARAMETER"
    );

  TEST_ASSERT (
    PostLoggerGetEntry (999, &Entry) == EFI_INVALID_PARAMETER,
    "Logger: GetEntry(999) = INVALID_PARAMETER (out of range)"
    );

  PostLoggerClear ();
  TEST_ASSERT (PostLoggerGetCount () == 0, "Logger: Empty after clear");
}

//
// ============================================================
//  PHYSICAL MAP AND EVENT TESTS
// ============================================================
//

STATIC
VOID
TestDisplay_DashboardBounds (
  VOID
  )
{
  TEST_ASSERT (
    PostDisplaySupportsDashboard (160, 50),
    "Dashboard layout: standard 160x50 console fits without panel overlap"
    );
  TEST_ASSERT (
    PostDisplaySupportsDashboard (140, 50),
    "Dashboard layout: minimum supported console fits the full layout"
    );
  TEST_ASSERT (
    !PostDisplaySupportsDashboard (160, 49),
    "Dashboard layout: short consoles fall back before the log overlaps RAM"
    );
  TEST_ASSERT (
    !PostDisplaySupportsDashboard (139, 60),
    "Dashboard layout: narrow consoles use the compact layout"
    );
}

STATIC
VOID
TestMemoryMap_Categories (
  VOID
  )
{
  TEST_ASSERT (
    PostDisplayGetMemoryMapCategory (EfiConventionalMemory) ==
      WS_UI_MAP_CONVENTIONAL,
    "Memory map: conventional memory has its own lane"
    );
  TEST_ASSERT (
    PostDisplayGetMemoryMapCategory (EfiMemoryMappedIO) == WS_UI_MAP_MMIO,
    "Memory map: MMIO has a separate lane"
    );
  TEST_ASSERT (
    PostDisplayGetMemoryMapCategory (EfiPersistentMemory) ==
      WS_UI_MAP_PERSISTENT,
    "Memory map: persistent memory has its own lane"
    );
  TEST_ASSERT (
    PostDisplayGetMemoryMapCategory ((EFI_MEMORY_TYPE)0x80000000) ==
      WS_UI_MAP_OTHER,
    "Memory map: high OEM memory types are not truncated"
    );
  TEST_ASSERT (
    StrCmp (
      PostDisplayGetMemoryTypeName ((EFI_MEMORY_TYPE)0x80000000),
      L"Other / reserved"
      ) == 0,
    "Memory map: unknown memory type remains identifiable"
    );
  TEST_ASSERT (
    StrCmp (
      PostDisplayGetMemoryTypeName (EfiUnacceptedMemoryType),
      L"Unaccepted memory"
      ) == 0,
    "Memory map: unaccepted memory is named explicitly"
    );
}

STATIC
VOID
TestMemoryMap_CellMapping (
  VOID
  )
{
  EFI_STATUS Status;
  UINTN      FirstCell;
  UINTN      LastCell;
  UINT64     HighEnd;

  Status = PostDisplayMapRangeToCells (
             0,
             100,
             4800,
             &FirstCell,
             &LastCell
             );
  TEST_ASSERT (
    !EFI_ERROR (Status) && FirstCell == 0 && LastCell == 0,
    "Memory map: first physical range maps to the first cell"
    );

  Status = PostDisplayMapRangeToCells (
             4700,
             4800,
             4800,
             &FirstCell,
             &LastCell
             );
  TEST_ASSERT (
    !EFI_ERROR (Status) && FirstCell == 47 && LastCell == 47,
    "Memory map: final physical range reaches the final cell"
    );

  HighEnd = WS_UI_MEMORY_MAP_LOW_END + (16 * 100);
  Status = PostDisplayMapRangeToCells (
             WS_UI_MEMORY_MAP_LOW_END - 1,
             WS_UI_MEMORY_MAP_LOW_END + 1,
             HighEnd,
             &FirstCell,
             &LastCell
             );
  TEST_ASSERT (
    !EFI_ERROR (Status) && FirstCell == 31 && LastCell == 32,
    "Memory map: range crossing the 4 GiB window marks both sides"
    );

  Status = PostDisplayMapRangeToCells (
             WS_UI_MEMORY_MAP_LOW_END,
             WS_UI_MEMORY_MAP_LOW_END + 100,
             HighEnd,
             &FirstCell,
             &LastCell
             );
  TEST_ASSERT (
    !EFI_ERROR (Status) && FirstCell == 32 && LastCell == 32,
    "Memory map: high address window starts at cell 32"
    );

  Status = PostDisplayMapRangeToCells (
             HighEnd - 100,
             HighEnd,
             HighEnd,
             &FirstCell,
             &LastCell
             );
  TEST_ASSERT (
    !EFI_ERROR (Status) && FirstCell == 47 && LastCell == 47,
    "Memory map: high address window ends at cell 47"
    );

  Status = PostDisplayMapRangeToCells (
             99,
             101,
             4800,
             &FirstCell,
             &LastCell
             );
  TEST_ASSERT (
    !EFI_ERROR (Status) && FirstCell == 0 && LastCell == 1,
    "Memory map: a range crossing a cell boundary marks both cells"
    );

  Status = PostDisplayMapRangeToCells (
             100,
             101,
             101,
             &FirstCell,
             &LastCell
             );
  TEST_ASSERT (
    !EFI_ERROR (Status) && FirstCell == 47 && LastCell == 47,
    "Memory map: uneven address ranges still use the final cell"
    );

  Status = PostDisplayMapRangeToCells (
             MAX_UINT64 - 1,
             MAX_UINT64,
             MAX_UINT64,
             &FirstCell,
             &LastCell
             );
  TEST_ASSERT (
    !EFI_ERROR (Status) && FirstCell == 47 && LastCell == 47,
    "Memory map: address scaling does not overflow at the UINT64 limit"
    );

  Status = PostDisplayMapRangeToCells (
             10,
             9,
             20,
             &FirstCell,
             &LastCell
             );
  TEST_ASSERT (
    Status == EFI_INVALID_PARAMETER,
    "Memory map: reversed address range is rejected"
    );

  TEST_ASSERT (
    PostDisplayGetMemoryMapCellBytes (4800, 48) == 100 &&
      PostDisplayGetMemoryMapCellBytes (4801, 48) == 101 &&
      PostDisplayGetMemoryMapCellBytes (0, 48) == 0 &&
      PostDisplayGetMemoryMapCellBytes (
        WS_UI_MEMORY_MAP_LOW_END,
        WS_UI_MEMORY_MAP_LOW_CELLS
        ) == (128ULL * 1024 * 1024),
    "Memory map: displayed cell scale matches its address window"
    );
}

STATIC
VOID
TestDisplayEvent_LogsStageAndResult (
  VOID
  )
{
  EFI_STATUS       Status;
  WS_POST_EVENT    Event;
  WS_POST_LOG_ENTRY Entry;

  ZeroMem (&Event, sizeof (Event));
  Event.Type = PostEventStarted;
  Event.Stage = PostStageEntry;
  Event.Result = PostResultNotPerformed;
  StrCpyS (Event.Detail, ARRAY_SIZE (Event.Detail), L"POST sequence started");
  PostLoggerInit (PostLogLevelTrace, WS_LOG_DEST_MEMORY);
  PostDisplayEventHandler (&Event);

  Status = PostLoggerGetEntry (0, &Entry);
  TEST_ASSERT (
    !EFI_ERROR (Status) &&
      StrStr (Entry.Message, L"stage=POST ENTRY result=NOT PERFORMED") != NULL,
    "POST event log: start event includes its stage and result"
    );
}

//
// ============================================================
//  STATISTICS TESTS
// ============================================================
//

STATIC
VOID
TestStatistics_Captured (
  VOID
  )
{
  WS_POST_MANAGER_CONTEXT Ctx;

  ResetContext ();
  WsPostManagerInitialize ();
  WsPostManagerGetContext (&Ctx);

  TEST_ASSERT (Ctx.Stats.StagesExecuted == PostStageCount, "Stats: StagesExecuted = PostStageCount");
  TEST_ASSERT (Ctx.Stats.TotalDurationUs > 0, "Stats: TotalDurationUs > 0");
}

/**
  Main test entry point.

  @param[in] ImageHandle  The firmware allocated handle for the UEFI image.
  @param[in] SystemTable  A pointer to the EFI System Table.

  @retval EFI_SUCCESS  All tests passed.
  @retval EFI_ABORTED  One or more tests failed.
**/
EFI_STATUS
EFIAPI
PostManagerTestMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  Print (L"\n=== WS.firmware POST Manager Unit Tests v1.0 ===\n\n");

  TestRegistry_Integrity ();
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
  TestBootPolicy_RequiredCounts ();

  TestStageExecutors ();

  TestTiming_Recorded ();

  TestMode_All ();
  TestMode_InvalidMode ();
  TestMode_InitializeMode ();

  TestCategory_All ();

  TestStageDescriptor_All ();

  TestEvent_TypeName ();

  TestLogger_InitAndLog ();
  TestDisplay_DashboardBounds ();
  TestMemoryMap_Categories ();
  TestMemoryMap_CellMapping ();
  TestDisplayEvent_LogsStageAndResult ();

  TestStatistics_Captured ();

  Print (L"\n=== Results: %d passed, %d failed ===\n\n", mTestPass, mTestFail);
  if (mTestFail == 0) {
    DEBUG ((DEBUG_INFO, "[UNIT] Results: %u passed, 0 failed\n", mTestPass));
  } else {
    DEBUG ((DEBUG_ERROR, "[UNIT] Results: %u passed, %u failed\n", mTestPass, mTestFail));
  }

  return (mTestFail == 0) ? EFI_SUCCESS : EFI_ABORTED;
}
