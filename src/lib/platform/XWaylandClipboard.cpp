/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "platform/XWaylandClipboard.h"

#include <QBuffer>
#include <QClipboard>
#include <QGuiApplication>
#include <QImage>
#include <QMimeData>
#include <QThread>

namespace deskflow {

template<typename F> static void onGuiThread(F function)
{
  if (QThread::currentThread() == qGuiApp->thread())
    function();
  else
    QMetaObject::invokeMethod(qGuiApp, function, Qt::BlockingQueuedConnection);
}

XWaylandClipboard::XWaylandClipboard()
{
  onGuiThread([this] {
    auto *cb = QGuiApplication::clipboard();
    m_selectionConnection = QObject::connect(cb, &QClipboard::dataChanged, cb, [cb, changed = m_selectionChanged] {
      changed->store(!cb->ownsClipboard());
    });
  });
}

XWaylandClipboard::~XWaylandClipboard()
{
  QObject::disconnect(m_selectionConnection);
}

bool XWaylandClipboard::read(IClipboard *target, size_t limit) const
{
  bool copied = false;
  onGuiThread([&] {
    auto *mime = QGuiApplication::clipboard()->mimeData();
    if (!mime || !target->open(0))
      return;
    target->empty();
    size_t remaining = limit;
    auto add = [&](IClipboard::Format format, const QByteArray &bytes) {
      if (!bytes.isEmpty() && size_t(bytes.size()) <= remaining) {
        target->add(format, bytes.toStdString());
        remaining -= bytes.size();
        copied = true;
      }
    };
    if (mime->hasText())
      add(IClipboard::Format::Text, mime->text().toUtf8());
    if (mime->hasHtml())
      add(IClipboard::Format::HTML, mime->html().toUtf8());
    if (mime->hasImage()) {
      QImage image = qvariant_cast<QImage>(mime->imageData());
      if (!image.isNull() && size_t(image.sizeInBytes()) <= remaining) {
        QByteArray bmp;
        QBuffer buffer(&bmp);
        buffer.open(QIODevice::WriteOnly);
        if (image.save(&buffer, "BMP"))
          add(IClipboard::Format::Bitmap, bmp.mid(14));
      }
    }
    target->close();
  });
  return copied;
}

bool XWaylandClipboard::write(const IClipboard *source) const
{
  bool copied = false;
  onGuiThread([&] {
    if (!source->open(0))
      return;
    auto mime = std::make_unique<QMimeData>();
    if (source->has(IClipboard::Format::Text)) {
      const auto utf8 = QByteArray::fromStdString(source->get(IClipboard::Format::Text));
      mime->setText(QString::fromUtf8(utf8));
      mime->setData("text/plain;charset=utf-8", utf8);
    }
    if (source->has(IClipboard::Format::HTML))
      mime->setHtml(QString::fromStdString(source->get(IClipboard::Format::HTML)));
    if (source->has(IClipboard::Format::Bitmap)) {
      auto dib = QByteArray::fromStdString(source->get(IClipboard::Format::Bitmap));
      QImage image = QImage::fromData(dib, "DIB");
      if (!image.isNull())
        mime->setImageData(image);
    }
    source->close();
    if (!mime->formats().isEmpty()) {
      QGuiApplication::clipboard()->setMimeData(mime.release());
      copied = true;
    }
  });
  return copied;
}

} // namespace deskflow
