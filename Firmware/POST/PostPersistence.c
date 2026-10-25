/** @file
 *  POST history/settings persistence policy implementation.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#include <Uefi.h>

#include "PostPersistence.h"

STATIC BOOLEAN mPostPersistenceEnabled = FALSE;

VOID
EFIAPI
PostPersistenceSetEnabled (
  IN BOOLEAN Enabled
  )
{
  mPostPersistenceEnabled = Enabled;
}

BOOLEAN
EFIAPI
PostPersistenceIsEnabled (
  VOID
  )
{
  return mPostPersistenceEnabled;
}
