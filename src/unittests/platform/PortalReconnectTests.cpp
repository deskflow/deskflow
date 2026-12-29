/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "PortalReconnectTests.h"

#include "platform/PortalReconnect.h"

#include <QStandardPaths>

namespace {
gboolean countAttempt(gpointer data)
{
  ++*static_cast<int *>(data);
  return G_SOURCE_REMOVE;
}

void dispatchPending()
{
  while (g_main_context_iteration(nullptr, false)) {
  }
}
} // namespace

void PortalReconnectTests::repeatedFailures_backOffUntilCapped()
{
  deskflow::PortalReconnect retry;
  for (auto delay : {1000u, 2000u, 4000u, 8000u, 16000u, 32000u})
    QCOMPARE(retry.nextDelayMs(), delay);

  for (int i = 0; i < 100000; ++i)
    QCOMPARE(retry.nextDelayMs(), 60000u);
}

void PortalReconnectTests::successfulSession_resetsDelay()
{
  deskflow::PortalReconnect retry;
  retry.nextDelayMs();
  retry.nextDelayMs();
  retry.reset();
  QCOMPARE(retry.nextDelayMs(), 1000u);
}

void PortalReconnectTests::replacingPendingAttempt_onlyRunsLatest()
{
  int oldAttempts = 0;
  int newAttempts = 0;
  deskflow::PortalReconnect retry;
  retry.schedule(countAttempt, &oldAttempts, 0);
  retry.schedule(countAttempt, &newAttempts, 0);
  dispatchPending();
  QCOMPARE(oldAttempts, 0);
  QCOMPARE(newAttempts, 1);
}

void PortalReconnectTests::destruction_cancelsPendingAttempt()
{
  int attempts = 0;
  {
    deskflow::PortalReconnect retry;
    retry.schedule(countAttempt, &attempts, 0);
  }
  dispatchPending();
  QCOMPARE(attempts, 0);
}

void PortalReconnectTests::screenSaverInactive_expeditesSingleRetry()
{
  if (QStandardPaths::findExecutable("dbus-daemon").isEmpty())
    QSKIP("A private test bus requires dbus-daemon");

  g_autoptr(GTestDBus) testBus = g_test_dbus_new(G_TEST_DBUS_NONE);
  g_test_dbus_up(testBus);
  g_autoptr(GDBusConnection) bus = g_bus_get_sync(G_BUS_TYPE_SESSION, nullptr, nullptr);
  QVERIFY(bus);
  struct ScreenSaver
  {
    const char *name;
    const char *path;
  };
  constexpr ScreenSaver standard{"org.freedesktop.ScreenSaver", "/org/freedesktop/ScreenSaver"};
  constexpr ScreenSaver gnome{"org.gnome.ScreenSaver", "/org/gnome/ScreenSaver"};
  for (const auto &service : {standard, gnome}) {
    g_autoptr(GVariant) reply = g_dbus_connection_call_sync(
        bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "RequestName",
        g_variant_new("(su)", service.name, 0u), G_VARIANT_TYPE("(u)"), G_DBUS_CALL_FLAGS_NONE, 2000, nullptr, nullptr
    );
    QVERIFY(reply);
  }

  auto signal = [&](const ScreenSaver &service, bool active) {
    return g_dbus_connection_emit_signal(
        bus, nullptr, service.path, service.name, "ActiveChanged", g_variant_new("(b)", active), nullptr
    );
  };

  deskflow::PortalReconnect retry;
  for (const auto &service : {standard, gnome}) {
    int attempts = 0;
    retry.schedule(countAttempt, &attempts, 60000);
    QVERIFY(signal(service, true));
    QTest::qWait(30);
    dispatchPending();
    QCOMPARE(attempts, 0);
    QVERIFY(signal(service, false));
    QTRY_VERIFY_WITH_TIMEOUT((dispatchPending(), attempts == 1), 1000);
    retry.reset();
  }

  int replaced = 0;
  int attempts = 0;
  retry.schedule(countAttempt, &replaced, 60000);
  QVERIFY(signal(gnome, false));
  retry.schedule(countAttempt, &attempts, 60000);
  QVERIFY(signal(standard, false));
  QVERIFY(signal(gnome, false));
  QTRY_VERIFY_WITH_TIMEOUT((dispatchPending(), attempts == 1), 1000);
  dispatchPending();
  QCOMPARE(replaced, 0);
  QCOMPARE(attempts, 1);

  QCOMPARE(retry.nextDelayMs(), 1000u);
  QCOMPARE(retry.nextDelayMs(), 1000u);
  QCOMPARE(retry.nextDelayMs(), 2000u);
  retry.reset();

  retry.schedule(countAttempt, &attempts, 1);
  QTRY_VERIFY_WITH_TIMEOUT((dispatchPending(), attempts == 2), 1000);
  QVERIFY(signal(gnome, false));
  QVERIFY(signal(standard, false));
  g_autoptr(GVariant) barrier = g_dbus_connection_call_sync(
      bus, "org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "GetId", nullptr,
      G_VARIANT_TYPE("(s)"), G_DBUS_CALL_FLAGS_NONE, 2000, nullptr, nullptr
  );
  QVERIFY(barrier);
  dispatchPending();
  QCOMPARE(attempts, 2);
  QCOMPARE(retry.nextDelayMs(), 0u);
  QCOMPARE(retry.nextDelayMs(), 1000u);
  QCOMPARE(retry.nextDelayMs(), 1000u);
  QCOMPARE(retry.nextDelayMs(), 2000u);

  retry.schedule(countAttempt, &attempts, 60000);
  QVERIFY(signal(gnome, true));
  QVERIFY(signal(gnome, false));
  QTRY_VERIFY_WITH_TIMEOUT((dispatchPending(), attempts == 3), 1000);
  retry.reset();
  QCOMPARE(retry.nextDelayMs(), 1000u);
  QCOMPARE(retry.nextDelayMs(), 2000u);
}

QTEST_APPLESS_MAIN(PortalReconnectTests)
