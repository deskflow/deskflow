/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-FileCopyrightText: (C) 2012 - 2016 Synergy App Ltd
 * SPDX-FileCopyrightText: (C) 2002 Chris Schoeneman
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "deskflow/ProtocolUtil.h"
#include "base/Log.h"
#include "deskflow/DeskflowException.h"
#include "deskflow/ProtocolTypes.h"
#include "io/IStream.h"
#include <array>
#include <cstring>
#include <memory>
#include <vector>

//
// ProtocolUtil
//

namespace {

constexpr uint32_t kStackWriteBufferSize = 256;

uint8_t *writeInt(uint32_t value, uint32_t length, uint8_t *out)
{
  switch (length) {
  case 1:
    *out++ = static_cast<uint8_t>(value & 0xffU);
    break;
  case 4:
    *out++ = static_cast<uint8_t>((value >> 24U) & 0xffU);
    *out++ = static_cast<uint8_t>((value >> 16U) & 0xffU);
    *out++ = static_cast<uint8_t>((value >> 8U) & 0xffU);
    *out++ = static_cast<uint8_t>(value & 0xffU);
    break;
  case 2:
    *out++ = static_cast<uint8_t>((value >> 8U) & 0xffU);
    *out++ = static_cast<uint8_t>(value & 0xffU);
    break;
  default:
    assert(0 && "invalid integer format length");
    break;
  }
  return out;
}

template <typename T> uint8_t *writeVectorInt(const std::vector<T> *vectorData, uint8_t *out)
{
  if (vectorData) {
    const std::vector<T> &vector = *vectorData;
    out = writeInt(static_cast<uint32_t>(vector.size()), sizeof(uint32_t), out);
    if constexpr (sizeof(T) == 1) {
      if (!vector.empty()) {
        std::memcpy(out, vector.data(), vector.size());
        out += vector.size();
      }
    } else {
      for (const T value : vector) {
        out = writeInt(value, sizeof(T), out);
      }
    }
  }
  return out;
}

uint8_t *writeString(const std::string *stringData, uint8_t *out)
{
  const uint32_t len = (stringData != nullptr) ? static_cast<uint32_t>(stringData->size()) : 0;
  out = writeInt(len, sizeof(len), out);
  if (len != 0) {
    std::memcpy(out, stringData->data(), len);
    out += len;
  }
  return out;
}

} // namespace

void ProtocolUtil::writef(deskflow::IStream *stream, const char *fmt, ...)
{
  assert(stream != nullptr);
  assert(fmt != nullptr);
  LOG_VERBOSE("writef(%s)", fmt);

  va_list args;
  va_start(args, fmt);
  auto size = getLength(fmt, args);
  va_end(args);
  va_start(args, fmt);
  vwritef(stream, fmt, size, args);
  va_end(args);
}

bool ProtocolUtil::readf(deskflow::IStream *stream, const char *fmt, ...)
{
  bool result = false;

  if (stream && fmt) {
    LOG_VERBOSE("readf(%s)", fmt);
    va_list args;
    va_start(args, fmt);
    try {
      vreadf(stream, fmt, args);
      result = true;
    } catch (IOException &) {
      result = false;
    } catch (const std::bad_alloc &) {
      result = false;
    }
    va_end(args);
  }

  return result;
}

void ProtocolUtil::vwritef(deskflow::IStream *stream, const char *fmt, uint32_t size, va_list args)
{
  assert(stream != nullptr);
  assert(fmt != nullptr);

  // done if nothing to write
  if (size == 0) {
    return;
  }

  // Use a stack buffer for typical small control/input messages (mouse, keys,
  // wheel, keepalive) to avoid per-packet heap allocations; allocate once with
  // exact size for larger payloads such as clipboard chunks.
  std::array<uint8_t, kStackWriteBufferSize> stackBuffer;
  std::unique_ptr<uint8_t[]> heapBuffer;
  uint8_t *buffer = stackBuffer.data();
  if (size > stackBuffer.size()) {
    heapBuffer = std::unique_ptr<uint8_t[]>(new uint8_t[size]);
    buffer = heapBuffer.get();
  }

  writef(buffer, size, fmt, args);

  try {
    // write buffer
    stream->write(buffer, size);
    LOG_VERBOSE("wrote %d bytes", size);
  } catch (const BaseException &exception) {
    LOG_VERBOSE("exception <%s> during wrote %d bytes into stream", exception.what(), size);
    throw;
  }
}

