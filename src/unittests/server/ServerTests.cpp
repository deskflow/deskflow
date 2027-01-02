/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2027 Deskflow Developers
 * SPDX-FileCopyrightText: (C) 2025 Chris Rizzitello <sithlord48@gmail.com>
 * SPDX-FileCopyrightText: (C) 2014 - 2016 Synergy App Ltd
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "ServerTests.h"

#include "../deskflow/MockEventQueue.h"
#include "common/Settings.h"
#include "deskflow/Computer.h"
#include "deskflow/IPlatformComputer.h"
#include "deskflow/ipc/CoreIpcServer.h"
#include "io/IStream.h"
#include "server/ClientProxy.h"
#include "server/Config.h"
#include "server/PrimaryClient.h"
#include "server/Server.h"

#include <cstddef>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace {

class DispatchingEventQueue : public MockEventQueue
{
public:
  void addHandler(EventTypes type, void *target, const EventHandler &handler) override
  {
    m_handlers[{type, target}] = handler;
  }

  void removeHandler(EventTypes type, void *target) override
  {
    m_handlers.erase({type, target});
  }

  void addEvent(Event &&event) override
  {
    if (event.getType() == EventTypes::ServerComputerSwitched) {
      if (const auto *info = dynamic_cast<Server::SwitchToComputerInfo *>(event.getDataObject()); info != nullptr) {
        m_switchedComputers.push_back(info->m_computer);
      }
      Event::deleteData(event);
      return;
    }
    if (event.getType() == EventTypes::ServerConnected) {
      delete static_cast<Server::ComputerConnectedInfo *>(event.getData());
      return;
    }
    Event::deleteData(event);
  }

  bool dispatchEvent(const Event &event) override
  {
    const auto it = m_handlers.find({event.getType(), event.getTarget()});
    if (it == m_handlers.end()) {
      return false;
    }
    const auto handler = it->second;
    handler(event);
    return true;
  }

  const std::vector<std::string> &switchedComputers() const
  {
    return m_switchedComputers;
  }

  void clearSwitchedComputers()
  {
    m_switchedComputers.clear();
  }

private:
  std::map<std::pair<EventTypes, void *>, EventHandler> m_handlers;
  std::vector<std::string> m_switchedComputers;
};

class NullStream : public deskflow::IStream
{
public:
  void close() override
  {
  }
  uint32_t read(void *, uint32_t) override
  {
    return 0;
  }
  void write(const void *, uint32_t) override
  {
  }
  void flush() override
  {
  }
  void shutdownInput() override
  {
  }
  void shutdownOutput() override
  {
  }
  void *getEventTarget() const override
  {
    return const_cast<NullStream *>(this);
  }
  bool isReady() const override
  {
    return false;
  }
  uint32_t getSize() const override
  {
    return 0;
  }
};

class FakePrimaryPlatformComputer : public IPlatformComputer
{
public:
  explicit FakePrimaryPlatformComputer(const IEventQueue *events) : IPlatformComputer(events)
  {
  }

