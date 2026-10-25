/** @file
 *  POST history/settings persistence policy.
 *
 *  SPDX-License-Identifier: BSD-2-Clause-Patent
 */

#ifndef WS_POST_PERSISTENCE_H_
#define WS_POST_PERSISTENCE_H_

#include <Uefi.h>

VOID
EFIAPI
PostPersistenceSetEnabled (
  IN BOOLEAN Enabled
  );

BOOLEAN
EFIAPI
PostPersistenceIsEnabled (
  VOID
  );

#endif
