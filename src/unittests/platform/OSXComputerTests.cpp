/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "OSXComputerTests.h"

#include "platform/OSXComputer.h"

void OSXComputerTests::appSwitcherOpenAfter_inputEvent_tracksOpenState_data()
{
  QTest::addColumn<bool>("open");
  QTest::addColumn<int>("type");
  QTest::addColumn<int>("key");
  QTest::addColumn<qulonglong>("flags");
  QTest::addColumn<bool>("expected");

  const qulonglong cmd = kCGEventFlagMaskCommand;
  const qulonglong shift = kCGEventFlagMaskShift;

  // clang-format off
  QTest::newRow("commandTab")         << false << int(kCGEventKeyDown)       << int(kVK_Tab)     << cmd         << true;
  QTest::newRow("commandShiftTab")    << false << int(kCGEventKeyDown)       << int(kVK_Tab)     << (cmd | shift) << true;
  QTest::newRow("tabWithoutCommand")  << false << int(kCGEventKeyDown)       << int(kVK_Tab)     << 0ULL        << false;
  QTest::newRow("commandOnly")        << false << int(kCGEventFlagsChanged)  << int(kVK_Command) << cmd         << false;
  QTest::newRow("commandReleased")    << true  << int(kCGEventFlagsChanged)  << int(kVK_Command) << 0ULL        << false;
  QTest::newRow("shiftWhileOpen")     << true  << int(kCGEventFlagsChanged)  << int(kVK_Shift)   << (cmd | shift) << true;
  QTest::newRow("escapeCancels")      << true  << int(kCGEventKeyDown)       << int(kVK_Escape)  << cmd         << false;
  QTest::newRow("clickCloses")        << true  << int(kCGEventLeftMouseDown) << 0                << cmd         << false;
  QTest::newRow("moveKeepsOpen")      << true  << int(kCGEventMouseMoved)    << 0                << cmd         << true;
  QTest::newRow("tabRepeatKeepsOpen") << true  << int(kCGEventKeyDown)       << int(kVK_Tab)     << cmd         << true;
  // clang-format on
}

void OSXComputerTests::appSwitcherOpenAfter_inputEvent_tracksOpenState()
{
  QFETCH(bool, open);
  QFETCH(int, type);
  QFETCH(int, key);
  QFETCH(qulonglong, flags);
  QFETCH(bool, expected);

  QCOMPARE(OSXComputer::appSwitcherOpenAfter(open, CGEventType(type), CGKeyCode(key), CGEventFlags(flags)), expected);
}

QTEST_MAIN(OSXComputerTests)