  void *getEventTarget() const override
  {
    return const_cast<FakePrimaryPlatformComputer *>(this);
  }
  bool getClipboard(ClipboardID, IClipboard *) const override
  {
    return false;
  }
  void getShape(int32_t &x, int32_t &y, int32_t &width, int32_t &height) const override
  {
    x = m_x;
    y = m_y;
    width = m_w;
    height = m_h;
  }
  void getCursorPos(int32_t &x, int32_t &y) const override
  {
    x = m_cursorX;
    y = m_cursorY;
  }
  void reconfigure(uint32_t) override
  {
  }
  uint32_t activeSides() override
  {
    return 0;
  }
  void warpCursor(int32_t x, int32_t y) override
  {
    m_cursorX = x;
    m_cursorY = y;
    ++m_warpCount;
  }
  uint32_t registerHotKey(KeyID, KeyModifierMask) override
  {
    return 0;
  }
  void unregisterHotKey(uint32_t) override
  {
  }
  void fakeInputBegin() override
  {
  }
  void fakeInputEnd() override
  {
  }
  int32_t getJumpZoneSize() const override
  {
    return m_jumpZoneSize;
  }
  bool isAnyMouseButtonDown(uint32_t &) const override
  {
    return false;
  }
  void getCursorCenter(int32_t &x, int32_t &y) const override
  {
    x = m_x + m_w / 2;
    y = m_y + m_h / 2;
  }
  void fakeMouseButton(ButtonID, bool) override
  {
  }
  void fakeMouseMove(int32_t, int32_t) override
  {
  }
  void fakeMouseRelativeMove(int32_t, int32_t) const override
  {
  }
  void fakeMouseWheel(ScrollDelta) const override
  {
  }
  void updateKeyMap() override
  {
  }
  void updateKeyState() override
  {
  }
  void setHalfDuplexMask(KeyModifierMask) override
  {
  }
  void fakeKeyDown(KeyID, KeyModifierMask, KeyButton, const std::string &) override
  {
  }
  bool fakeKeyRepeat(KeyID, KeyModifierMask, int32_t, KeyButton, const std::string &) override
  {
    return true;
  }
  bool fakeKeyUp(KeyButton) override
  {
    return true;
  }
  void fakeAllKeysUp() override
  {
  }
  bool fakeCtrlAltDel() override
  {
    return false;
  }
  bool isKeyDown(KeyButton) const override
  {
    return false;
  }
  KeyModifierMask getActiveModifiers() const override
  {
    return 0;
  }
  KeyModifierMask pollActiveModifiers() const override
  {
    return 0;
  }
  int32_t pollActiveGroup() const override
  {
    return 0;
  }
  void pollPressedKeys(KeyButtonSet &) const override
  {
  }
  void enable() override
  {
  }
  void disable() override
  {
  }
  void enter() override
  {
    ++m_enterCount;
  }
  bool canLeave() override
  {
    return m_canLeave;
  }
  void leave() override
  {
    ++m_leaveCount;
  }
  bool setClipboard(ClipboardID, const IClipboard *) override
  {
    return true;
  }
  void checkClipboards() override
  {
  }
  void openScreensaver(bool) override
  {
  }
  void closeScreensaver() override
  {
  }
  void screensaver(bool) override
  {
  }
  void resetOptions() override
  {
  }
  void setOptions(const OptionsList &) override
  {
  }
  void setSequenceNumber(uint32_t) override
  {
  }
  std::string getSecureInputApp() const override
  {
    return {};
  }
  bool isPrimary() const override
  {
    return true;
  }

protected:
  void handleSystemEvent(const Event &) override
  {
  }

public:
  int32_t m_x = 0;
  int32_t m_y = 0;
  int32_t m_w = 1920;
  int32_t m_h = 1080;
  int32_t m_jumpZoneSize = 1;
  int32_t m_cursorX = 500;
  int32_t m_cursorY = 400;
  bool m_canLeave = true;
  int m_enterCount = 0;
  int m_leaveCount = 0;
  int m_warpCount = 0;
};

class FakeSecondaryClient : public ClientProxy
{
public:
  explicit FakeSecondaryClient(const std::string &name) : ClientProxy(name, new NullStream())
  {
  }

  bool getClipboard(ClipboardID, IClipboard *) const override
  {
    return false;
  }
  void getShape(int32_t &x, int32_t &y, int32_t &width, int32_t &height) const override
  {
    x = 0;
    y = 0;
    width = 1920;
    height = 1080;
  }
  void getCursorPos(int32_t &x, int32_t &y) const override
  {
    x = 960;
    y = 540;
  }
  void enter(int32_t, int32_t, uint32_t, KeyModifierMask, bool) override
  {
    ++m_enterCount;
  }
  bool leave() override
  {
    ++m_leaveCount;
    return true;
  }
  void setClipboard(ClipboardID, const IClipboard *) override
  {
  }
  void grabClipboard(ClipboardID) override
  {
  }
  void setClipboardDirty(ClipboardID, bool) override
  {
  }
  void keyDown(KeyID, KeyModifierMask, KeyButton, const std::string &) override
  {
  }
  void keyRepeat(KeyID, KeyModifierMask, int32_t, KeyButton, const std::string &) override
  {
  }
  void keyUp(KeyID, KeyModifierMask, KeyButton) override
  {
  }
  void mouseDown(ButtonID) override
  {
  }
  void mouseUp(ButtonID) override
  {
  }
  void mouseMove(int32_t, int32_t) override
  {
  }
  void mouseRelativeMove(int32_t, int32_t) override
  {
  }
  void mouseWheel(int32_t, int32_t) override
  {
  }
  void screensaver(bool) override
  {
  }
  void resetOptions() override
  {
  }
  void setOptions(const OptionsList &) override
  {
  }
  void sendDragInfo(uint32_t, const char *, size_t) override
  {
  }
  void fileChunkSending(uint8_t, char *, size_t) override
  {
  }
  std::string getSecureInputApp() const override
  {
    return {};
  }
  void secureInputNotification(const std::string &) const override
  {
  }

