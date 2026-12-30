/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "PacketStreamFilterTests.h"

#include "base/Event.h"
#include "base/EventQueue.h"
#include "deskflow/PacketStreamFilter.h"
#include "io/IStream.h"
#include "net/NetworkAddress.h"
#include "net/SocketMultiplexer.h"
#include "net/TCPListenSocket.h"
#include "net/TCPSocket.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <thread>
#include <vector>

namespace {

class RecordingStream final : public deskflow::IStream
{
public:
  void close() override {}

  uint32_t read(void *buffer, uint32_t n) override
  {
    const size_t avail = m_bytes.size() - m_readPos;
    const uint32_t toRead = static_cast<uint32_t>(std::min<size_t>(n, avail));
    if (toRead > 0 && buffer != nullptr) {
      std::memcpy(buffer, m_bytes.data() + m_readPos, toRead);
    }
    m_readPos += toRead;
    return toRead;
  }

  void write(const void *buffer, uint32_t n) override
  {
    m_writeSizes.push_back(n);
    const auto *data = static_cast<const uint8_t *>(buffer);
    m_bytes.insert(m_bytes.end(), data, data + n);
  }

  void flush() override {}
  void shutdownInput() override {}
  void shutdownOutput() override {}
  void *getEventTarget() const override
  {
    return const_cast<RecordingStream *>(this);
  }
  bool isReady() const override
  {
    return m_readPos < m_bytes.size();
  }
  uint32_t getSize() const override
  {
    return static_cast<uint32_t>(m_bytes.size() - m_readPos);
  }

  const std::vector<uint32_t> &writeSizes() const
  {
    return m_writeSizes;
  }

  const std::vector<uint8_t> &bytes() const
  {
    return m_bytes;
  }

private:
  std::vector<uint32_t> m_writeSizes;
  std::vector<uint8_t> m_bytes;
  size_t m_readPos = 0;
};

} // namespace

void PacketStreamFilterTests::initTestCase()
{
  m_arch.init();
  m_log.setFilter(LogLevel::Level::Info);
}

void PacketStreamFilterTests::smallPayloadWritesSingleFrame()
{
  EventQueue events;
  RecordingStream stream;
  PacketStreamFilter filter(&events, &stream, false);

  const uint8_t payload[8] = {'D', 'M', 'M', 'V', 0x01, 0x20, 0x02, 0x40};
  filter.write(payload, sizeof(payload));

  QCOMPARE(stream.writeSizes().size(), static_cast<size_t>(1));
  QCOMPARE(stream.writeSizes()[0], 12U);

  const std::vector<uint8_t> expected = {0x00, 0x00, 0x00, 0x08, 'D', 'M', 'M', 'V', 0x01, 0x20, 0x02, 0x40};
  QCOMPARE(stream.bytes(), expected);
}

void PacketStreamFilterTests::inlineBoundaryWritesSingleFrame()
{
  EventQueue events;
  RecordingStream stream;
  PacketStreamFilter filter(&events, &stream, false);

  std::vector<uint8_t> payload(1024);
  for (size_t i = 0; i < payload.size(); ++i) {
    payload[i] = static_cast<uint8_t>(i & 0xff);
  }

  filter.write(payload.data(), static_cast<uint32_t>(payload.size()));

  QCOMPARE(stream.writeSizes().size(), static_cast<size_t>(1));
  QCOMPARE(stream.writeSizes()[0], 1028U);
  QCOMPARE(stream.bytes()[0], static_cast<uint8_t>(0x00));
  QCOMPARE(stream.bytes()[1], static_cast<uint8_t>(0x00));
  QCOMPARE(stream.bytes()[2], static_cast<uint8_t>(0x04));
  QCOMPARE(stream.bytes()[3], static_cast<uint8_t>(0x00));
  QCOMPARE(std::memcmp(stream.bytes().data() + 4, payload.data(), payload.size()), 0);
}

void PacketStreamFilterTests::largePayloadFallsBackAndRoundTrips()
{
  EventQueue events;
  RecordingStream stream;
  PacketStreamFilter filter(&events, &stream, false);

  std::vector<uint8_t> payload(2048);
  for (size_t i = 0; i < payload.size(); ++i) {
    payload[i] = static_cast<uint8_t>((i * 37 + 11) & 0xff);
  }

  filter.write(payload.data(), static_cast<uint32_t>(payload.size()));

  QCOMPARE(stream.writeSizes().size(), static_cast<size_t>(2));
  QCOMPARE(stream.writeSizes()[0], 4U);
  QCOMPARE(stream.writeSizes()[1], 2048U);
  QCOMPARE(stream.bytes().size(), static_cast<size_t>(2052));
  QCOMPARE(std::memcmp(stream.bytes().data() + 4, payload.data(), payload.size()), 0);
}

