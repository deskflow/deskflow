/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include <QBuffer>
#include <QImage>
#include <QtEndian>

#include "platform/XWindowsClipboardPNGConverter.h"

#include <cstdlib>

namespace {

std::string encodeImage(const QImage &image, const char *format)
{
  QByteArray output;
  QBuffer buffer(&output);
  if (!buffer.open(QIODevice::WriteOnly) || !image.save(&buffer, format)) {
    return {};
  }
  return output.toStdString();
}

// IClipboard uses a 40-byte BI_RGB DIB with 24- or 32-bit pixels.
// Check all rows before decoding, as some BMP readers tolerate truncated input.
QByteArray clipboardDib(const std::string &dib)
{
  constexpr size_t headerSize = 40;
  if (dib.size() < headerSize || qFromLittleEndian<quint32>(dib.data()) != headerSize) {
    return {};
  }

  const auto width = qFromLittleEndian<qint32>(dib.data() + 4);
  const auto height = qFromLittleEndian<qint32>(dib.data() + 8);
  const auto planes = qFromLittleEndian<quint16>(dib.data() + 12);
  const auto depth = qFromLittleEndian<quint16>(dib.data() + 14);
  const auto compression = qFromLittleEndian<quint32>(dib.data() + 16);
  if (width <= 0 || height == 0 || planes != 1 || (depth != 24 && depth != 32) || compression != 0) {
    return {};
  }

  const auto stride = ((static_cast<quint64>(width) * depth + 31) / 32) * 4;
  const auto rows = static_cast<quint64>(std::abs(static_cast<qint64>(height)));
  if (rows > (dib.size() - headerSize) / stride) {
    return {};
  }

  const auto pixelSize = rows * stride;
  const auto declaredSize = qFromLittleEndian<quint32>(dib.data() + 20);
  if (declaredSize != 0 && declaredSize != pixelSize) {
    return {};
  }

  // A CF_DIB allocation can include padding after the pixels. Qt uses the
  // buffer size to find the pixel offset when biSizeImage is set.
  return QByteArray::fromRawData(dib.data(), static_cast<qsizetype>(headerSize + pixelSize));
}

} // namespace

XWindowsClipboardPNGConverter::XWindowsClipboardPNGConverter(Atom atom) : m_atom(atom)
{
}

IClipboard::Format XWindowsClipboardPNGConverter::getFormat() const
{
  return IClipboard::Format::Bitmap;
}

Atom XWindowsClipboardPNGConverter::getAtom() const
{
  return m_atom;
}

int XWindowsClipboardPNGConverter::getDataSize() const
{
  return 8;
}

std::string XWindowsClipboardPNGConverter::fromIClipboard(const std::string &dib) const
{
  const auto bytes = clipboardDib(dib);
  const auto image = QImage::fromData(bytes, "DIB");
  return image.isNull() ? std::string() : encodeImage(image, "PNG");
}

std::string XWindowsClipboardPNGConverter::toIClipboard(const std::string &png) const
{
  const auto bytes = QByteArray::fromRawData(png.data(), static_cast<qsizetype>(png.size()));
  const auto image = QImage::fromData(bytes, "PNG");
  if (image.isNull()) {
    return {};
  }

  // Have Qt write a 24-bit DIB even if the source PNG uses a palette.
  return encodeImage(image.convertToFormat(QImage::Format_RGB32), "DIB");
}