  int m_enterCount = 0;
  int m_leaveCount = 0;
};

struct ServerFixture
{
  DispatchingEventQueue events;
  deskflow::server::Config config{&events};
  FakePrimaryPlatformComputer *platform = new FakePrimaryPlatformComputer(&events);
  deskflow::Computer computer{platform, &events};
  PrimaryClient primaryClient{"primary", &computer};
  std::unique_ptr<Server> server;
  FakeSecondaryClient *secondary = nullptr;

  ServerFixture()
  {
    config.addComputer("primary");
    config.addComputer("secondary");
    config.connect("primary", Direction::Right, 0.0f, 1.0f, "secondary", 0.0f, 1.0f);
    config.connect("secondary", Direction::Left, 0.0f, 1.0f, "primary", 0.0f, 1.0f);

    server = std::make_unique<Server>(config, &primaryClient, &computer, &events);
    secondary = new FakeSecondaryClient("secondary");
    server->adoptClient(secondary);
  }

  void switchToSecondary()
  {
    Server::SwitchToComputerInfo info("secondary");
    events.dispatchEvent(
        Event(EventTypes::ServerSwitchToComputer, config.getInputFilter(), &info, Event::EventFlags::DontFreeData)
    );
  }
};

} // namespace

void ServerTests::initTestCase()
{
  QVERIFY(m_tempDir.isValid());
  Settings::setSettingsFile(m_tempDir.filePath(QStringLiteral("ServerTests.conf")));
  Settings::setStateFile(m_tempDir.filePath(QStringLiteral("ServerTests-state.conf")));
  m_arch.init();
  m_ipcServer = std::make_unique<deskflow::core::ipc::CoreIpcServer>(nullptr);
}

void ServerTests::cleanupTestCase()
{
  m_ipcServer.reset();
}

void ServerTests::SwitchToComputerInfo_alloc_computer()
{
  auto actual = new Server::SwitchToComputerInfo("test");
  QCOMPARE(actual->m_computer, "test");
  delete actual;
}

void ServerTests::KeyboardBroadcastInfo_alloc_stateAndComputers()
{
  auto info = new Server::KeyboardBroadcastInfo(Server::KeyboardBroadcastInfo::State::kOn, "test");
  QCOMPARE(info->m_state, Server::KeyboardBroadcastInfo::State::kOn);
  QCOMPARE(info->m_computers, "test");
  delete info;
}

void ServerTests::primaryScreenUnlocked_whenOnSecondary_returnsToPrimaryWithoutWarp()
{
  ServerFixture fixture;
  fixture.switchToSecondary();
  QCOMPARE(fixture.secondary->m_enterCount, 1);

  fixture.platform->m_cursorX = 500;
  fixture.platform->m_cursorY = 400;
  fixture.platform->m_warpCount = 0;
  fixture.events.clearSwitchedComputers();

  fixture.events.dispatchEvent(Event(EventTypes::PrimaryComputerScreenUnlocked, fixture.primaryClient.getEventTarget())
  );

  QCOMPARE(fixture.secondary->m_leaveCount, 1);
  QCOMPARE(fixture.platform->m_enterCount, 1);
  QCOMPARE(fixture.platform->m_warpCount, 0);
  QCOMPARE(fixture.events.switchedComputers().size(), size_t{1});
  QCOMPARE(fixture.events.switchedComputers().back(), std::string("primary"));
}

