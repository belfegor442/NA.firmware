/** @file
 *  WS.firmware Core DXE Driver
 *
 *  Main entry point for the WS.firmware DXE phase. POST runs once the DXE
 *  dispatch phase has finished (EndOfDxe) so every hardware driver has had a
 *  chance to publish its protocols, then hands control back to BDS.
 *
 *  Copyright (c) 2024, WS.firmware contributors. All rights reserved.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiRuntimeServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Library/PrintLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/IoLib.h>
#include <Library/DebugLib.h>
#include <Library/UefiBootManagerLib.h>
#include <Protocol/SimpleTextIn.h>
#include <Protocol/SimpleTextOut.h>
#include <Protocol/DevicePath.h>
#include <Protocol/PciIo.h>
#include <Protocol/SerialIo.h>
#include <Library/DevicePathLib.h>

#include "WSFirmwareCore.h"
#include "../POST/WsPostManager.h"
#include "../POST/PostDiagnostic.h"
#include "../POST/PostDisplay.h"
#include "../UI/UiInput.h"
#include "../UI/UiRenderer.h"

///
/// Seconds to hold the POST summary before continuing to the boot manager.
/// Set to 0 to wait for a key press indefinitely.
///
#ifndef WS_POST_CONTINUE_SECONDS
#define WS_POST_CONTINUE_SECONDS  10
#endif

///
/// Debug output port used by OVMF.
///
#define WS_DEBUGCON_PORT  0x402

STATIC WS_POST_MANAGER_CONTEXT  mFinalContext;
STATIC WS_POST_BOOT_POLICY      mFinalPolicy;
STATIC BOOLEAN                  mPostComplete  = FALSE;
STATIC BOOLEAN                  mPostRunning   = FALSE;
STATIC BOOLEAN                  mHandedOff     = FALSE;
STATIC EFI_EVENT                mEndOfDxeEvent = NULL;
STATIC EFI_EVENT                mReadyToBoot   = NULL;

/**
  Emit a marker on the OVMF debug port so host-side tests can observe the
  firmware lifecycle without scraping the text console.
**/
STATIC
VOID
CoreEmitDebug (
  IN CONST CHAR8  *Message
  )
{
  if (Message == NULL) {
    return;
  }
  while (*Message != '\0') {
    IoWrite8 (WS_DEBUGCON_PORT, (UINT8)*Message++);
  }
}

///
/// Console device path fragments for the platform serial terminal and the
/// PS/2 keyboard. These mirror OVMF's PlatformBootManagerBeforeConsole so POST
/// can attach the consoles before BDS gets a chance to do it.
///
STATIC ACPI_HID_DEVICE_PATH  mSerialAcpiNode = {
  { ACPI_DEVICE_PATH, ACPI_DP, { sizeof (ACPI_HID_DEVICE_PATH), 0 } },
  EISA_PNP_ID (0x0501),
  0
};

STATIC UART_DEVICE_PATH  mSerialUartNode = {
  { MESSAGING_DEVICE_PATH, MSG_UART_DP, { sizeof (UART_DEVICE_PATH), 0 } },
  0,        // Reserved
  115200,   // BaudRate
  8,        // DataBits
  1,        // Parity: none
  1         // StopBits: one
};

STATIC VENDOR_DEVICE_PATH  mSerialTerminalNode = {
  { MESSAGING_DEVICE_PATH, MSG_VENDOR_DP, { sizeof (VENDOR_DEVICE_PATH), 0 } },
  EFI_VT_UTF8_GUID
};

STATIC ACPI_HID_DEVICE_PATH  mKeyboardAcpiNode = {
  { ACPI_DEVICE_PATH, ACPI_DP, { sizeof (ACPI_HID_DEVICE_PATH), 0 } },
  EISA_PNP_ID (0x0303),
  0
};