void ProtocolUtil::vreadf(deskflow::IStream *stream, const char *fmt, va_list args)
{
  assert(stream != nullptr);
  assert(fmt != nullptr);

  // begin scanning
  while (*fmt) {
    if (*fmt == '%') {
      // format specifier.  determine argument size.
      ++fmt;
      auto len = eatLength(&fmt);
      switch (*fmt) {
      case 'i': {
        void *destination = va_arg(args, void *);
        switch (len) {
        case 1:
          // 1 byte integer
          *static_cast<uint8_t *>(destination) = read1ByteInt(stream);
          break;
        case 2:
          // 2 byte integer
          *static_cast<uint16_t *>(destination) = read2BytesInt(stream);
          break;
        case 4:
          // 4 byte integer
          *static_cast<uint32_t *>(destination) = read4BytesInt(stream);
          break;
        default:
          // the length is wrong
          LOG_ERR("read: length to be read is wrong: '%d' should be 1,2, or 4", len);
          assert(false); // assert for debugging
          break;
        }
        break;
      }

      case 'I': {
        void *destination = va_arg(args, void *);
        switch (len) {
        case 1:
          // 1 byte integer
          readVector1ByteInt(stream, *static_cast<std::vector<uint8_t> *>(destination));
          break;
        case 2:
          // 2 byte integer
          readVector2BytesInt(stream, *static_cast<std::vector<uint16_t> *>(destination));
          break;
        case 4:
          // 4 byte integer
          readVector4BytesInt(stream, *static_cast<std::vector<uint32_t> *>(destination));
          break;
        default:
          // the length is wrong
          LOG_ERR("read: length to be read is wrong: '%d' should be 1,2, or 4", len);
          assert(false); // assert for debugging
          break;
        }
        break;
      }

      case 's': {
        std::string *destination = va_arg(args, std::string *);

        if (len > PROTOCOL_MAX_STRING_LENGTH) {
          LOG_ERR("read: string length exceeds maximum allowed size: %u", len);
          throw BadClientException("Too long message received");
        }

        readBytes(stream, len, destination);
        break;
      }

      case '%':
        assert(len == 0);
        break;

      default:
        assert(0 && "invalid format specifier");
      }

      // next format character
      ++fmt;
    } else {
      // read next character
      char buffer[1];
      read(stream, buffer, 1);

      // verify match
      if (buffer[0] != *fmt) {
        LOG_VERBOSE("readf: format mismatch: %c vs %c", *fmt, buffer[0]);
        throw XIOReadMismatch();
      }

      // next format character
      ++fmt;
    }
  }
}

uint32_t ProtocolUtil::getLength(const char *fmt, va_list args)
{
  uint32_t n = 0;
  while (*fmt) {
    if (*fmt == '%') {
      // format specifier.  determine argument size.
      ++fmt;
      auto len = eatLength(&fmt);
      switch (*fmt) {
      case 'i':
        assert(len == 1 || len == 2 || len == 4);
        (void)va_arg(args, uint32_t);
        break;

      case 'I':
        assert(len == 1 || len == 2 || len == 4);
        switch (len) {
        case 1: {
          const auto *list = va_arg(args, const std::vector<uint8_t> *);
          len = list != nullptr ? static_cast<uint32_t>(list->size()) + 4 : 0;
          break;
        }

        case 2: {
          const auto *list = va_arg(args, const std::vector<uint16_t> *);
          len = list != nullptr ? 2 * static_cast<uint32_t>(list->size()) + 4 : 0;
          break;
        }

        case 4: {
          const auto *list = va_arg(args, const std::vector<uint32_t> *);
          len = list != nullptr ? 4 * static_cast<uint32_t>(list->size()) + 4 : 0;
          break;
        }

        default:
          LOG_ERR("format specifier %%I%d has invalid length", len);
          break;
        }
        break;

      case 's': {
        assert(len == 0);
        const auto *str = va_arg(args, const std::string *);
        len = (str != nullptr ? static_cast<uint32_t>(str->size()) : 0) + 4;
        break;
      }

      case 'S':
        assert(len == 0);
        len = va_arg(args, uint32_t) + 4;
        (void)va_arg(args, const uint8_t *);
        break;

      case '%':
        assert(len == 0);
        len = 1;
        break;

      default:
        assert(0 && "invalid format specifier");
      }

      // accumulate size
      n += len;
      ++fmt;
    } else {
      // regular character
      ++n;
      ++fmt;
    }
  }
  return n;
}