void ServerTests::primaryScreenUnlocked_cursorInJumpZone_clampsInsideSafeArea()
{
  ServerFixture fixture;
  fixture.switchToSecondary();

  fixture.platform->m_cursorX = 1919;
  fixture.platform->m_cursorY = 0;
  fixture.platform->m_warpCount = 0;
  fixture.events.clearSwitchedComputers();

  fixture.events.dispatchEvent(Event(EventTypes::PrimaryComputerScreenUnlocked, fixture.primaryClient.getEventTarget())
  );

  QCOMPARE(fixture.platform->m_enterCount, 1);
  QCOMPARE(fixture.platform->m_warpCount, 1);
  QCOMPARE(fixture.platform->m_cursorX, 1918);
  QCOMPARE(fixture.platform->m_cursorY, 1);
  QCOMPARE(fixture.events.switchedComputers().size(), size_t{1});
  QCOMPARE(fixture.events.switchedComputers().back(), std::string("primary"));
}

void ServerTests::primaryScreenUnlocked_whenAlreadyOnPrimary_isNoOp()
{
  ServerFixture fixture;
  fixture.platform->m_warpCount = 0;
  fixture.events.clearSwitchedComputers();

  fixture.events.dispatchEvent(Event(EventTypes::PrimaryComputerScreenUnlocked, fixture.primaryClient.getEventTarget())
  );

  QCOMPARE(fixture.platform->m_enterCount, 0);
  QCOMPARE(fixture.platform->m_warpCount, 0);
  QVERIFY(fixture.events.switchedComputers().empty());
}

void ServerTests::primaryScreenUnlocked_whenCursorLockedToSecondary_stillReturnsToPrimary()
{
  ServerFixture fixture;
  fixture.switchToSecondary();

  Server::LockCursorToComputerInfo lockInfo(Server::LockCursorToComputerInfo::kOn);
  fixture.events.dispatchEvent(Event(
      EventTypes::ServerLockCursorToComputer, fixture.config.getInputFilter(), &lockInfo,
      Event::EventFlags::DontFreeData
  ));
  fixture.events.clearSwitchedComputers();

  fixture.events.dispatchEvent(Event(EventTypes::PrimaryComputerScreenUnlocked, fixture.primaryClient.getEventTarget())
  );

  QCOMPARE(fixture.secondary->m_leaveCount, 1);
  QCOMPARE(fixture.platform->m_enterCount, 1);
  QCOMPARE(fixture.events.switchedComputers().size(), size_t{1});
  QCOMPARE(fixture.events.switchedComputers().back(), std::string("primary"));
}

void ServerTests::primaryScreenUnlocked_clearsSavedScreensaverTarget()
{
  ServerFixture fixture;
  fixture.switchToSecondary();

  fixture.events.dispatchEvent(Event(EventTypes::PrimaryScreenSaverActivated, fixture.primaryClient.getEventTarget()));
  QCOMPARE(fixture.platform->m_enterCount, 1);

  fixture.events.dispatchEvent(Event(EventTypes::PrimaryComputerScreenUnlocked, fixture.primaryClient.getEventTarget())
  );
  fixture.events.clearSwitchedComputers();

  fixture.events.dispatchEvent(Event(EventTypes::PrimaryScreenSaverDeactivated, fixture.primaryClient.getEventTarget())
  );

  QCOMPARE(fixture.secondary->m_enterCount, 1);
  QVERIFY(fixture.events.switchedComputers().empty());
}

void ServerTests::switchToSecondary_whenPrimaryCannotLeave_staysOnPrimary()
{
  ServerFixture fixture;
  fixture.platform->m_canLeave = false;
  fixture.events.clearSwitchedComputers();

  fixture.switchToSecondary();

  QCOMPARE(fixture.platform->m_leaveCount, 0);
  QCOMPARE(fixture.secondary->m_enterCount, 0);
  QVERIFY(fixture.events.switchedComputers().empty());
}

QTEST_MAIN(ServerTests)
