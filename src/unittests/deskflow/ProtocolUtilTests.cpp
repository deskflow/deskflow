/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "ProtocolUtilTests.h"

#include "deskflow/ProtocolUtil.h"
#include "io/IStream.h"

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace {

class MemoryStream final : public deskflow::IStream
{
public:
  void close() override
  {
    m_data.clear();
    m_readPos = 0;
  }

  uint32_t read(void *buffer, uint32_t n) override
  {
    const size_t avail = m_data.size() - m_readPos;
    const uint32_t toRead = static_cast<uint32_t>(std::min<size_t>(n, avail));
    if (toRead > 0 && buffer != nullptr) {
      std::memcpy(buffer, m_data.data() + m_readPos, toRead);
    }
    m_readPos += toRead;
    return toRead;
  }

  void write(const void *buffer, uint32_t n) override
  {
    ++m_writeCalls;
    const auto *bytes = static_cast<const uint8_t *>(buffer);
    m_data.insert(m_data.end(), bytes, bytes + n);
  }

  void flush() override {}
  void shutdownInput() override {}
  void shutdownOutput() override {}
  void *getEventTarget() const override
  {
    return nullptr;
  }
  bool isReady() const override
  {
    return m_readPos < m_data.size();
  }
  uint32_t getSize() const override
  {
    return static_cast<uint32_t>(m_data.size() - m_readPos);
  }

  const std::vector<uint8_t> &bytes() const
  {
    return m_data;
  }

  uint32_t writeCalls() const
  {
    return m_writeCalls;
  }

private:
  std::vector<uint8_t> m_data;
  size_t m_readPos = 0;
  uint32_t m_writeCalls = 0;
};

} // namespace

void ProtocolUtilTests::initTestCase()
{
  m_log.setFilter(LogLevel::Level::Info);
}

void ProtocolUtilTests::emptyFormatWritesNothing()
{
  MemoryStream stream;
  ProtocolUtil::writef(&stream, "");
  QCOMPARE(stream.writeCalls(), 0U);
  QVERIFY(stream.bytes().empty());
}

void ProtocolUtilTests::writeAndReadIntegers()
{
  MemoryStream stream;
  const uint8_t u8 = 0xAB;
  const uint16_t u16 = 0x1234;
  const uint32_t u32 = 0xDEADBEEF;

  ProtocolUtil::writef(&stream, "TEST%1i%2i%4i", u8, u16, u32);
  QCOMPARE(stream.writeCalls(), 1U);

  const std::vector<uint8_t> expected = {'T', 'E', 'S', 'T', 0xAB, 0x12, 0x34, 0xDE, 0xAD, 0xBE, 0xEF};
  QCOMPARE(stream.bytes(), expected);

  uint8_t out8 = 0;
  uint16_t out16 = 0;
  uint32_t out32 = 0;
  QVERIFY(ProtocolUtil::readf(&stream, "TEST%1i%2i%4i", &out8, &out16, &out32));
  QCOMPARE(out8, u8);
  QCOMPARE(out16, u16);
  QCOMPARE(out32, u32);
  QCOMPARE(stream.getSize(), 0U);
}

void ProtocolUtilTests::writeAndReadLiteralPercent()
{
  MemoryStream stream;
  ProtocolUtil::writef(&stream, "A%%B%1i", static_cast<uint8_t>(42));

  const std::vector<uint8_t> expected = {'A', '%', 'B', 42};
  QCOMPARE(stream.bytes(), expected);

  uint8_t out = 0;
  QVERIFY(ProtocolUtil::readf(&stream, "A%1iB%1i", &out, &out));
  QCOMPARE(out, static_cast<uint8_t>(42));
}

void ProtocolUtilTests::writeAndReadIntegerVectors()
{
  MemoryStream stream;
  const std::vector<uint8_t> v1 = {0x01, 0x02, 0xFF};
  const std::vector<uint16_t> v2 = {0x0102, 0xABCD};
  const std::vector<uint32_t> v4 = {0x11223344, 0x55667788};
  const std::vector<uint8_t> vEmpty;

  ProtocolUtil::writef(&stream, "V%1I%2I%4I%1I", &v1, &v2, &v4, &vEmpty);
  QCOMPARE(stream.writeCalls(), 1U);

  std::vector<uint8_t> out1;
  std::vector<uint16_t> out2;
  std::vector<uint32_t> out4;
  std::vector<uint8_t> outEmpty;
  QVERIFY(ProtocolUtil::readf(&stream, "V%1I%2I%4I%1I", &out1, &out2, &out4, &outEmpty));
  QCOMPARE(out1, v1);
  QCOMPARE(out2, v2);
  QCOMPARE(out4, v4);
  QCOMPARE(outEmpty, vEmpty);
  QCOMPARE(stream.getSize(), 0U);
}

void ProtocolUtilTests::writeAndReadStringsAndRawBytes()
{
  MemoryStream stream;
  const std::string text = "hello deskflow";
  const std::string empty;
  const std::string *nullStr = nullptr;
  const uint8_t rawBytes[] = {0x10, 0x20, 0x30, 0x40};

  ProtocolUtil::writef(&stream, "S%s%s%s%S%2i", &text, &empty, nullStr, static_cast<uint32_t>(sizeof(rawBytes)),
                       rawBytes, static_cast<uint16_t>(0x7788));
  QCOMPARE(stream.writeCalls(), 1U);

  std::string outText;
  std::string outEmpty;
  std::string outNull;
  std::string outRaw;
  uint16_t trailer = 0;
  QVERIFY(ProtocolUtil::readf(&stream, "S%s%s%s%s%2i", &outText, &outEmpty, &outNull, &outRaw, &trailer));
  QCOMPARE(outText, text);
  QCOMPARE(outEmpty, empty);
  QVERIFY(outNull.empty());
  QCOMPARE(outRaw.size(), sizeof(rawBytes));
  QCOMPARE(std::memcmp(outRaw.data(), rawBytes, sizeof(rawBytes)), 0);
  QCOMPARE(trailer, static_cast<uint16_t>(0x7788));
  QCOMPARE(stream.getSize(), 0U);
}

void ProtocolUtilTests::writeStackAndHeapBoundaryPayloads()
{
  // Prefix "P" (1B) + length prefix (4B) = 5B overhead.
  // Test exact 256B stack boundary (251B payload), 257B first heap size (252B payload),
  // and 64KiB large clipboard-sized payload.
  const std::vector<size_t> payloadSizes = {251, 252, 65536};
  for (const size_t payloadSize : payloadSizes) {
    std::string payload(payloadSize, '\0');
    for (size_t i = 0; i < payloadSize; ++i) {
      payload[i] = static_cast<char>((i * 131 + 17) & 0xFF);
    }

    MemoryStream stream;
    ProtocolUtil::writef(&stream, "P%s", &payload);
    QCOMPARE(stream.writeCalls(), 1U);
    QCOMPARE(stream.bytes().size(), payloadSize + 5);

    std::string outPayload;
    QVERIFY(ProtocolUtil::readf(&stream, "P%s", &outPayload));
    QCOMPARE(outPayload, payload);
    QCOMPARE(stream.getSize(), 0U);
  }
}

QTEST_MAIN(ProtocolUtilTests)
