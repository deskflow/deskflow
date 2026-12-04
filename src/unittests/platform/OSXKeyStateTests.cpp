/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-FileCopyrightText: (C) 2025 Chris Rizzitello <sithlord48@gmail.com>
 * SPDX-FileCopyrightText: (C) 2012 - 2016 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2011 Nick Bolton
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "OSXKeyStateTests.h"

#include "base/EventQueue.h"

#include <IOKit/hidsystem/IOLLEvent.h>

#define SHIFT_ID_L kKeyShift_L
#define SHIFT_ID_R kKeyShift_R
#define SHIFT_BUTTON 57
#define A_CHAR_ID 0x00000061
#define A_CHAR_BUTTON 001

void OSXKeyStateTests::initTestCase()
{
  m_arch.init();
  m_log.setFilter(LogLevel::Level::Verbose);
}

void OSXKeyStateTests::mapModifiersFromOSX_OSXMask()
{
  deskflow::KeyMap keyMap;
  EventQueue eventQueue;
  OSXKeyState keyState(&eventQueue, keyMap, {"en"}, true);

  KeyModifierMask outMask = 0;

  uint32_t shiftMask = 0 | kCGEventFlagMaskShift;
  outMask = keyState.mapModifiersFromOSX(shiftMask);
  QCOMPARE(outMask, KeyModifierShift);

  uint32_t ctrlMask = 0 | kCGEventFlagMaskControl;
  outMask = keyState.mapModifiersFromOSX(ctrlMask);
  QCOMPARE(outMask, KeyModifierControl);

  uint32_t altMask = 0 | kCGEventFlagMaskAlternate;
  outMask = keyState.mapModifiersFromOSX(altMask);
  QCOMPARE(outMask, KeyModifierAlt);

  uint32_t cmdMask = 0 | kCGEventFlagMaskCommand;
  outMask = keyState.mapModifiersFromOSX(cmdMask);
  QCOMPARE(outMask, KeyModifierSuper);

  uint32_t capsMask = 0 | kCGEventFlagMaskAlphaShift;
  outMask = keyState.mapModifiersFromOSX(capsMask);
  QCOMPARE(outMask, KeyModifierCapsLock);

  uint32_t numMask = 0 | kCGEventFlagMaskNumericPad;
  outMask = keyState.mapModifiersFromOSX(numMask);
  QCOMPARE(outMask, KeyModifierNumLock);
}

void OSXKeyStateTests::keyEventFlags_arrowWithLeftControl_controlDeviceBitAndArrowFlags()
{
  const CGEventFlags arrowKeyFlags = kCGEventFlagMaskNumericPad | kCGEventFlagMaskSecondaryFn;
  const CGEventFlags leftControl = kCGEventFlagMaskControl | NX_DEVICELCTLKEYMASK;

  const auto flags = OSXKeyState::keyEventFlags(arrowKeyFlags, leftControl, true);

  QCOMPARE(flags, arrowKeyFlags | leftControl | kCGEventFlagMaskNonCoalesced);
}

void OSXKeyStateTests::keyEventFlags_nonKeyBits_dropped()
{
  // macOS sets this undocumented bit on every created event
  const CGEventFlags undocumentedEventBit = 0x20000000;

  const auto flags = OSXKeyState::keyEventFlags(undocumentedEventBit, 0, true);

  QCOMPARE(flags, kCGEventFlagMaskNonCoalesced);
}

void OSXKeyStateTests::keyEventFlags_arrowKeyUp_keyFlagsDropped()
{
  const CGEventFlags arrowKeyFlags = kCGEventFlagMaskNumericPad | kCGEventFlagMaskSecondaryFn;
  const CGEventFlags leftControl = kCGEventFlagMaskControl | NX_DEVICELCTLKEYMASK;

  const auto flags = OSXKeyState::keyEventFlags(arrowKeyFlags, leftControl, false);

  QCOMPARE(flags, leftControl | kCGEventFlagMaskNonCoalesced);
}

void OSXKeyStateTests::isForceQuitShortcut_escapeWithCommandOption_true()
{
  const CGEventFlags commandOption = kCGEventFlagMaskCommand | kCGEventFlagMaskAlternate;

  const auto result = OSXKeyState::isForceQuitShortcut(kVK_Escape, commandOption);

  QVERIFY(result);
}

void OSXKeyStateTests::isForceQuitShortcut_escapeWithCommandOnly_false()
{
  const auto result = OSXKeyState::isForceQuitShortcut(kVK_Escape, kCGEventFlagMaskCommand);

  QVERIFY(!result);
}

void OSXKeyStateTests::isForceQuitShortcut_otherKeyWithCommandOption_false()
{
  const CGEventFlags commandOption = kCGEventFlagMaskCommand | kCGEventFlagMaskAlternate;

  const auto result = OSXKeyState::isForceQuitShortcut(kVK_ANSI_Q, commandOption);

  QVERIFY(!result);
}

void OSXKeyStateTests::postsToHID_forceQuitPress_true()
{
  const CGEventFlags commandOption = kCGEventFlagMaskCommand | kCGEventFlagMaskAlternate;

  const auto result = OSXKeyState::postsToHID(kVK_Escape, true, commandOption, std::nullopt);

  QVERIFY(result);
}

void OSXKeyStateTests::postsToHID_escapeReleaseAfterHidPressModifiersUp_true()
{
  const std::optional<CGKeyCode> hidPostedKey = kVK_Escape;

  const auto result = OSXKeyState::postsToHID(kVK_Escape, false, 0, hidPostedKey);

  QVERIFY(result);
}

