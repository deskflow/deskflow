/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "MSWindowsKeyStateTests.h"

#include "platform/MSWindowsKeyState.h"

void MSWindowsKeyStateTests::toWindowsAltGr_altGrKey_becomesRightAlt()
{
  KeyID id = kKeyAltGr;
  KeyModifierMask mask = 0;

  MSWindowsKeyState::toWindowsAltGr(id, mask);

  QCOMPARE(id, kKeyAlt_R);
  QCOMPARE(mask, static_cast<KeyModifierMask>(0));
}

void MSWindowsKeyStateTests::toWindowsAltGr_altGrMask_becomesCtrlAlt()
{
  KeyID id = '@';
  KeyModifierMask mask = KeyModifierAltGr | KeyModifierShift;

  MSWindowsKeyState::toWindowsAltGr(id, mask);

  QCOMPARE(id, static_cast<KeyID>('@'));
  QCOMPARE(mask, static_cast<KeyModifierMask>(KeyModifierControl | KeyModifierAlt | KeyModifierShift));
}

void MSWindowsKeyStateTests::toWindowsAltGr_noAltGr_unchanged()
{
  KeyID id = 0x00e9; // é
  KeyModifierMask mask = KeyModifierControl | KeyModifierAlt;

  MSWindowsKeyState::toWindowsAltGr(id, mask);

  QCOMPARE(id, static_cast<KeyID>(0x00e9));
  QCOMPARE(mask, static_cast<KeyModifierMask>(KeyModifierControl | KeyModifierAlt));
}

QTEST_MAIN(MSWindowsKeyStateTests)