void PacketStreamFilterTests::loopbackTcpDirectAndLargeBackpressureWrites()
{
  EventQueue events;
  SocketMultiplexer mux;

  NetworkAddress addr("127.0.0.1", 0);
  addr.resolve();

  // Bind to an available localhost port in the dynamic range.
  TCPListenSocket listenSocket(&events, &mux, IArchNetwork::AddressFamily::INet);
  uint16_t boundPort = 0;
  for (uint16_t port = 41200; port < 41250; ++port) {
    try {
      NetworkAddress candidate("127.0.0.1", port);
      candidate.resolve();
      listenSocket.bind(candidate);
      boundPort = port;
      addr = candidate;
      break;
    } catch (...) {
      continue;
    }
  }
  QVERIFY(boundPort != 0);

  std::atomic<IDataSocket *> serverSock{nullptr};
  std::atomic<bool> clientConnected{false};
  events.addHandler(EventTypes::ListenSocketConnecting, listenSocket.getEventTarget(), [&](const Event &) {
    if (auto accepted = listenSocket.accept(); accepted != nullptr) {
      serverSock.store(accepted.release(), std::memory_order_release);
    }
  });

  TCPSocket clientSocket(&events, &mux, IArchNetwork::AddressFamily::INet);
  events.addHandler(EventTypes::DataSocketConnected, clientSocket.getEventTarget(), [&](const Event &) {
    clientConnected.store(true, std::memory_order_release);
  });

  std::thread loopThread([&]() { events.loop(); });
  events.waitForReady();

  clientSocket.connect(addr);
  const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
  while ((serverSock.load(std::memory_order_acquire) == nullptr || !clientConnected.load(std::memory_order_acquire)) &&
         std::chrono::steady_clock::now() < deadline) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  QVERIFY(serverSock.load(std::memory_order_acquire) != nullptr);
  QVERIFY(clientConnected.load(std::memory_order_acquire));

  IDataSocket *srv = serverSock.load(std::memory_order_acquire);
  auto *serverFilter = new PacketStreamFilter(&events, srv, false);
  auto *clientFilter = new PacketStreamFilter(&events, &clientSocket, false);

  std::vector<std::vector<uint8_t>> received;
  std::atomic<size_t> receivedCount{0};
  events.addHandler(EventTypes::StreamInputReady, clientFilter->getEventTarget(), [&](const Event &) {
    while (clientFilter->isReady()) {
      const uint32_t sz = clientFilter->getSize();
      std::vector<uint8_t> pkt(sz);
      clientFilter->read(pkt.data(), sz);
      received.push_back(std::move(pkt));
      receivedCount.fetch_add(1, std::memory_order_release);
    }
  });

  // Send 64 small direct-write packets followed by one large 256 KiB payload (exercises backpressure fallback).
  std::vector<std::vector<uint8_t>> expected;
  for (int i = 0; i < 64; ++i) {
    std::vector<uint8_t> msg = {'D', 'M', 'M', 'V', 0, static_cast<uint8_t>(i), 0, static_cast<uint8_t>(i * 2)};
    serverFilter->write(msg.data(), static_cast<uint32_t>(msg.size()));
    expected.push_back(std::move(msg));
  }

  std::vector<uint8_t> bigPayload(256 * 1024);
  for (size_t i = 0; i < bigPayload.size(); ++i) {
    bigPayload[i] = static_cast<uint8_t>((i * 131 + 7) & 0xff);
  }
  serverFilter->write(bigPayload.data(), static_cast<uint32_t>(bigPayload.size()));
  expected.push_back(bigPayload);

  const auto rxDeadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
  while (receivedCount.load(std::memory_order_acquire) < expected.size() &&
         std::chrono::steady_clock::now() < rxDeadline) {
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }

  events.removeHandlers(clientFilter->getEventTarget());
  events.addEvent(Event(EventTypes::Quit));
  loopThread.join();

  delete serverFilter;
  delete clientFilter;
  delete srv;
  clientSocket.close();
  listenSocket.close();

  QCOMPARE(received.size(), expected.size());
  for (size_t i = 0; i < expected.size(); ++i) {
    QCOMPARE(received[i], expected[i]);
  }
}

QTEST_MAIN(PacketStreamFilterTests)