/**
  Locate the ISA/LPC bridge and add the serial terminal and PS/2 keyboard to
  the console variables. SioBus only produces those devices when their ACPI
  device path is connected, so connecting every controller is not enough.
**/
STATIC
VOID
CorePublishPlatformConsoles (
  VOID
  )
{
  EFI_STATUS              Status;
  UINTN                   HandleCount;
  UINTN                   Index;
  EFI_HANDLE              *HandleBuffer;
  EFI_PCI_IO_PROTOCOL     *PciIo;
  EFI_DEVICE_PATH_PROTOCOL *LpcPath;
  EFI_DEVICE_PATH_PROTOCOL *Node1;
  EFI_DEVICE_PATH_PROTOCOL *Node2;
  EFI_DEVICE_PATH_PROTOCOL *SerialPath;
  EFI_DEVICE_PATH_PROTOCOL *KeyboardPath;
  UINT8                   ClassCode[3];
  BOOLEAN                 Found;

  HandleBuffer = NULL;
  HandleCount  = 0;
  Found        = FALSE;

  Status = gBS->LocateHandleBuffer (
                  ByProtocol,
                  &gEfiPciIoProtocolGuid,
                  NULL,
                  &HandleCount,
                  &HandleBuffer
                  );
  if (EFI_ERROR (Status) || HandleBuffer == NULL) {
    DEBUG ((DEBUG_ERROR, "[WS] No PCI devices while publishing consoles\n"));
    return;
  }

  for (Index = 0; (Index < HandleCount) && !Found; Index++) {
    PciIo = NULL;
    if (EFI_ERROR (gBS->HandleProtocol (HandleBuffer[Index], &gEfiPciIoProtocolGuid, (VOID **)&PciIo)) ||
        (PciIo == NULL))
    {
      continue;
    }

    //
    // Class code lives at 0x09 (progIF), 0x0A (subclass), 0x0B (class).
    // A class 0x06 / subclass 0x01 device is the ISA or LPC bridge that owns
    // the 16550 UART and the PS/2 controller.
    //
    ZeroMem (ClassCode, sizeof (ClassCode));
    if (EFI_ERROR (PciIo->Pci.Read (PciIo, EfiPciIoWidthUint8, 0x09, 3, ClassCode))) {
      continue;
    }

    if ((ClassCode[2] != 0x06) || (ClassCode[1] != 0x01)) {
      continue;
    }

    LpcPath = NULL;
    if (EFI_ERROR (gBS->HandleProtocol (
                        HandleBuffer[Index],
                        &gEfiDevicePathProtocolGuid,
                        (VOID **)&LpcPath
                        )) || (LpcPath == NULL))
    {
      continue;
    }

    Found = TRUE;

    //
    // SioBus only binds when IO and memory decoding are already enabled. That
    // is done by PlatformBootManagerBeforeConsole for BDS, so do it here too.
    //
    Status = PciIo->Attributes (
                      PciIo,
                      EfiPciIoAttributeOperationEnable,
                      EFI_PCI_DEVICE_ENABLE,
                      NULL
                      );
    if (EFI_ERROR (Status)) {
      DEBUG ((DEBUG_ERROR, "[WS] Enable ISA bridge: %r\n", Status));
    }

    //
    // Serial: <LPC>/Acpi(PNP0501)/UART/Vendor(VT-UTF8)
    //
    SerialPath = AppendDevicePathNode (LpcPath, (EFI_DEVICE_PATH_PROTOCOL *)&mSerialAcpiNode);
    if (SerialPath != NULL) {
      Node1 = AppendDevicePathNode (SerialPath, (EFI_DEVICE_PATH_PROTOCOL *)&mSerialUartNode);
      gBS->FreePool (SerialPath);

      if (Node1 != NULL) {
        Node2 = AppendDevicePathNode (Node1, (EFI_DEVICE_PATH_PROTOCOL *)&mSerialTerminalNode);
        gBS->FreePool (Node1);

        if (Node2 != NULL) {
          Status = EfiBootManagerUpdateConsoleVariable (ConOut, Node2, NULL);
          if (EFI_ERROR (Status)) {
            DEBUG ((DEBUG_ERROR, "[WS] ConOut update: %r\n", Status));
          }
          EfiBootManagerUpdateConsoleVariable (ConIn, Node2, NULL);
          EfiBootManagerUpdateConsoleVariable (ErrOut, Node2, NULL);

          Status = EfiBootManagerConnectDevicePath (Node2, NULL);
          if (EFI_ERROR (Status)) {
            DEBUG ((DEBUG_ERROR, "[WS] Serial path connect: %r\n", Status));
          }

          gBS->FreePool (Node2);
        }
      }
    }

    //
    // Keyboard: <LPC>/Acpi(PNP0503)
    //
    KeyboardPath = AppendDevicePathNode (LpcPath, (EFI_DEVICE_PATH_PROTOCOL *)&mKeyboardAcpiNode);
    if (KeyboardPath != NULL) {
      EfiBootManagerUpdateConsoleVariable (ConIn, KeyboardPath, NULL);
      gBS->FreePool (KeyboardPath);
    }
  }

  gBS->FreePool (HandleBuffer);
  if (!Found) {
    DEBUG ((DEBUG_ERROR, "[WS] No ISA/LPC bridge; platform consoles not published\n"));
  }
}

