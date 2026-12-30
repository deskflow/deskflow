/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "OSXComputerTests.h"

#include "platform/OSXComputer.h"

#include <QPointF>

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

const CGRect builtIn = CGRectMake(0, 0, 1728, 1117);

// the threshold has to fall between these: a fast move from a mouse in one event, and a warp left over from a
// display change while the mouse was moving
const int32_t fastMouseDelta = 40;
const int32_t warpLeftover = 434;

QPointF toQPointF(CGPoint point)
{
  return {point.x, point.y};
}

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

void OSXComputerTests::parkPointOnEdge_oneDisplay_middleOfRightEdge()
{
  const std::vector<CGRect> displays = {builtIn};

  const CGPoint park = OSXComputer::parkPointOnEdge(displays, false, CGPointZero);

  QCOMPARE(toQPointF(park), QPointF(1727, 558));
}

void OSXComputerTests::parkPointOnEdge_externalOnRight_externalRightEdge()
{
  const std::vector<CGRect> displays = {builtIn, CGRectMake(1728, -83, 1920, 1200)};

  const CGPoint park = OSXComputer::parkPointOnEdge(displays, false, CGPointZero);

  QCOMPARE(toQPointF(park), QPointF(3647, 517));
}

void OSXComputerTests::parkPointOnEdge_externalOnLeft_mainRightEdge()
{
  const std::vector<CGRect> displays = {builtIn, CGRectMake(-1920, 0, 1920, 1200)};

  const CGPoint park = OSXComputer::parkPointOnEdge(displays, false, CGPointZero);

  QCOMPARE(toQPointF(park), QPointF(1727, 558));
}

void OSXComputerTests::parkPointOnEdge_dockOnRight_middleOfBottomEdge()
{
  const std::vector<CGRect> displays = {builtIn};

  const CGPoint park = OSXComputer::parkPointOnEdge(displays, true, CGPointZero);

  QCOMPARE(toQPointF(park), QPointF(864, 1116));
}

void OSXComputerTests::parkPointOnEdge_dockOnRightExternalBelow_externalBottomEdge()
{
  const std::vector<CGRect> displays = {builtIn, CGRectMake(0, 1117, 1920, 1200)};

  const CGPoint park = OSXComputer::parkPointOnEdge(displays, true, CGPointZero);

  QCOMPARE(toQPointF(park), QPointF(960, 2316));
}

void OSXComputerTests::parkPointOnEdge_noDisplays_fallback()
{
  const std::vector<CGRect> displays;

  const CGPoint park = OSXComputer::parkPointOnEdge(displays, false, CGPointMake(5, 6));

  QCOMPARE(toQPointF(park), QPointF(5, 6));
}

void OSXComputerTests::isUnknownWarp_largeDeltaWhileExpected_true()
{
  const auto now = std::chrono::steady_clock::now();

  const bool warp = OSXComputer::isUnknownWarp(-warpLeftover, 0, now, now + std::chrono::milliseconds(100));

  QVERIFY(warp);
}

void OSXComputerTests::isUnknownWarp_mouseDeltaWhileExpected_false()
{
  const auto now = std::chrono::steady_clock::now();

  const bool warp = OSXComputer::isUnknownWarp(-fastMouseDelta, 0, now, now + std::chrono::milliseconds(100));

  QVERIFY(!warp);
}

void OSXComputerTests::isUnknownWarp_largeDeltaAfterExpected_false()
{
  const auto now = std::chrono::steady_clock::now();

  const bool warp = OSXComputer::isUnknownWarp(-warpLeftover, 0, now, now - std::chrono::milliseconds(1));

  QVERIFY(!warp);
}

QTEST_MAIN(OSXComputerTests)