void ProtocolUtil::writef(uint8_t *buffer, uint32_t size, const char *fmt, va_list args)
{
  uint8_t *out = buffer;
  while (*fmt) {
    if (*fmt == '%') {
      // format specifier.  determine argument size.
      ++fmt;
      auto len = eatLength(&fmt);
      switch (*fmt) {
      case 'i': {
        const uint32_t v = va_arg(args, uint32_t);
        out = writeInt(v, len, out);
        break;
      }

      case 'I': {
        switch (len) {
        case 1: {
          // 1 byte integers
          const std::vector<uint8_t> *list = va_arg(args, const std::vector<uint8_t> *);
          out = writeVectorInt(list, out);
          break;
        }

        case 2: {
          // 2 byte integers
          const std::vector<uint16_t> *list = va_arg(args, const std::vector<uint16_t> *);
          out = writeVectorInt(list, out);
          break;
        }

        case 4: {
          // 4 byte integers
          const std::vector<uint32_t> *list = va_arg(args, const std::vector<uint32_t> *);
          out = writeVectorInt(list, out);
          break;
        }

        default:
          assert(0 && "invalid integer vector format length");
          return;
        }
        break;
      }

      case 's': {
        assert(len == 0);
        const std::string *src = va_arg(args, const std::string *);
        out = writeString(src, out);
        break;
      }

      case 'S': {
        assert(len == 0);
        const uint32_t dataLen = va_arg(args, uint32_t);
        const uint8_t *src = va_arg(args, const uint8_t *);
        out = writeInt(dataLen, sizeof(dataLen), out);
        if (dataLen != 0 && src != nullptr) {
          std::memcpy(out, src, dataLen);
          out += dataLen;
        }
        break;
      }

      case '%':
        assert(len == 0);
        *out++ = '%';
        break;

      default:
        assert(0 && "invalid format specifier");
      }

      // next format character
      ++fmt;
    } else {
      // copy regular character
      *out++ = static_cast<uint8_t>(*fmt++);
    }
  }
  assert(static_cast<uint32_t>(out - buffer) == size);
  (void)size;
}

uint32_t ProtocolUtil::eatLength(const char **pfmt)
{
  const char *fmt = *pfmt;
  uint32_t n = 0;
  for (;;) {
    uint32_t d;
    switch (*fmt) {
    case '0':
      d = 0;
      break;
    case '1':
      d = 1;
      break;
    case '2':
      d = 2;
      break;
    case '3':
      d = 3;
      break;
    case '4':
      d = 4;
      break;
    case '5':
      d = 5;
      break;
    case '6':
      d = 6;
      break;
    case '7':
      d = 7;
      break;
    case '8':
      d = 8;
      break;
    case '9':
      d = 9;
      break;
    default:
      *pfmt = fmt;
      return n;
    }
    n = 10 * n + d;
    ++fmt;
  }
}

void ProtocolUtil::read(deskflow::IStream *stream, void *vbuffer, uint32_t count)
{
  assert(stream != nullptr);
  assert(vbuffer != nullptr);

  auto *buffer = static_cast<uint8_t *>(vbuffer);
  while (count > 0) {
    // read more
    uint32_t n = stream->read(buffer, count);

    // bail if stream has hungup
    if (n == 0) {
      LOG_VERBOSE("unexpected disconnect in readf(), %d bytes left", count);
      throw IOEndOfStreamException();
    }

    // prepare for next read
    buffer += n;
    count -= n;
  }
}

