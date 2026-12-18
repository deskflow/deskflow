/*
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "platform/OSXComputer.h"
#include <QTest>
#include <unistd.h>

class OSXLocalInputTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void hardwarePointerActivity()
  {
    auto event = CGEventCreateMouseEvent(nullptr, kCGEventMouseMoved, CGPointZero, kCGMouseButtonLeft);
    QVERIFY(event);
    CGEventSetIntegerValueField(event, kCGEventSourceUnixProcessID, 0);
    CGEventSetIntegerValueField(event, kCGEventSourceStateID, kCGEventSourceStateHIDSystemState);
    for (auto type :
         {kCGEventMouseMoved, kCGEventLeftMouseDragged, kCGEventRightMouseDragged, kCGEventOtherMouseDragged}) {
      QVERIFY(OSXComputer::isLocalPointerInput(type, event));
    }
    QVERIFY(!OSXComputer::isLocalPointerInput(kCGEventKeyDown, event));
    QVERIFY(!OSXComputer::isLocalPointerInput(kCGEventScrollWheel, event));
    QVERIFY(!OSXComputer::isLocalPointerInput(kCGEventLeftMouseDown, event));
    QVERIFY(!OSXComputer::isLocalPointerInput(kCGEventTapDisabledByTimeout, event));
    CFRelease(event);
  }

  void injectedMouseDoesNotRestoreCursor()
  {
    // Same creation path as Deskflow's postMouseEvent; never post test events.
    auto event = CGEventCreateMouseEvent(nullptr, kCGEventMouseMoved, CGPointZero, kCGMouseButtonLeft);
    QVERIFY(event);
    QVERIFY(!OSXComputer::isLocalPointerInput(kCGEventMouseMoved, event));

    // Synthetic input can explicitly select the HID source state, too.
    CGEventSetIntegerValueField(event, kCGEventSourceStateID, kCGEventSourceStateHIDSystemState);
    CGEventSetIntegerValueField(event, kCGEventSourceUnixProcessID, getpid());
    QVERIFY(!OSXComputer::isLocalPointerInput(kCGEventMouseMoved, event));

    CGEventSetIntegerValueField(event, kCGEventSourceUnixProcessID, 0);
    CGEventSetIntegerValueField(event, kCGEventSourceStateID, kCGEventSourceStatePrivate);
    QVERIFY(OSXComputer::isLocalPointerInput(kCGEventMouseMoved, event));
    QVERIFY(!OSXComputer::isLocalPointerInput(kCGEventMouseMoved, nullptr));
    CFRelease(event);
  }
};

QTEST_GUILESS_MAIN(OSXLocalInputTests)
#include "OSXLocalInputTests.moc"
