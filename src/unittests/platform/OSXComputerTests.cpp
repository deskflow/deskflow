/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "OSXComputerTests.h"

#include "platform/OSXComputer.h"

#include <algorithm>

namespace {

// counts hides the way macOS does: a show does nothing once the cursor is visible
struct FakeCursor
{
  int hideCount = 0;
  bool away = true;
  bool shownByMacOS = false;
  bool refusesHide = false;
  std::function<void()> onShow;

  OSXComputer::CursorHideDeps deps()
  {
    return {
        .show =
            [this] {
              hideCount = std::max(0, hideCount - 1);
              if (onShow) {
                onShow();
              }
            },
        .hide =
            [this] {
              ++hideCount;
              shownByMacOS = shownByMacOS && refusesHide;
            },
        .isVisible = [this] { return hideCount == 0 || shownByMacOS || refusesHide; },
        .isAway = [this] { return away; },
    };
  }
};

} // namespace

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

void OSXComputerTests::rehideCursorWith_shownByMacOS_hidesAgain()
{
  FakeCursor cursor{.hideCount = 1, .shownByMacOS = true};

  const bool hidden = OSXComputer::rehideCursorWith(cursor.deps());

  QVERIFY(hidden);
}

void OSXComputerTests::rehideCursorWith_away_keepsHideCount()
{
  FakeCursor cursor{.hideCount = 1};

  OSXComputer::rehideCursorWith(cursor.deps());

  QCOMPARE(cursor.hideCount, 1);
}

void OSXComputerTests::rehideCursorWith_returnedBefore_leavesCursorShown()
{
  FakeCursor cursor{.hideCount = 0, .away = false};

  OSXComputer::rehideCursorWith(cursor.deps());

  QCOMPARE(cursor.hideCount, 0);
}

void OSXComputerTests::rehideCursorWith_returnedBetweenShowAndHide_leavesCursorShown()
{
  FakeCursor cursor{.hideCount = 1};
  auto deps = cursor.deps();
  // the return's one show lands between the re-hide's show and its hide
  cursor.onShow = [&] {
    cursor.onShow = nullptr;
    cursor.away = false;
    deps.show();
  };

  OSXComputer::rehideCursorWith(deps);

  QCOMPARE(cursor.hideCount, 0);
}

void OSXComputerTests::rehideCursorWith_hideRefused_reportsVisible()
{
  FakeCursor cursor{.hideCount = 1, .refusesHide = true};

  const bool hidden = OSXComputer::rehideCursorWith(cursor.deps());

  QVERIFY(!hidden);
}

QTEST_MAIN(OSXComputerTests)
