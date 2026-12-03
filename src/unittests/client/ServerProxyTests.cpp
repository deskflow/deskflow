/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "ServerProxyTests.h"

#include "base/Event.h"
#include "base/IEventQueue.h"
#include "client/Client.h"
#include "client/ServerProxy.h"
#include "deskflow/AppUtil.h"
#include "deskflow/ProtocolTypes.h"
#include "io/IStream.h"

#include <QTest>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <deque>
#include <functional>
#include <map>
#include <string>
#include <vector>

namespace {

class TestAppUtil : public AppUtil
{
public:
  int run() override
  {
    return 0;
  }

  std::vector<std::string> getKeyboardLayoutList() override
  {
    return {"en"};
  }

  std::string getCurrentLanguageCode() override
  {
    return "en";
  }
};

class FakeStream : public deskflow::IStream
{
public:
  void push(const std::string &bytes)
  {
    m_chunks.push_back(bytes);
  }

  void close() override
  {
    m_chunks.clear();
    m_inputShutdown = true;
  }

  uint32_t read(void *buffer, uint32_t size) override
  {
    if (m_inputShutdown || m_chunks.empty() || size == 0) {
      return 0;
    }

    auto &front = m_chunks.front();
    const size_t bytesToRead = std::min(static_cast<size_t>(size), front.size());
    if (buffer != nullptr) {
      std::memcpy(buffer, front.data(), bytesToRead);
    }

    front.erase(0, bytesToRead);
    if (front.empty()) {
      m_chunks.pop_front();
    }
    return static_cast<uint32_t>(bytesToRead);
  }

  void write(const void *, uint32_t) override
  {
  }

  void flush() override
  {
  }

  void shutdownInput() override
  {
    close();
  }

  void shutdownOutput() override
  {
  }

  void *getEventTarget() const override
  {
    return const_cast<FakeStream *>(this);
  }

  bool isReady() const override
  {
    return !m_inputShutdown && !m_chunks.empty();
  }

  uint32_t getSize() const override
  {
    size_t total = 0;
    for (const auto &chunk : m_chunks) {
      total += chunk.size();
    }
    return static_cast<uint32_t>(std::min<size_t>(total, UINT32_MAX));
  }

private:
  std::deque<std::string> m_chunks;
  bool m_inputShutdown = false;
};

class RecordingEventQueue : public IEventQueue
{
public:
  ~RecordingEventQueue() override
  {
    for (const auto &event : m_addedEvents) {
      Event::deleteData(event);
    }
  }

  int loop() override
  {
    return 0;
  }

  void adoptBuffer(IEventQueueBuffer *) override
  {
  }

  bool getEvent(Event &, double = -1.0) override
  {
    return false;
  }

  bool dispatchEvent(const Event &event) override
  {
    const auto handler = m_handlers.find(HandlerKey{event.getType(), event.getTarget()});
    if (handler == m_handlers.end()) {
      return false;
    }

    const auto callback = handler->second;
    callback(event);
    return true;
  }

  void addEvent(Event &&event) override
  {
    m_addedEvents.emplace_back(std::move(event));
  }

  EventQueueTimer *newTimer(double, void *) override
  {
    return timer();
  }

  EventQueueTimer *newOneShotTimer(double, void *) override
  {
    return timer();
  }

  void deleteTimer(EventQueueTimer *) override
  {
  }

  void addHandler(EventTypes type, void *target, const EventHandler &handler) override
  {
    m_handlers[HandlerKey{type, target}] = handler;
  }

  void removeHandler(EventTypes type, void *target) override
  {
    m_handlers.erase(HandlerKey{type, target});
  }

  void removeHandlers(void *target) override
  {
    for (auto it = m_handlers.begin(); it != m_handlers.end();) {
      if (it->first.target == target) {
        it = m_handlers.erase(it);
      } else {
        ++it;
      }
    }
  }

  void waitForReady() const override
  {
  }

  void *getSystemTarget() override
  {
    return this;
  }

  EventQueueTimer *timer()
  {
    return reinterpret_cast<EventQueueTimer *>(&m_timerStorage);
  }

  const std::vector<Event> &addedEvents() const
  {
    return m_addedEvents;
  }

private:
  struct HandlerKey
  {
    EventTypes type;
    void *target;

    bool operator<(const HandlerKey &other) const
    {
      if (type != other.type) {
        return static_cast<uint32_t>(type) < static_cast<uint32_t>(other.type);
      }
      return std::less<void *>{}(target, other.target);
    }
  };

  int m_timerStorage = 0;
  std::map<HandlerKey, EventHandler> m_handlers;
  std::vector<Event> m_addedEvents;
};

class TestServerProxy : public ServerProxy
{
public:
  using ServerProxy::ServerProxy;

  bool parseHandshakeMessageReturnsDisconnect(const uint8_t *code)
  {
    return parseHandshakeMessage(code) == ConnectionResult::Disconnect;
  }