/**
  Bring the platform consoles up before POST draws anything.

  POST runs at EndOfDxe, before PlatformBootManagerBeforeConsole has added the
  serial terminal and the PS/2 keyboard to the console variables, so the POST
  screen would otherwise only be visible on the GOP console and no input
  device would be attached.
**/
STATIC
VOID
CoreConnectConsoles (
  VOID
  )
{
  EFI_STATUS  Status;
  UINTN       HandleCount;
  UINTN       Index;
  UINTN       Child;
  EFI_HANDLE  *HandleBuffer;
  EFI_GUID    *ProtocolGuid[2];
  UINTN       Pass;

  ProtocolGuid[0] = &gEfiSimpleTextOutProtocolGuid;
  ProtocolGuid[1] = &gEfiSimpleTextInProtocolGuid;

  //
  // First pass: start every driver binding so the PCI/LPC/SIO hierarchy
  // exists before its device paths are published.
  //
  EfiBootManagerConnectAll ();

  CorePublishPlatformConsoles ();

  //
  // Connect whatever the console variables now describe. This is what makes
  // SioBus produce the UART and PS/2 devices, TerminalDxe publish the text
  // protocols and ConPlatform/ConSplitter attach them.
  //
  EfiBootManagerConnectAllDefaultConsoles ();

  //
  // Second pass: re-drive the bindings on the text devices. ConPlatform and
  // ConSplitter only match once SimpleTextOut and SimpleTextIn are already
  // installed, so a single pass is not always enough.
  //
  for (Pass = 0; Pass < 2; Pass++) {
    for (Index = 0; Index < 2; Index++) {
      HandleCount  = 0;
      HandleBuffer = NULL;
      Status = gBS->LocateHandleBuffer (
                      ByProtocol,
                      ProtocolGuid[Index],
                      NULL,
                      &HandleCount,
                      &HandleBuffer
                      );
      if (EFI_ERROR (Status) || HandleBuffer == NULL) {
        continue;
      }

      for (Child = 0; Child < HandleCount; Child++) {
        gBS->ConnectController (HandleBuffer[Child], NULL, NULL, FALSE);
      }

      gBS->FreePool (HandleBuffer);
    }
  }
}

STATIC
VOID
CoreDrawSummary (
  VOID
  )
{
  if (gST->ConOut == NULL) {
    return;
  }

  gST->ConOut->ClearScreen (gST->ConOut);
  PostDisplayBanner ();
  PostDisplaySummary (&mFinalContext);
  Print (L"\n");
  Print (L"  Boot Policy : %s\n", mFinalPolicy.Action);
  Print (L"  Required    : %d/%d passed\n", mFinalPolicy.RequiredPassed, mFinalPolicy.RequiredTotal);

  if (mFinalPolicy.ShouldHalt) {
    Print (L"\n  A required stage failed. Press any key to continue anyway...\n");
  } else if (WS_POST_CONTINUE_SECONDS > 0) {
    Print (L"\n  Press any key to continue now (auto-continue in %d s)...\n", WS_POST_CONTINUE_SECONDS);
  } else {
    Print (L"\n  Press any key to continue...\n");
  }
}

