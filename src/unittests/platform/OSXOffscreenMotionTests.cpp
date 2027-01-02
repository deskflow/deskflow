/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2027 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "OSXOffscreenMotionTests.h"

#include "platform/OSXComputer.h"

#include <limits>

void OSXOffscreenMotionTests::rawDelta_passedThroughAndClearsSyntheticAnchor()
{
  OSXComputer::OffscreenDeltaState state;
  int32_t dx = 0;
  int32_t dy = 0;

  QVERIFY(!OSXComputer::resolveOffscreenMouseDelta(0, 0, CGPointMake(100, 200), state, dx, dy));
  QVERIFY(state.hasLastPos);

  QVERIFY(OSXComputer::resolveOffscreenMouseDelta(-12, 7, CGPointMake(100, 200), state, dx, dy));
  QCOMPARE(dx, -12);
  QCOMPARE(dy, 7);
  QVERIFY(!state.hasLastPos);

  // Next synthetic event must re-anchor instead of diffing against (100, 200).
  QVERIFY(!OSXComputer::resolveOffscreenMouseDelta(0, 0, CGPointMake(500, 600), state, dx, dy));
  QCOMPARE(dx, 0);
  QCOMPARE(dy, 0);
  QVERIFY(state.hasLastPos);
}

void OSXOffscreenMotionTests::zeroDelta_firstEventAnchorsWithoutEmitting()
{
  OSXComputer::OffscreenDeltaState state;
  int32_t dx = 99;
  int32_t dy = 99;

  QVERIFY(!OSXComputer::resolveOffscreenMouseDelta(0, 0, CGPointMake(800, 450), state, dx, dy));
  QCOMPARE(dx, 0);
  QCOMPARE(dy, 0);
  QVERIFY(state.hasLastPos);
}

void OSXOffscreenMotionTests::zeroDelta_subsequentEventsEmitPositionDeltas()
{
  OSXComputer::OffscreenDeltaState state;
  int32_t dx = 0;
  int32_t dy = 0;

  QVERIFY(!OSXComputer::resolveOffscreenMouseDelta(0, 0, CGPointMake(800, 450), state, dx, dy));

  QVERIFY(OSXComputer::resolveOffscreenMouseDelta(0, 0, CGPointMake(760, 470), state, dx, dy));
  QCOMPARE(dx, -40);
  QCOMPARE(dy, 20);

  QVERIFY(OSXComputer::resolveOffscreenMouseDelta(0, 0, CGPointMake(775, 465), state, dx, dy));
  QCOMPARE(dx, 15);
  QCOMPARE(dy, -5);
}

void OSXOffscreenMotionTests::zeroDelta_stationaryEventEmitsNothing()
{
  OSXComputer::OffscreenDeltaState state;
  int32_t dx = 0;
  int32_t dy = 0;

  QVERIFY(!OSXComputer::resolveOffscreenMouseDelta(0, 0, CGPointMake(320, 240), state, dx, dy));
  QVERIFY(!OSXComputer::resolveOffscreenMouseDelta(0, 0, CGPointMake(320, 240), state, dx, dy));
  QCOMPARE(dx, 0);
  QCOMPARE(dy, 0);
}

void OSXOffscreenMotionTests::zeroDelta_fractionalMovesAccumulateWithoutDrift()
{
  OSXComputer::OffscreenDeltaState state;
  int32_t dx = 0;
  int32_t dy = 0;

  QVERIFY(!OSXComputer::resolveOffscreenMouseDelta(0, 0, CGPointMake(100.0, 200.0), state, dx, dy));

  int32_t totalDx = 0;
  for (int i = 1; i <= 5; ++i) {
    if (OSXComputer::resolveOffscreenMouseDelta(0, 0, CGPointMake(100.0 + 0.4 * i, 200.0), state, dx, dy)) {
      totalDx += dx;
    }
  }
  QCOMPARE(totalDx, 2);
}

void OSXOffscreenMotionTests::zeroDelta_afterStateResetReanchorsCleanly()
{
  OSXComputer::OffscreenDeltaState state;
  int32_t dx = 0;
  int32_t dy = 0;

  QVERIFY(!OSXComputer::resolveOffscreenMouseDelta(0, 0, CGPointMake(100, 100), state, dx, dy));
  QVERIFY(OSXComputer::resolveOffscreenMouseDelta(0, 0, CGPointMake(120, 100), state, dx, dy));
  QCOMPARE(dx, 20);

  state.reset();

  QVERIFY(!OSXComputer::resolveOffscreenMouseDelta(0, 0, CGPointMake(900, 500), state, dx, dy));
  QVERIFY(OSXComputer::resolveOffscreenMouseDelta(0, 0, CGPointMake(880, 510), state, dx, dy));
  QCOMPARE(dx, -20);
  QCOMPARE(dy, 10);
}

void OSXOffscreenMotionTests::zeroDelta_nonFinitePositionIgnored()
{
  OSXComputer::OffscreenDeltaState state;
  int32_t dx = 0;
  int32_t dy = 0;
  const double nan = std::numeric_limits<double>::quiet_NaN();

  QVERIFY(!OSXComputer::resolveOffscreenMouseDelta(0, 0, CGPointMake(nan, 100.0), state, dx, dy));
  QVERIFY(!state.hasLastPos);
}

void OSXOffscreenMotionTests::cgEvent_syntheticMouseMoveHasZeroRawDeltaAndValidLocation()
{
  CGEventRef first = CGEventCreateMouseEvent(nullptr, kCGEventMouseMoved, CGPointMake(600, 400), kCGMouseButtonLeft);
  CGEventRef second = CGEventCreateMouseEvent(nullptr, kCGEventMouseMoved, CGPointMake(520, 430), kCGMouseButtonLeft);
  QVERIFY(first != nullptr);
  QVERIFY(second != nullptr);

  const auto rawDx1 = static_cast<int32_t>(CGEventGetIntegerValueField(first, kCGMouseEventDeltaX));
  const auto rawDy1 = static_cast<int32_t>(CGEventGetIntegerValueField(first, kCGMouseEventDeltaY));
  const auto rawDx2 = static_cast<int32_t>(CGEventGetIntegerValueField(second, kCGMouseEventDeltaX));
  const auto rawDy2 = static_cast<int32_t>(CGEventGetIntegerValueField(second, kCGMouseEventDeltaY));
  QCOMPARE(rawDx1, 0);
  QCOMPARE(rawDy1, 0);
  QCOMPARE(rawDx2, 0);
  QCOMPARE(rawDy2, 0);

  OSXComputer::OffscreenDeltaState state;
  int32_t dx = 0;
  int32_t dy = 0;
  QVERIFY(!OSXComputer::resolveOffscreenMouseDelta(rawDx1, rawDy1, CGEventGetLocation(first), state, dx, dy));
  QVERIFY(OSXComputer::resolveOffscreenMouseDelta(rawDx2, rawDy2, CGEventGetLocation(second), state, dx, dy));
  QCOMPARE(dx, -80);
  QCOMPARE(dy, 30);

  CFRelease(first);
  CFRelease(second);
}

QTEST_MAIN(OSXOffscreenMotionTests)