  std::size_t parsedMessageCount() const
  {
    return m_parsedMessages;
  }

protected:
  ConnectionResult parseHandshakeMessage(const uint8_t *code) override
  {
    ++m_parsedMessages;
    return ServerProxy::parseHandshakeMessage(code);
  }

private:
  std::size_t m_parsedMessages = 0;
};

Client *undereferenceableClient()
{
  // These paths must queue cleanup without calling through to Client.
  return reinterpret_cast<Client *>(0x1);
}

TestAppUtil &testAppUtil()
{
  static TestAppUtil util;
  return util;
}

const Client::DisconnectRequest *disconnectRequest(const RecordingEventQueue &events)
{
  if (events.addedEvents().size() != 1) {
    return nullptr;
  }
  return static_cast<const Client::DisconnectRequest *>(events.addedEvents().front().getDataObject());
}

} // namespace

void ServerProxyTests::initTestCase()
{
  (void)testAppUtil();
  m_log.setFilter(LogLevel::Level::Debug);
}

void ServerProxyTests::handleKeepAliveAlarm_timeout_queuesDisconnectRequest()
{
  RecordingEventQueue events;
  FakeStream stream;
  ServerProxy proxy(undereferenceableClient(), &stream, &events);

  QVERIFY(events.dispatchEvent(Event(EventTypes::Timer, events.timer())));

  QCOMPARE(events.addedEvents().size(), static_cast<size_t>(1));
  const auto &event = events.addedEvents().front();
  QVERIFY(event.getType() == EventTypes::ClientDisconnectRequested);
  QCOMPARE(event.getTarget(), stream.getEventTarget());

  const auto *request = disconnectRequest(events);
  QVERIFY(request != nullptr);
  QVERIFY(request->kind() == Client::DisconnectRequest::Kind::Disconnect);
  QCOMPARE(QString::fromUtf8(request->message()), QStringLiteral("server is not responding"));
}

void ServerProxyTests::handleData_incompleteMessage_queuesDisconnectRequest()
{
  RecordingEventQueue events;
  FakeStream stream;
  stream.push("DF");
  ServerProxy proxy(undereferenceableClient(), &stream, &events);

  QVERIFY(events.dispatchEvent(Event(EventTypes::StreamInputReady, stream.getEventTarget())));

  QCOMPARE(events.addedEvents().size(), static_cast<size_t>(1));
  const auto &event = events.addedEvents().front();
  QVERIFY(event.getType() == EventTypes::ClientDisconnectRequested);
  QCOMPARE(event.getTarget(), stream.getEventTarget());

  const auto *request = disconnectRequest(events);
  QVERIFY(request != nullptr);
  QVERIFY(request->kind() == Client::DisconnectRequest::Kind::Disconnect);
  QCOMPARE(QString::fromUtf8(request->message()), QStringLiteral("incomplete message from server"));
}

void ServerProxyTests::handleData_bufferedBurst_yieldsBeforeDraining()
{
  RecordingEventQueue events;
  FakeStream stream;
  // No-op messages isolate receive scheduling without invoking platform input APIs.
  for (int i = 0; i < 1024; ++i) {
    stream.push(kMsgCNoop);
  }
  const auto initialSize = stream.getSize();
  ServerProxy proxy(undereferenceableClient(), &stream, &events);

  QVERIFY(events.dispatchEvent(Event(EventTypes::StreamInputReady, stream.getEventTarget())));

  QVERIFY(stream.getSize() < initialSize);
  QVERIFY2(stream.isReady(), "A buffered burst must yield before it is fully drained.");
  QCOMPARE(events.addedEvents().size(), static_cast<size_t>(1));
  const auto &continuation = events.addedEvents().front();
  QVERIFY(continuation.getType() == EventTypes::StreamInputReady);
  QCOMPARE(continuation.getTarget(), stream.getEventTarget());
}

void ServerProxyTests::handleData_smallBatch_drainsWithoutRescheduling_data()
{
  QTest::addColumn<int>("messageCount");
  QTest::newRow("small-batch") << 2;
  QTest::newRow("batch-boundary") << 64;
}

void ServerProxyTests::handleData_smallBatch_drainsWithoutRescheduling()
{
  QFETCH(int, messageCount);
  RecordingEventQueue events;
  FakeStream stream;
  for (int i = 0; i < messageCount; ++i) {
    stream.push(kMsgCNoop);
  }
  ServerProxy proxy(undereferenceableClient(), &stream, &events);

  QVERIFY(events.dispatchEvent(Event(EventTypes::StreamInputReady, stream.getEventTarget())));

  QVERIFY(!stream.isReady());
  QCOMPARE(stream.getSize(), static_cast<uint32_t>(0));
  QVERIFY(events.addedEvents().empty());
}

