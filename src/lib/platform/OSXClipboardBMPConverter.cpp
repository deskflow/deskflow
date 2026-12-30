/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2014 - 2016, 2023 - 2026 Symless Ltd
 * SPDX-FileCopyrightText: (C) 2014 Ryan Chapman
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "platform/OSXClipboardBMPConverter.h"

#include "base/Log.h"

#include <QBuffer>
#include <QImage>
#include <QPainter>
#include <QtEndian>

namespace {

// Images wider than this are halved before sending (Retina 2x -> 1x).
constexpr int kMaxSentBitmapWidth = 1920;

// Shrinks a clipboard BMP so less data crosses the network on every screen
// switch: halves Retina-sized images and drops alpha so the result is a
// 24-bit BI_RGB DIB (about 19% of the 32-bit Retina original). Returns an
// empty string when the image cannot be decoded, so the caller keeps the
// original data.
std::string shrinkBitmapForSending(const std::string &bmp)
{
  QImage sourceImage;
  if (!sourceImage.loadFromData(reinterpret_cast<const uchar *>(bmp.data()), static_cast<int>(bmp.size()), "BMP")) {
    return std::string();
  }

  QImage scaledImage = sourceImage;
  if (sourceImage.width() > kMaxSentBitmapWidth) {
    scaledImage = sourceImage.scaled(
        sourceImage.width() / 2, sourceImage.height() / 2, Qt::IgnoreAspectRatio, Qt::SmoothTransformation
    );
  }

  // flatten transparency onto white, since a 24-bit bitmap has no alpha
  QImage opaqueImage(scaledImage.size(), QImage::Format_RGB888);
  opaqueImage.fill(Qt::white);
  {
    QPainter painter(&opaqueImage);
    painter.drawImage(0, 0, scaledImage);
  }

  QByteArray encodedBmp;
  QBuffer buffer(&encodedBmp);
  buffer.open(QIODevice::WriteOnly);
  if (!opaqueImage.save(&buffer, "BMP")) {
    return std::string();
  }

  LOG_INFO(
      "shrunk clipboard bitmap %dx%d -> %dx%d, %zu -> %lld bytes", sourceImage.width(), sourceImage.height(),
      opaqueImage.width(), opaqueImage.height(), bmp.size(), static_cast<long long>(encodedBmp.size())
  );
  return std::string(encodedBmp.constData(), static_cast<size_t>(encodedBmp.size()));
}

} // namespace

quint32 OSXClipboardBMPConverter::dibPixelOffset(const quint8 *dib, qsizetype dibSize)
{
  quint32 pixelOffset = 0;
  if (dibSize >= 16) {
    const auto biSize = qFromLittleEndian<quint32>(dib);
    if (biSize >= 12 && biSize <= dibSize) {
      pixelOffset = biSize;
      if (biSize >= kFallbackPixelOffset) {
        const auto biBitCount = qFromLittleEndian<quint16>(dib + 14);
        const auto biCompression = qFromLittleEndian<quint32>(dib + 16);
        if (biSize == kFallbackPixelOffset) {
          if (biCompression == kBiBitfields) {
            pixelOffset += 12;
          } else if (biCompression == kBiAlphabitfields) {
            pixelOffset += 16;
          }
        }
        if (biBitCount > 0 && biBitCount <= 8) {
          const auto biClrUsed = qFromLittleEndian<quint32>(dib + 32);
          const auto numColors = biClrUsed != 0 ? biClrUsed : (1u << biBitCount);
          pixelOffset += numColors * 4;
        }
      }
    }
  }
  return pixelOffset;
}

IClipboard::Format OSXClipboardBMPConverter::getFormat() const
{
  return IClipboard::Format::Bitmap;
}

CFStringRef OSXClipboardBMPConverter::getOSXFormat() const
{
  return CFSTR("com.microsoft.bmp");
}

std::string OSXClipboardBMPConverter::fromIClipboard(const std::string &bmp) const
{
  if (bmp.size() < 4) {
    LOG_DEBUG("rejecting clipboard dib, too small to wrap as bmp, size: %zu bytes", bmp.size());
    return std::string();
  }

  auto pixelOffset = dibPixelOffset(reinterpret_cast<const quint8 *>(bmp.data()), bmp.size());
  if (pixelOffset == 0) {
    pixelOffset = kFallbackPixelOffset;
  }

  quint8 header[kBmpFileHeaderSize];
  header[0] = 'B';
  header[1] = 'M';
  qToLittleEndian<quint32>(static_cast<quint32>(kBmpFileHeaderSize + bmp.size()), header + 2);
  qToLittleEndian<quint16>(0, header + 6);
  qToLittleEndian<quint16>(0, header + 8);
  qToLittleEndian<quint32>(kBmpFileHeaderSize + pixelOffset, header + kBmpHeaderDIBPad);
  return std::string(reinterpret_cast<const char *>(header), kBmpFileHeaderSize) + bmp;
}

std::string OSXClipboardBMPConverter::toIClipboard(const std::string &originalBmp) const
{
  const std::string shrunkBmp = shrinkBitmapForSending(originalBmp);
  const std::string &bmp = shrunkBmp.empty() ? originalBmp : shrunkBmp;

  if (bmp.size() <= kBmpFileHeaderSize) {
    LOG_DEBUG("rejecting clipboard bmp, too small to parse, size: %zu bytes", bmp.size());
    return std::string();
  }
  const auto *raw = reinterpret_cast<const quint8 *>(bmp.data());
  if (raw[0] != 'B' || raw[1] != 'M') {
    LOG_DEBUG("rejecting clipboard bmp, missing bm magic");
    return std::string();
  }

  // macOS auto-promotes pasteboard images as 32-bit BITMAPV5HEADER + BI_BITFIELDS,
  // so the full DIB (extended header, masks, palette) must reach the receiver. The
  // earlier code truncated to 40 bytes and dropped the BGRA bitfield masks.
  const auto offset = qFromLittleEndian<quint32>(raw + kBmpHeaderDIBPad);
  const auto naturalOffset = dibPixelOffset(raw + kBmpFileHeaderSize, bmp.size() - kBmpFileHeaderSize);
  std::string result;
  const bool hasGap = naturalOffset != 0 && offset > kBmpFileHeaderSize + naturalOffset && offset <= bmp.size();
  if (hasGap) {
    result = bmp.substr(kBmpFileHeaderSize, naturalOffset) + bmp.substr(offset);
  } else {
    result = bmp.substr(kBmpFileHeaderSize);
  }
  return result;
}
