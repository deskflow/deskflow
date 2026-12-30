/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "EventQueueTests.h"

#include "base/EventQueue.h"

#include <QTest>

#include <memory>

void EventQueueTests::initTestCase()
{
  m_arch.init();
}

void EventQueueTests::dispatchEvent_noHandler_returnsFalse()
{
  EventQueue events;

  QVERIFY(!events.dispatchEvent(Event(EventTypes::ClientDisconnected, this)));
}

void EventQueueTests::dispatchEvent_noTypeHandler_dispatchesUnknownHandler()
{
  EventQueue events;
  bool fallbackCalled = false;
  events.addHandler(EventTypes::Unknown, this, [&fallbackCalled](const Event &) { fallbackCalled = true; });

  QVERIFY(events.dispatchEvent(Event(EventTypes::ClientDisconnected, this)));
  QVERIFY(fallbackCalled);
}

void EventQueueTests::dispatchEvent_handlerRemovesItself_keepsHandlerAliveUntilReturn()
{
  EventQueue events;
  auto handlerLifetime = std::make_shared<int>(1);
  std::weak_ptr<int> handlerLifetimeObserver = handlerLifetime;
  bool handlerAliveAfterRemoval = false;

  events.addHandler(
      EventTypes::ClientDisconnected, this,
      [this, &events, &handlerLifetimeObserver, &handlerAliveAfterRemoval, handlerLifetime](const Event &) {
        events.removeHandler(EventTypes::ClientDisconnected, this);
        handlerAliveAfterRemoval = handlerLifetime != nullptr && !handlerLifetimeObserver.expired();
      }
  );
  handlerLifetime.reset();

  QVERIFY(events.dispatchEvent(Event(EventTypes::ClientDisconnected, this)));
  QVERIFY(handlerAliveAfterRemoval);
  QVERIFY(handlerLifetimeObserver.expired());
}

void EventQueueTests::waitForReady_loopSignalledBeforeWait_returns()
{
  EventQueue events;
  events.addEvent(Event(EventTypes::Quit));
  events.loop();

  events.waitForReady();
}

namespace {

struct TestDelta
{
  int32_t x;
  int32_t y;

  static TestDelta *alloc(int32_t x, int32_t y)
  {
    auto *d = static_cast<TestDelta *>(std::malloc(sizeof(TestDelta)));
    d->x = x;
    d->y = y;
    return d;
  }
};

} // namespace

void EventQueueTests::coalescer_consecutiveMatchingEvents_mergesInPlace()
{
  EventQueue events;
  events.setCoalescer(
      EventTypes::PrimaryComputerMotionOnSecondary, this,
      [](Event &existing, const Event &incoming) {
        auto *dst = static_cast<TestDelta *>(existing.getData());
        const auto *src = static_cast<const TestDelta *>(incoming.getData());
        dst->x += src->x;
        dst->y += src->y;
        return true;
      }
  );

  int dispatchedCount = 0;
  int32_t totalX = 0;
  int32_t totalY = 0;
  events.addHandler(EventTypes::PrimaryComputerMotionOnSecondary, this, [&](const Event &e) {
    const auto *d = static_cast<const TestDelta *>(e.getData());
    ++dispatchedCount;
    totalX += d->x;
    totalY += d->y;
  });

  // Queue 5 back-to-back motion events before loop() drains m_pending into buffer
  events.addEvent(Event(EventTypes::PrimaryComputerMotionOnSecondary, this, TestDelta::alloc(1, -2)));
  events.addEvent(Event(EventTypes::PrimaryComputerMotionOnSecondary, this, TestDelta::alloc(3, 4)));
  events.addEvent(Event(EventTypes::PrimaryComputerMotionOnSecondary, this, TestDelta::alloc(-1, 5)));
  events.addEvent(Event(EventTypes::PrimaryComputerMotionOnSecondary, this, TestDelta::alloc(7, -3)));
  events.addEvent(Event(EventTypes::PrimaryComputerMotionOnSecondary, this, TestDelta::alloc(2, 1)));
  events.addEvent(Event(EventTypes::Quit));

  events.loop();

  QCOMPARE(dispatchedCount, 1);
  QCOMPARE(totalX, 12);
  QCOMPARE(totalY, 5);
}