void ServerProxyTests::handleData_continuations_preserveAllMessages()
{
  RecordingEventQueue events;
  FakeStream stream;
  constexpr std::size_t messageCount = 1024;
  for (std::size_t i = 0; i < messageCount; ++i) {
    stream.push(kMsgCNoop);
  }
  TestServerProxy proxy(undereferenceableClient(), &stream, &events);

  QVERIFY(events.dispatchEvent(Event(EventTypes::StreamInputReady, stream.getEventTarget())));

  std::size_t dispatched = 0;
  while (dispatched < events.addedEvents().size()) {
    QVERIFY(dispatched < messageCount);
    const auto &queued = events.addedEvents()[dispatched];
    QVERIFY(queued.getType() == EventTypes::StreamInputReady);
    // Copy metadata before dispatch, which may append to and reallocate the recorded queue.
    Event continuation(queued.getType(), queued.getTarget());
    ++dispatched;
    QVERIFY(events.dispatchEvent(continuation));
  }

  QVERIFY(dispatched > 0);
  QVERIFY(!stream.isReady());
  QCOMPARE(proxy.parsedMessageCount(), messageCount);
}

void ServerProxyTests::handleData_continuationWithIncompleteMessage_queuesDisconnectRequest()
{
  RecordingEventQueue events;
  FakeStream stream;
  for (int i = 0; i < 1024; ++i) {
    stream.push(kMsgCNoop);
  }
  stream.push("DF");
  ServerProxy proxy(undereferenceableClient(), &stream, &events);

  QVERIFY(events.dispatchEvent(Event(EventTypes::StreamInputReady, stream.getEventTarget())));

  std::size_t dispatched = 0;
  while (dispatched < events.addedEvents().size()) {
    const auto &queued = events.addedEvents()[dispatched];
    if (queued.getType() == EventTypes::ClientDisconnectRequested) {
      break;
    }
    QVERIFY(dispatched < static_cast<std::size_t>(1024));
    QVERIFY(queued.getType() == EventTypes::StreamInputReady);
    Event continuation(queued.getType(), queued.getTarget());
    ++dispatched;
    QVERIFY(events.dispatchEvent(continuation));
  }

  QVERIFY(dispatched > 0);
  QCOMPARE(events.addedEvents().size(), dispatched + 1);
  const auto &disconnect = events.addedEvents().back();
  QVERIFY(disconnect.getType() == EventTypes::ClientDisconnectRequested);
  QCOMPARE(disconnect.getTarget(), stream.getEventTarget());
  const auto *request = static_cast<const Client::DisconnectRequest *>(disconnect.getDataObject());
  QVERIFY(request != nullptr);
  QVERIFY(request->kind() == Client::DisconnectRequest::Kind::Disconnect);
  QCOMPARE(QString::fromUtf8(request->message()), QStringLiteral("incomplete message from server"));
}

void ServerProxyTests::handleData_continuationWithClose_stopsRescheduling()
{
  RecordingEventQueue events;
  FakeStream stream;
  for (int i = 0; i < 64; ++i) {
    stream.push(kMsgCNoop);
  }
  stream.push(kMsgCClose);
  stream.push(kMsgCNoop);
  ServerProxy proxy(undereferenceableClient(), &stream, &events);

  QVERIFY(events.dispatchEvent(Event(EventTypes::StreamInputReady, stream.getEventTarget())));
  QCOMPARE(events.addedEvents().size(), static_cast<std::size_t>(1));
  const auto &queued = events.addedEvents().front();
  QVERIFY(queued.getType() == EventTypes::StreamInputReady);
  Event continuation(queued.getType(), queued.getTarget());
  QVERIFY(events.dispatchEvent(continuation));

  // A close must leave trailing data untouched and queue cleanup rather than another read.
  QCOMPARE(stream.getSize(), static_cast<uint32_t>(4));
  QCOMPARE(events.addedEvents().size(), static_cast<std::size_t>(2));
  const auto &disconnect = events.addedEvents().back();
  QVERIFY(disconnect.getType() == EventTypes::ClientDisconnectRequested);
  const auto *request = static_cast<const Client::DisconnectRequest *>(disconnect.getDataObject());
  QVERIFY(request != nullptr);
  QVERIFY(request->kind() == Client::DisconnectRequest::Kind::Disconnect);
  QVERIFY(request->message() == nullptr);
}

void ServerProxyTests::parseHandshakeMessage_protocolError_queuesRefusalRequest()
{
  RecordingEventQueue events;
  FakeStream stream;
  TestServerProxy proxy(undereferenceableClient(), &stream, &events);

  QVERIFY(proxy.parseHandshakeMessageReturnsDisconnect(reinterpret_cast<const uint8_t *>(kMsgEBad)));
  QCOMPARE(events.addedEvents().size(), static_cast<size_t>(1));
  const auto *request = disconnectRequest(events);
  QVERIFY(request != nullptr);
  QVERIFY(request->kind() == Client::DisconnectRequest::Kind::Refuse);
  QVERIFY(request->refusalReason() == deskflow::core::ConnectionRefusal::ProtocolError);
  QCOMPARE(QString::fromUtf8(request->message()), QStringLiteral("server reported a protocol error"));
}

QTEST_MAIN(ServerProxyTests)