/**
  Execute POST and hand control back to the boot manager.
**/
STATIC
VOID
CoreRunPost (
  VOID
  )
{
  EFI_STATUS               Status;
  WS_POST_MANAGER_CONTEXT  PostContext;
  WS_POST_BOOT_POLICY      Policy;
  WS_POST_MODE             PostMode;
  EFI_INPUT_KEY            Key;
  BOOLEAN                  KeyPressed;

  if (mPostComplete || mPostRunning) {
    return;
  }

  mPostRunning = TRUE;
  CoreEmitDebug ("WS_POST_START\n");

  if (gST->ConOut == NULL) {
    DEBUG ((DEBUG_ERROR, "[WS] POST skipped: console not installed\n"));
    CoreEmitDebug ("WS_POST_FAILED\n");
    mPostRunning = FALSE;
    return;
  }

  //
  // POST runs at EndOfDxe, before BdsEntry has connected the platform
  // consoles. Bring every device up first so TerminalDxe can publish the
  // serial text console and ConSplitter picks it up; otherwise the POST
  // screen would only be visible on the GOP console.
  //
  CoreConnectConsoles ();

  //
  // The console splitter may settle on a serial mode (240x56) that exceeds
  // the GOP framebuffer (160x42). Re-select the mode that matches the GOP
  // so early prints and the POST grid both use the real display size.
  //
  UiRendererSyncGraphicsMode ();

  PostMode = PostModeNormal;
  Status   = PostDiagnosticSelectMode (PostModeNormal, &PostMode);
  if (EFI_ERROR (Status)) {
    PostMode = PostModeNormal;
  }

  Status = WsPostManagerInitializeMode (PostMode);
  if (EFI_ERROR (Status)) {
    Print (L"\n  POST initialization failed: %r\n", Status);
    DEBUG ((DEBUG_ERROR, "[WS] POST initialization failed: %r\n", Status));
    CoreEmitDebug ("WS_POST_FAILED\n");
    mPostRunning = FALSE;
    return;
  }

  Status = WsPostManagerGetContext (&PostContext);
  if (EFI_ERROR (Status)) {
    Print (L"\n  POST context unavailable: %r\n", Status);
    mPostRunning = FALSE;
    return;
  }

  if (PostMode == PostModeDiagnostic) {
    PostDiagnosticConsole (&PostContext);
    Status = WsPostManagerGetContext (&PostContext);
    if (EFI_ERROR (Status)) {
      mPostRunning = FALSE;
      return;
    }
  }

  PostBootPolicyEvaluate (&PostContext, &Policy);

  CopyMem (&mFinalContext, &PostContext, sizeof (mFinalContext));
  CopyMem (&mFinalPolicy, &Policy, sizeof (mFinalPolicy));
  mPostComplete = TRUE;

  CoreDrawSummary ();

  //
  // Hold the boot manager until the operator acknowledges the result, or the
  // timeout elapses. A failed required stage waits indefinitely.
  //
  if (Policy.ShouldHalt) {
    KeyPressed = !EFI_ERROR (UiInputWaitKeyTimeout (&Key, 0));
  } else {
    KeyPressed = (UiInputWaitKeyTimeout (&Key, (UINT64)WS_POST_CONTINUE_SECONDS * 10000000ULL) == EFI_SUCCESS);
  }

  mHandedOff = TRUE;

  if (KeyPressed && Policy.ShouldHalt) {
    Print (L"\n  Continuing despite failed required stages (operator override).\n");
  }

  if (gST->ConOut != NULL) {
    gST->ConOut->EnableCursor (gST->ConOut, TRUE);
  }

  CoreEmitDebug ("WS_BOOT_HANDOFF\n");
  Print (L"\n[WS] WS_BOOT_HANDOFF\n");
  mPostRunning = FALSE;
}

/**
  EndOfDxe notification: every DXE driver has been dispatched, so SMBIOS,
  ACPI, GOP, BlockIo and SNP are all available for POST to inspect.
**/
STATIC
VOID
EFIAPI
CoreOnEndOfDxe (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  CoreRunPost ();
}

/**
  ReadyToBoot notification: belt-and-braces path in case boot proceeds without
  the EndOfDxe notification having completed POST.
**/
STATIC
VOID
EFIAPI
CoreOnReadyToBoot (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  if (!mPostComplete) {
    DEBUG ((DEBUG_WARN, "[WS] ReadyToBoot fallback, POST has not run\n"));
    CoreRunPost ();
  }

  mHandedOff = TRUE;
}

EFI_STATUS
EFIAPI
WSFirmwareCoreEntryPoint (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_STATUS  Status;

  //
  // With a constant TRUE depex this driver is dispatched before ConSplitter has
  // installed SimpleTextOut, so gST->ConOut is still NULL here. The events are
  // registered unconditionally; POST only runs once EndOfDxe has fired, by
  // which time the console, GOP, SMBIOS and BlockIo drivers have all produced
  // their protocols.
  //
  if (SystemTable == NULL || SystemTable->BootServices == NULL) {
    DEBUG ((DEBUG_ERROR, "[WS] Core entry rejected: no system table services\n"));
    return EFI_NOT_READY;
  }

  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  CoreOnEndOfDxe,
                  NULL,
                  &gEfiEndOfDxeEventGroupGuid,
                  &mEndOfDxeEvent
                  );
  if (EFI_ERROR (Status)) {
    DEBUG ((DEBUG_ERROR, "[WS] EndOfDxe event creation failed: %r\n", Status));
    return Status;
  }

  Status = gBS->CreateEventEx (
                  EVT_NOTIFY_SIGNAL,
                  TPL_CALLBACK,
                  CoreOnReadyToBoot,
                  NULL,
                  &gEfiEventReadyToBootGuid,
                  &mReadyToBoot
                  );
  if (EFI_ERROR (Status)) {
    gBS->CloseEvent (mEndOfDxeEvent);
    mEndOfDxeEvent = NULL;
    DEBUG ((DEBUG_ERROR, "[WS] ReadyToBoot event creation failed: %r\n", Status));
    return Status;
  }

  CoreEmitDebug ("WS_CORE_LOADED\n");
  return EFI_SUCCESS;
}