void EventQueueTests::coalescer_interveningEvent_preservesStrictOrder()
{
  EventQueue events;
  events.setCoalescer(
      EventTypes::PrimaryComputerMotionOnSecondary, this,
      [](Event &existing, const Event &incoming) {
        auto *dst = static_cast<TestDelta *>(existing.getData());
        const auto *src = static_cast<const TestDelta *>(incoming.getData());
        dst->x += src->x;
        dst->y += src->y;
        return true;
      }
  );

  int motionCount = 0;
  int32_t curX = 0;
  int32_t curY = 0;
  int32_t clickX = -1;
  int32_t clickY = -1;

  events.addHandler(EventTypes::PrimaryComputerMotionOnSecondary, this, [&](const Event &e) {
    const auto *d = static_cast<const TestDelta *>(e.getData());
    ++motionCount;
    curX += d->x;
    curY += d->y;
  });
  events.addHandler(EventTypes::PrimaryComputerButtonDown, this, [&](const Event &) {
    clickX = curX;
    clickY = curY;
  });

  events.addEvent(Event(EventTypes::PrimaryComputerMotionOnSecondary, this, TestDelta::alloc(10, 20)));
  events.addEvent(Event(EventTypes::PrimaryComputerMotionOnSecondary, this, TestDelta::alloc(5, -5)));
  events.addEvent(Event(EventTypes::PrimaryComputerButtonDown, this));
  events.addEvent(Event(EventTypes::PrimaryComputerMotionOnSecondary, this, TestDelta::alloc(3, 4)));
  events.addEvent(Event(EventTypes::PrimaryComputerMotionOnSecondary, this, TestDelta::alloc(2, 6)));
  events.addEvent(Event(EventTypes::Quit));

  events.loop();

  QCOMPARE(motionCount, 2);
  QCOMPARE(clickX, 15);
  QCOMPARE(clickY, 15);
  QCOMPARE(curX, 20);
  QCOMPARE(curY, 25);
}

void EventQueueTests::coalescer_returnsFalse_enqueuesSeparately()
{
  EventQueue events;
  events.setCoalescer(
      EventTypes::PrimaryComputerMotionOnSecondary, this,
      [](Event &existing, const Event &incoming) {
        auto *dst = static_cast<TestDelta *>(existing.getData());
        const auto *src = static_cast<const TestDelta *>(incoming.getData());
        if (dst->x + src->x > 100) {
          return false;
        }
        dst->x += src->x;
        dst->y += src->y;
        return true;
      }
  );

  std::vector<int32_t> observedX;
  events.addHandler(EventTypes::PrimaryComputerMotionOnSecondary, this, [&](const Event &e) {
    observedX.push_back(static_cast<const TestDelta *>(e.getData())->x);
  });

  events.addEvent(Event(EventTypes::PrimaryComputerMotionOnSecondary, this, TestDelta::alloc(60, 0)));
  events.addEvent(Event(EventTypes::PrimaryComputerMotionOnSecondary, this, TestDelta::alloc(30, 0)));
  events.addEvent(Event(EventTypes::PrimaryComputerMotionOnSecondary, this, TestDelta::alloc(50, 0)));
  events.addEvent(Event(EventTypes::PrimaryComputerMotionOnSecondary, this, TestDelta::alloc(10, 0)));
  events.addEvent(Event(EventTypes::Quit));

  events.loop();

  const std::vector<int32_t> expected = {90, 60};
  QCOMPARE(observedX, expected);
}

void EventQueueTests::coalescer_removeCoalescer_stopsMerging()
{
  EventQueue events;
  events.setCoalescer(EventTypes::PrimaryComputerMotionOnSecondary, this, [](Event &, const Event &) { return true; });
  events.removeCoalescer(EventTypes::PrimaryComputerMotionOnSecondary, this);

  int count = 0;
  events.addHandler(EventTypes::PrimaryComputerMotionOnSecondary, this, [&](const Event &) { ++count; });

  events.addEvent(Event(EventTypes::PrimaryComputerMotionOnSecondary, this, TestDelta::alloc(1, 0)));
  events.addEvent(Event(EventTypes::PrimaryComputerMotionOnSecondary, this, TestDelta::alloc(2, 0)));
  events.addEvent(Event(EventTypes::Quit));

  events.loop();

  QCOMPARE(count, 2);
}

QTEST_MAIN(EventQueueTests)