uint8_t ProtocolUtil::read1ByteInt(deskflow::IStream *stream)
{
  const uint32_t BufferSize = 1;
  std::array<uint8_t, 1> buffer = {};
  read(stream, buffer.data(), BufferSize);

  uint8_t Result = buffer[0];
  LOG_VERBOSE("readf: read 1 byte integer: %d (0x%x)", Result, Result);

  return Result;
}

uint16_t ProtocolUtil::read2BytesInt(deskflow::IStream *stream)
{
  const uint32_t BufferSize = 2;
  std::array<uint8_t, BufferSize> buffer = {};
  read(stream, buffer.data(), BufferSize);

  auto Result = static_cast<uint16_t>((static_cast<uint16_t>(buffer[0]) << 8) | static_cast<uint16_t>(buffer[1]));
  LOG_VERBOSE("readf: read 2 byte integer: %d (0x%x)", Result, Result);

  return Result;
}

uint32_t ProtocolUtil::read4BytesInt(deskflow::IStream *stream)
{
  const int BufferSize = 4;
  std::array<uint8_t, BufferSize> buffer = {};
  read(stream, buffer.data(), BufferSize);

  uint32_t Result = (static_cast<uint32_t>(buffer[0]) << 24) | (static_cast<uint32_t>(buffer[1]) << 16) |
                    (static_cast<uint32_t>(buffer[2]) << 8) | (static_cast<uint32_t>(buffer[3]));

  LOG_VERBOSE("readf: read 4 byte integer: %d (0x%x)", Result, Result);

  return Result;
}

void ProtocolUtil::readVector1ByteInt(deskflow::IStream *stream, std::vector<uint8_t> &destination)
{
  auto size = readVectorSize(stream);
  for (auto i = 0; i < size; ++i) {
    destination.push_back(read1ByteInt(stream));
  }
}

void ProtocolUtil::readVector2BytesInt(deskflow::IStream *stream, std::vector<uint16_t> &destination)
{
  auto size = readVectorSize(stream);
  for (auto i = 0; i < size; ++i) {
    destination.push_back(read2BytesInt(stream));
  }
}

void ProtocolUtil::readVector4BytesInt(deskflow::IStream *stream, std::vector<uint32_t> &destination)
{
  auto size = readVectorSize(stream);
  for (auto i = 0; i < size; ++i) {
    destination.push_back(read4BytesInt(stream));
  }
}

uint32_t ProtocolUtil::readVectorSize(deskflow::IStream *stream)
{
  auto size = read4BytesInt(stream);

  if (size > PROTOCOL_MAX_LIST_LENGTH) {
    LOG_ERR("readVectorSize: vector length exceeds maximum allowed size: %u", size);
    throw BadClientException("Too long message received");
  }

  return size;
}

void ProtocolUtil::readBytes(deskflow::IStream *stream, uint32_t len, std::string *destination)
{
  // read the string length
  uint8_t buffer[128];

  // when string length is 0, this implies that the size of the string is
  // variable and will be embedded in the stream.
  if (len == 0) {
    len = read4BytesInt(stream);
  }

  // use a fixed size buffer if its big enough
  const bool useFixed = (len <= sizeof(buffer));

  // allocate a buffer to read the data
  uint8_t *sBuffer = buffer;
  if (!useFixed) {
    try {
      sBuffer = new uint8_t[len];
    } catch (std::bad_alloc &exception) {
      // Added try catch due to GHSA-chfm-333q-gfpp
      LOG_ERR("bad alloc, unable to allocate memory %d bytes", len);
      LOG_DEBUG("bad_alloc detected: is there enough memory?");
      throw exception;
    }
  }

  // read the data
  try {
    read(stream, sBuffer, len);
  } catch (...) {
    if (!useFixed) {
      delete[] sBuffer;
    }
    throw;
  }

  LOG_VERBOSE("readf: read %d byte string", len);

  // save the data

  if (destination) {
    destination->assign((const char *)sBuffer, len);
  }

  // release the buffer
  if (!useFixed) {
    delete[] sBuffer;
  }
}

//
// XIOReadMismatch
//

QString XIOReadMismatch::getWhat() const throw()
{
  return format("XIOReadMismatch", "ProtocolUtil::readf() mismatch");
}
