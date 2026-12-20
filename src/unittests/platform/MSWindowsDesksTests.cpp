/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "arch/Arch.h"
#include "base/Log.h"
#include "base/IJob.h"
#include "deskflow/IScreenSaver.h"
#include "platform/MSWindowsComputer.h"
#include "platform/MSWindowsDesks.h"

#include <QElapsedTimer>
#include <QTest>
#include <QScopeGuard>

#include <string>

namespace {
class InactiveSaver : public IScreenSaver
{
public:
  void enable() override {}
  void disable() override {}
  void activate() override {}
  void deactivate() override {}
  bool isActive() const override { return false; }
};

class CountSyncs : public IJob
{
public:
  void run() override { ++count; }
  int count = 0;
};
struct DialogSearch
{
  DWORD pid;
  HWND hwnd = nullptr;
};

BOOL CALLBACK findProcessDialog(HWND hwnd, LPARAM value)
{
  auto &search = *reinterpret_cast<DialogSearch *>(value);
  DWORD pid = 0;
  GetWindowThreadProcessId(hwnd, &pid);
  wchar_t windowClass[32]{};
  if (pid == search.pid && IsWindowVisible(hwnd) && GetClassNameW(hwnd, windowClass, 32) &&
      std::wstring_view(windowClass) == L"#32770") {
    search.hwnd = hwnd;
    return FALSE;
  }
  return TRUE;
}
} // namespace

class MSWindowsDesksTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void initTestCase()
  {
    m_arch.init();
    MSWindowsComputer::init(GetModuleHandleW(nullptr));
  }

  void inaccessibleDesktopDiscardsTargetAndRemembersEnterLeave()
  {
    MSWindowsDesks desks(false, false, nullptr, nullptr, nullptr);
    MSWindowsDesks::Desk oldDesk{};
    desks.m_activeDesk = &oldDesk;
    desks.m_activeDeskName = L"old";
    desks.checkDesk(nullptr);
    QVERIFY(desks.m_activeDesk == nullptr);
    QVERIFY(desks.m_activeDeskName.empty());
    QVERIFY(desks.m_desks.empty());
    desks.enter();
    QVERIFY(desks.m_isOnComputer);
    desks.leave(nullptr);
    QVERIFY(!desks.m_isOnComputer);
    desks.enter();
    QVERIFY(desks.m_isOnComputer);
    QVERIFY(desks.m_desks.empty());
  }

  void failedPostDoesNotWaitForAnAcknowledgement()
  {
    MSWindowsDesks desks(false, false, nullptr, nullptr, nullptr);
    MSWindowsDesks::Desk deadDesk{};
    // A valid window handle passes the dispatch guard, but the target thread does not exist.
    deadDesk.m_window = GetDesktopWindow();
    deadDesk.m_threadID = 0xffffffff;
    desks.m_activeDesk = &deadDesk;
    QElapsedTimer timer;
    timer.start();
    desks.enter();
    QVERIFY(timer.elapsed() < 1000);
    QVERIFY(desks.m_isOnComputer);
    desks.m_activeDesk = nullptr;
  }

  void resumesOnTheSameAccessibleDesktopAfterAnInterruption()
  {
    InactiveSaver saver;
    auto *syncs = new CountSyncs;
    MSWindowsDesks desks(false, false, &saver, nullptr, syncs);
    const auto name = L"DeskflowResumeTest" + std::to_wstring(GetCurrentProcessId());
    constexpr DWORD rights = DESKTOP_CREATEWINDOW | DESKTOP_READOBJECTS | DESKTOP_WRITEOBJECTS;
    auto desktop = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, rights, nullptr);
    QVERIFY(desktop);
    desks.enter();
    desks.checkDesk(desktop);
    QVERIFY(desks.m_activeDesk && desks.m_activeDesk->m_window);
    QCOMPARE(syncs->count, 1);
    desks.checkDesk(nullptr);
    QVERIFY(!desks.m_activeDesk);
    desks.leave(nullptr);
    desks.enter();
    desktop = OpenDesktopW(name.c_str(), 0, FALSE, rights);
    QVERIFY(desktop);
    desks.checkDesk(desktop);
    QVERIFY(desks.m_activeDesk && desks.m_activeDesk->m_window);
    QVERIFY(desks.m_isOnComputer);
    QCOMPARE(desks.m_desks.size(), size_t(1));
    QCOMPARE(syncs->count, 2);
  }

  void absoluteCoordinatesAcrossDisplays_data()
  {
    QTest::addColumn<int>("origin");
    QTest::addColumn<int>("extent");
    QTest::addColumn<int>("pixel");
    QTest::addColumn<int>("expected");
    QTest::newRow("left monitor edge") << -1920 << 4480 << -1920 << -1920;
    QTest::newRow("left monitor interior") << -1920 << 4480 << -750 << -750;
    QTest::newRow("monitor boundary") << -1920 << 4480 << 0 << 0;
    QTest::newRow("right monitor edge") << -1920 << 4480 << 2559 << 2559;
    QTest::newRow("outside desktop") << -1920 << 4480 << 6000 << 2559;
    QTest::newRow("above primary") << -1080 << 2160 << -500 << -500;
    QTest::newRow("one pixel extent") << 0 << 1 << 0 << 0;
  }

  void absoluteCoordinatesAcrossDisplays()
  {
    QFETCH(int, origin);
    QFETCH(int, extent);
    QFETCH(int, pixel);
    QFETCH(int, expected);
    const auto absolute = MSWindowsDesks::normalizedCoordinate(pixel, origin, extent);
    QVERIFY(absolute >= 0 && absolute <= 65535);
    QCOMPARE(int64_t{origin} + int64_t{absolute} * extent / 65536, int64_t{expected});
  }

  void environmentDialogAllowsClientReentry()
  {
    if (!qEnvironmentVariableIsSet("DESKFLOW_TEST_ENVIRONMENT_DIALOG"))
      QSKIP("Opt-in integration test on a private Windows desktop");

    const auto name = L"DeskflowEnvTest" + std::to_wstring(GetCurrentProcessId());
    const auto desktop = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, GENERIC_ALL, nullptr);
    QVERIFY(desktop);
    const auto closeDesktop = qScopeGuard([desktop] { CloseDesktop(desktop); });
    wchar_t systemDir[MAX_PATH]{};
    QVERIFY(GetSystemDirectoryW(systemDir, MAX_PATH));
    const std::wstring program = std::wstring(systemDir) + L"\\rundll32.exe";
    std::wstring command = L"\"" + program + L"\" sysdm.cpl,EditEnvironmentVariables";
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    std::wstring desktopName(name);
    startup.lpDesktop = desktopName.data();
    PROCESS_INFORMATION process{};
    QVERIFY(CreateProcessW(program.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, systemDir, &startup, &process));
    CloseHandle(process.hThread);
    DialogSearch search{process.dwProcessId};
    const auto closeDialog = qScopeGuard([&] {
      if (search.hwnd)
        PostMessageW(search.hwnd, WM_COMMAND, IDCANCEL, 0);
      if (WaitForSingleObject(process.hProcess, 1500) == WAIT_TIMEOUT) {
        TerminateProcess(process.hProcess, 1);
        WaitForSingleObject(process.hProcess, 1500);
      }
      CloseHandle(process.hProcess);
    });
    QTRY_VERIFY_WITH_TIMEOUT((EnumDesktopWindows(desktop, findProcessDialog, reinterpret_cast<LPARAM>(&search)), search.hwnd != nullptr), 6000);

    InactiveSaver saver;
    auto *syncs = new CountSyncs;
    MSWindowsDesks desks(false, false, &saver, nullptr, syncs);
    desks.enter();
    desks.checkDesk(OpenDesktopW(name.c_str(), 0, FALSE, DESKTOP_CREATEWINDOW | DESKTOP_READOBJECTS | DESKTOP_WRITEOBJECTS));
    QVERIFY(desks.m_activeDesk && desks.m_activeDesk->m_window);
    QElapsedTimer timer;
    timer.start();
    desks.enter();
    desks.updateKeys();
    QVERIFY(timer.elapsed() < 1000);
    QCOMPARE(syncs->count, 2);
    QVERIFY(IsWindowVisible(search.hwnd));
  }

  void readsTheNameOfAnOrdinaryDesktop()
  {
    MSWindowsDesks desks(false, false, nullptr, nullptr, nullptr);
    const auto name = L"DeskflowUnitTest" + std::to_wstring(GetCurrentProcessId());
    const auto desktop = CreateDesktopW(name.c_str(), nullptr, nullptr, 0, DESKTOP_CREATEWINDOW | DESKTOP_READOBJECTS, nullptr);
    QVERIFY(desktop);
    const auto actual = desks.getDesktopName(desktop);
    CloseDesktop(desktop);
    QVERIFY(actual == name);
  }

private:
  Arch m_arch;
  Log m_log;
};

QTEST_GUILESS_MAIN(MSWindowsDesksTests)
#include "MSWindowsDesksTests.moc"