void OSXKeyStateTests::postsToHID_escapeReleaseWithoutHidPress_false()
{
  const CGEventFlags commandOption = kCGEventFlagMaskCommand | kCGEventFlagMaskAlternate;

  const auto result = OSXKeyState::postsToHID(kVK_Escape, false, commandOption, std::nullopt);

  QVERIFY(!result);
}

void OSXKeyStateTests::keySpecificFlags_keyCode_osKeyFlags_data()
{
  QTest::addColumn<int>("keyCode");
  QTest::addColumn<CGEventFlags>("expected");

  QTest::newRow("up arrow") << int(kVK_UpArrow)
                            << CGEventFlags(kCGEventFlagMaskNumericPad | kCGEventFlagMaskSecondaryFn);
  QTest::newRow("home") << int(kVK_Home) << CGEventFlags(kCGEventFlagMaskSecondaryFn);
  QTest::newRow("forward delete") << int(kVK_ForwardDelete) << CGEventFlags(kCGEventFlagMaskSecondaryFn);
  QTest::newRow("help") << int(kVK_Help) << CGEventFlags(kCGEventFlagMaskSecondaryFn | kCGEventFlagMaskHelp);
  QTest::newRow("f1") << int(kVK_F1) << CGEventFlags(kCGEventFlagMaskSecondaryFn);
  QTest::newRow("keypad 0") << int(kVK_ANSI_Keypad0) << CGEventFlags(kCGEventFlagMaskNumericPad);
  QTest::newRow("a") << int(kVK_ANSI_A) << CGEventFlags(0);
  QTest::newRow("control") << int(kVK_Control) << CGEventFlags(0);
}

void OSXKeyStateTests::keySpecificFlags_keyCode_osKeyFlags()
{
  // relies on macOS filling in these bits; this fails if a future macOS stops doing so
  QFETCH(int, keyCode);
  QFETCH(CGEventFlags, expected);

  const auto flags = OSXKeyState::keySpecificFlags(CGKeyCode(keyCode));

  QCOMPARE(flags, expected);
}

void OSXKeyStateTests::createKeyboardEvent_modifierKeyCode_flagsChangedType()
{
  // relies on macOS creating flags-changed events with the key code for modifier keys, which input
  // methods use to tell which modifier changed
  CGEventRef event = CGEventCreateKeyboardEvent(nullptr, kVK_Shift, true);
  QVERIFY(event);
  const auto type = CGEventGetType(event);
  const auto keyCode = CGEventGetIntegerValueField(event, kCGKeyboardEventKeycode);
  CFRelease(event);

  QCOMPARE(type, kCGEventFlagsChanged);
  QCOMPARE(keyCode, int64_t(kVK_Shift));
}

void OSXKeyStateTests::fakePollShift()
{
  deskflow::KeyMap keyMap;
  EventQueue eventQueue;
  OSXKeyState keyState(&eventQueue, keyMap, {"en"}, true);
  keyState.updateKeyMap();

  keyState.fakeKeyDown(SHIFT_ID_L, 0, 1, "en");
  QVERIFY(isKeyPressed(keyState, SHIFT_BUTTON));

  keyState.fakeKeyUp(1);
  QVERIFY(!isKeyPressed(keyState, SHIFT_BUTTON));

  keyState.fakeKeyDown(SHIFT_ID_R, 0, 2, "en");
  QVERIFY(isKeyPressed(keyState, SHIFT_BUTTON));

  keyState.fakeKeyUp(2);
  QVERIFY(!isKeyPressed(keyState, SHIFT_BUTTON));
}

void OSXKeyStateTests::fakePollChar()
{
  deskflow::KeyMap keyMap;
  EventQueue eventQueue;
  OSXKeyState keyState(&eventQueue, keyMap, {"en"}, true);
  keyState.updateKeyMap();

  keyState.fakeKeyDown(A_CHAR_ID, 0, 1, "en");
  QVERIFY(isKeyPressed(keyState, A_CHAR_BUTTON));

  keyState.fakeKeyUp(1);
  QVERIFY(!isKeyPressed(keyState, A_CHAR_BUTTON));

  // HACK: delete the key in case it was typed into a text editor.
  // we should really set focus to an invisible window.
  keyState.fakeKeyDown(kKeyBackSpace, 0, 2, "en");
  keyState.fakeKeyUp(2);
}

void OSXKeyStateTests::fakePollCharWithModifier()
{
  deskflow::KeyMap keyMap;
  EventQueue eventQueue;
  OSXKeyState keyState(&eventQueue, keyMap, {"en"}, true);
  keyState.updateKeyMap();

  keyState.fakeKeyDown(A_CHAR_ID, KeyModifierShift, 1, "en");
  QVERIFY(isKeyPressed(keyState, A_CHAR_BUTTON));

  keyState.fakeKeyUp(1);
  QVERIFY(!isKeyPressed(keyState, A_CHAR_BUTTON));

  // HACK: delete the key in case it was typed into a text editor.
  // we should really set focus to an invisible window.
  keyState.fakeKeyDown(kKeyBackSpace, 0, 2, "en");
  keyState.fakeKeyUp(2);
}

bool OSXKeyStateTests::isKeyPressed(const OSXKeyState &keyState, KeyButton button)
{
  // HACK: allow os to realize key state changes.
  Arch::sleep(.2);

  IKeyState::KeyButtonSet pressed;
  keyState.pollPressedKeys(pressed);

  IKeyState::KeyButtonSet::const_iterator it;
  for (it = pressed.begin(); it != pressed.end(); ++it) {
    LOG_DEBUG("checking key %d", *it);
    if (*it == button) {
      return true;
    }
  }
  return false;
}

QTEST_MAIN(OSXKeyStateTests)
