// SPDX-FileCopyrightText: 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
#include "platform/MSWindowsTouchpadScroll.h"

#include <QTest>
#include <array>

class MSWindowsTouchpadScrollTests : public QObject
{
  Q_OBJECT
  using Scroll = MSWindowsTouchpadScroll;
  using Frame = std::array<POINTER_TOUCH_INFO, 2>;
  static Frame frame(UINT32 id, LONG x, LONG y)
  {
    Frame f{};
    for (UINT32 i = 0; i < f.size(); ++i) {
      auto &p = f[i].pointerInfo;
      p.pointerId = i + 1;
      p.frameId = id;
      p.dwTime = id * 8;
      p.pointerFlags = POINTER_FLAG_INCONTACT;
      p.ptHimetricLocation = {x + static_cast<LONG>(i) * 500, y};
    }
    return f;
  }

private Q_SLOTS:
  void vertical()
  {
    Scroll::Motion m;
    QCOMPARE(m.update(frame(1, 0, 0)).y, 0);
    QCOMPARE(m.update(frame(2, 0, 60)).y, 0);
    QCOMPARE(m.update(frame(3, 0, 125)).y, WHEEL_DELTA);
    QCOMPARE(m.update(frame(4, 0, 375)).y, 2 * WHEEL_DELTA);
    QCOMPARE(m.update(frame(5, 0, 460)).y, 0);
    QCOMPARE(m.update(frame(6, 0, 335)).y, -WHEEL_DELTA);
    QCOMPARE(m.update(frame(7, 0, 1335)).y, 5 * WHEEL_DELTA);
    QCOMPARE(m.update(frame(8, 0, 6000)).y, 0);
  }

  void horizontalLock()
  {
    Scroll::Motion m;
    m.update(frame(1, 0, 0));
    QCOMPARE(m.update(frame(2, 20, 5)).x, 0);
    auto f = frame(3, 250, 5);
    std::swap(f[0], f[1]);
    QCOMPARE(m.update(f).x, -2 * WHEEL_DELTA);
    QCOMPARE(m.update(frame(4, 125, 800)).x, WHEEL_DELTA);
    QCOMPARE(m.update(frame(5, 125, 1000)).y, 0);
  }

  void duplicateAndTimeout()
  {
    Scroll::Motion m;
    m.update(frame(1, 0, 0));
    QCOMPARE(m.update(frame(2, 0, 125)).y, WHEEL_DELTA);
    QCOMPARE(m.update(frame(2, 0, 375)).y, 0);
    QCOMPARE(m.update(frame(3, 0, 250)).y, WHEEL_DELTA);
    QCOMPARE(m.update(frame(50, 0, 1000)).y, 0);
    QCOMPARE(m.update(frame(51, 0, 875)).y, -WHEEL_DELTA);
  }

  void interrupted()
  {
    for (int reason = 0; reason < 5; ++reason) {
      Scroll::Motion m;
      m.update(frame(1, 0, 0));
      m.update(frame(2, 0, 100));
      auto f = frame(3, 0, 300);
      if (reason == 0)
        f[0].pointerInfo.pointerFlags = POINTER_FLAG_CANCELED;
      if (reason == 1)
        f[1].pointerInfo.pointerFlags = POINTER_FLAG_UP;
      if (reason == 2)
        f[1].pointerInfo.pointerId = 7;
      if (reason == 3)
        f[0].pointerInfo.frameId = 9;
      if (reason == 4)
        f[0].pointerInfo.sourceDevice = reinterpret_cast<HANDLE>(1);
      QCOMPARE(m.update(f).y, 0);
      QCOMPARE(m.update(frame(4, 0, 550)).y, 0);
      QCOMPARE(m.update(frame(5, 0, 600)).y, 0);
    }
  }

  void extraContactAndPinch()
  {
    Scroll::Motion m;
    m.update(frame(1, 0, 0));
    auto f = frame(2, 0, 0);
    f[0].pointerInfo.ptHimetricLocation.x -= 300;
    f[1].pointerInfo.ptHimetricLocation.x += 300;
    QCOMPARE(m.update(f).x, 0);
    std::array<POINTER_TOUCH_INFO, 3> three{f[0], f[1], f[0]};
    QCOMPARE(m.update(three).x, 0);
    QCOMPARE(m.update(frame(3, 500, 0)).x, 0);
    QCOMPARE(m.update({}).x, 0);
  }

  void registration()
  {
    Scroll scroll;
    QVERIFY(!scroll.start(nullptr, GetCurrentThreadId()));
    HWND w = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT, L"STATIC", L"", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr,
        GetModuleHandleW(nullptr), nullptr
    );
    QVERIFY(w);
    if (!scroll.start(w, GetCurrentThreadId())) {
      DestroyWindow(w);
      QSKIP("Touchpad registration is unavailable on this Windows build");
    }
    for (int i = 0; i < 10; ++i) {
      QCOMPARE(GetWindowLongPtrW(w, GWLP_USERDATA), reinterpret_cast<LONG_PTR>(&scroll));
      QVERIFY(!scroll.handle(WM_MOUSEWHEEL, 0));
      scroll.stop();
      QCOMPARE(GetWindowLongPtrW(w, GWLP_USERDATA), LONG_PTR(0));
      QVERIFY(scroll.start(w, GetCurrentThreadId()));
    }
    scroll.stop();
    scroll.stop();
    DestroyWindow(w);
  }
};
QTEST_GUILESS_MAIN(MSWindowsTouchpadScrollTests)
#include "MSWindowsTouchpadScrollTests.moc"
