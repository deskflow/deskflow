/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-FileCopyrightText: (C) 2025 Chris Rizzitello <sithlord48@gmail.com>
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */
#include "base/Log.h"

#include "arch/Arch.h"
#include "platform/OSXKeyState.h"

#include <QTest>

class OSXKeyStateTests : public QObject
{
  Q_OBJECT
private Q_SLOTS:
  void initTestCase();
  // Test are run in order top to bottom
  void mapModifiersFromOSX_OSXMask();
  void keyEventFlags_arrowWithLeftControl_controlDeviceBitAndArrowFlags();
  void keyEventFlags_nonKeyBits_dropped();
  void keyEventFlags_arrowKeyUp_keyFlagsDropped();
  void isForceQuitShortcut_escapeWithCommandOption_true();
  void isForceQuitShortcut_escapeWithCommandOnly_false();
  void isForceQuitShortcut_otherKeyWithCommandOption_false();
  void postsToHID_forceQuitPress_true();
  void postsToHID_escapeReleaseAfterHidPressModifiersUp_true();
  void postsToHID_escapeReleaseWithoutHidPress_false();
  void keySpecificFlags_keyCode_osKeyFlags_data();
  void keySpecificFlags_keyCode_osKeyFlags();
  void createKeyboardEvent_modifierKeyCode_flagsChangedType();
  void fakePollShift();
  void fakePollChar();
  void fakePollCharWithModifier();

private:
  bool isKeyPressed(const OSXKeyState &keyState, KeyButton button);
  Arch m_arch;
  Log m_log;
};
