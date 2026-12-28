// SPDX-FileCopyrightText: 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
#include "platform/MSWindowsSwipes.h"

#include <QTest>
#include <limits>
#include <vector>
#include <windows.h>

class MSWindowsSwipesTests : public QObject
{
  Q_OBJECT
private Q_SLOTS:
  void releaseIsNotAutoRepeat()
  {
    for (unsigned scan : {0x1du, 0x2au, 0x0fu, 0x148u}) {
      const auto down = MSWindowsSwipes::keyMessage(scan, false);
      const auto up = MSWindowsSwipes::keyMessage(scan, true);
      QCOMPARE(down & 0xc0000000u, 0u);
      QCOMPARE(up & 0xc0000000u, 0x80000000u);
      QCOMPARE((up >> 16) & 0x1ffu, scan);
      QCOMPARE(up & 0x7fffffffu, down);
    }
  }

  void shortcuts()
  {
    using S = MSWindowsSwipes;
    using A = S::Action;
    auto check = [](A action, std::vector<unsigned> expected) {
      std::vector<unsigned> keys;
      std::vector<unsigned> messages;
      auto send = [&](unsigned key, unsigned message) {
        keys.push_back(key);
        messages.push_back(message);
      };
      S::dispatch(action, [](unsigned) { return false; }, send);
      QCOMPARE(keys.size(), 2 * expected.size());
      for (size_t i = 0; i < expected.size(); ++i) {
        const auto j = keys.size() - 1 - i;
        QCOMPARE(keys[i], expected[i]);
        QCOMPARE(keys[j], keys[i]);
        QCOMPARE(messages[i] & 0xc0000000u, 0u);
        QCOMPARE(messages[j], messages[i] | 0x80000000u);
        const auto heldScan = (messages[i] >> 16) & 0x1ffu;
        bool sent = false;
        S::dispatch(
            action, [heldScan](unsigned scan) { return scan == heldScan; }, [&](unsigned, unsigned) { sent = true; }
        );
        QVERIFY(!sent);
      }
    };
    check(A::Up, {VK_LCONTROL, VK_UP});
    check(A::Down, {VK_LCONTROL, VK_DOWN});
    check(A::Left, {VK_LCONTROL, VK_LEFT});
    check(A::Right, {VK_LCONTROL, VK_RIGHT});
    check(A::PreviousTab, {VK_LCONTROL, VK_LSHIFT, VK_TAB});
    check(A::NextTab, {VK_LCONTROL, VK_TAB});
    check(A::PageUp, {VK_PRIOR});
    check(A::PageDown, {VK_NEXT});
    check(A::None, {});
  }

  void directions()
  {
    using D = MSWindowsSwipes::Direction;
    QCOMPARE(MSWindowsSwipes::classify(2, -9), D::Up);
    QCOMPARE(MSWindowsSwipes::classify(-2, 9), D::Down);
    QCOMPARE(MSWindowsSwipes::classify(-9, 2), D::Left);
    QCOMPARE(MSWindowsSwipes::classify(9, -2), D::Right);
    QCOMPARE(MSWindowsSwipes::classify(0, 0), D::None);
    QCOMPARE(MSWindowsSwipes::classify(5, -4), D::None);
    QCOMPARE(MSWindowsSwipes::classify(1, std::numeric_limits<float>::quiet_NaN()), D::None);
  }

  void motion()
  {
    using D = MSWindowsSwipes::Direction;
    MSWindowsSwipes::Motion m;
    QCOMPARE(m.update(320, 0, 3, 10, false), D::None);
    QCOMPARE(m.update(400, 0, 4, 27, false), D::Right);
    QCOMPARE(m.peak, 4u);
    QCOMPARE(m.update(-900, 0, 3, 90, false), D::None);
    QCOMPARE(m.update(900, 0, 0, 100, true), D::None);
    m = {};
    QCOMPARE(m.update(-12, 1, 3, 14, true), D::Left);
    m = {};
    QCOMPARE(m.update(0, -100, 2, 80, true), D::None);
    QCOMPARE(m.update(500, 500, 3, 90, true), D::None);
    QCOMPARE(m.update(0, -600, 5, 100, true), D::None);
    m = {};
    QCOMPARE(m.update(0, -10, 3, 20, false), D::None);
    QCOMPARE(m.update(0, -12, 3, 55, false), D::Up);
  }

  void profiles()
  {
    using S = MSWindowsSwipes;
    using D = S::Direction;
    using A = S::Action;
    using P = S::Profile;
    QCOMPARE(S::map(D::Left, P::Browser), A::PreviousTab);
    QCOMPARE(S::map(D::Right, P::Browser), A::NextTab);
    QCOMPARE(S::map(D::Up, P::Browser), A::PageUp);
    QCOMPARE(S::map(D::Down, P::Browser), A::PageDown);
    QCOMPARE(S::map(D::Left, P::Desktop), A::Left);
    QCOMPARE(S::map(D::Right, P::Desktop), A::Right);
    QCOMPARE(S::map(D::Up, P::Desktop), A::Up);
    QCOMPARE(S::map(D::Down, P::Desktop), A::Down);
    QCOMPARE(S::map(D::Left, P::Disabled), A::None);
  }

  void repeatedCrossings()
  {
    MSWindowsSwipes swipes;
    auto unexpected = [](auto) { QFAIL("Unexpected gesture during initialization"); };
    if (!swipes.start(unexpected))
      QSKIP("Touchpad gestures unavailable on this Windows build");
    for (int i = 0; i < 10; ++i) {
      swipes.stop();
      QVERIFY(swipes.start(unexpected));
    }
    swipes.stop();
    swipes.stop();
  }
};

QTEST_GUILESS_MAIN(MSWindowsSwipesTests)
#include "MSWindowsSwipesTests.moc"
