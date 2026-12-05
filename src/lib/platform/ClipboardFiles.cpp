/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "platform/ClipboardFiles.h"

#include "base/Log.h"

#include <QCryptographicHash>
#include <QDataStream>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QIODevice>
#include <QRegularExpression>
#include <QSet>
#include <QTemporaryDir>
#include <QUrl>

#include <mutex>

namespace deskflow::clipboardFiles {
namespace {

constexpr quint32 kMagic = 0x44464631; // DFF1
constexpr qsizetype kMaxBytes = 64 * 1024 * 1024;
constexpr qsizetype kMaxStagedBytes = 512 * 1024 * 1024;
constexpr int kMaxEntries = 8192;
constexpr int kMaxDepth = 64;
constexpr int kMaxPathBytes = 4096;

bool validName(const QString &name)
{
  static const QRegularExpression invalid(QStringLiteral(R"([\\/:*?"<>|\x00-\x1f])"));
  static const QRegularExpression device(
      QStringLiteral(R"(^(CON|PRN|AUX|NUL|COM[0-9¹²³]|LPT[0-9¹²³])$)"), QRegularExpression::CaseInsensitiveOption
  );
  return !name.isEmpty() && name != "." && name != ".." && !name.endsWith('.') && !name.endsWith(' ') &&
         !name.contains(invalid) && !name.contains(QChar::ReplacementCharacter) &&
         !device.match(name.section('.', 0, 0).trimmed()).hasMatch();
}

QString pathKey(const QString &path)
{
  return path.normalized(QString::NormalizationForm_C).toCaseFolded();
}

bool appendEntry(const QFileInfo &info, const QString &relative, int depth, int &count, QDataStream &out)
{
  const auto path = relative.toUtf8();
  if (++count > kMaxEntries || depth > kMaxDepth || path.size() > kMaxPathBytes || !validName(info.fileName()) ||
      info.isSymLink() || info.isJunction() || (!info.isDir() && !info.isFile()))
    return false;

  QFile file(info.absoluteFilePath());
  if (info.isFile() && !file.open(QIODevice::ReadOnly))
    return false;

  const qint64 size = file.isOpen() ? file.size() : 0;
  if (size < 0 || size > kMaxBytes - out.device()->pos() - 9 - path.size())
    return false;

  out << quint8(info.isDir()) << quint32(path.size()) << quint32(size);
  out.writeRawData(path.constData(), path.size());

  qint64 remaining = size;
  while (remaining > 0) {
    const auto chunk = file.read(qMin<qint64>(remaining, 64 * 1024));
    if (chunk.isEmpty() || out.writeRawData(chunk.constData(), chunk.size()) != chunk.size())
      return false;
    remaining -= chunk.size();
  }

  if (info.isDir()) {
    if (!info.isReadable())
      return false;
    QDirIterator children(
        info.absoluteFilePath(), QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System
    );
    QSet<QString> names;
    while (children.hasNext()) {
      children.next();
      const auto child = children.fileInfo();
      const auto key = pathKey(child.fileName());
      if (names.contains(key) || !appendEntry(child, relative + '/' + child.fileName(), depth + 1, count, out))
        return false;
      names.insert(key);
    }
  }

  return out.status() == QDataStream::Ok;
}

QStringList extract(const QByteArray &archive, const QString &root, qsizetype budget, qsizetype &cost)
{
  QDataStream in(archive);
  quint32 magic;
  in >> magic;
  if (magic != kMagic)
    return {};

  QSet<QString> directories;
  QSet<QString> paths;
  QStringList roots;
  int count = 0;
  while (!in.atEnd()) {
    quint8 directory;
    quint32 pathSize, size;
    in >> directory >> pathSize >> size;
    if (in.status() != QDataStream::Ok || directory > 1 || (directory && size != 0) || !pathSize ||
        pathSize > kMaxPathBytes || qint64(pathSize) + size > in.device()->bytesAvailable() || ++count > kMaxEntries)
      return {};

    QByteArray rawPath(pathSize, Qt::Uninitialized);
    if (in.readRawData(rawPath.data(), pathSize) != pathSize)
      return {};
    const auto relative = QString::fromUtf8(rawPath);
    const auto parts = relative.split('/');
    if (parts.size() > kMaxDepth || relative.toUtf8() != rawPath)
      return {};
    for (const auto &part : parts) {
      if (!validName(part))
        return {};
    }

    const auto key = pathKey(relative);
    const auto slash = relative.lastIndexOf('/');
    if (paths.contains(key) || (slash >= 0 && !directories.contains(relative.left(slash))))
      return {};
    paths.insert(key);

    cost += 4096 + size;
    if (cost > budget)
      return {};

    const auto path = root + '/' + relative;
    if (directory) {
      if (!QDir().mkdir(path))
        return {};
      directories.insert(relative);
    } else {
      QFile file(path);
      if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly))
        return {};
      if (file.write(archive.constData() + in.device()->pos(), size) != size || !file.flush() ||
          !in.device()->seek(in.device()->pos() + size))
        return {};
    }

    if (slash < 0)
      roots.append(path);
  }
  return roots;
}

} // namespace

std::string pack(const QStringList &paths)
{
  if (paths.isEmpty())
    return {};

  QByteArray archive;
  QDataStream out(&archive, QIODevice::WriteOnly);
  out << kMagic;
  QSet<QString> names;
  int count = 0;
  for (const auto &path : paths) {
    const QFileInfo info(QDir::cleanPath(path));
    const auto name = info.fileName();
    const auto key = pathKey(name);
    if (!info.isAbsolute() || info.absoluteFilePath().startsWith("//") || names.contains(key) ||
        !appendEntry(info, name, 1, count, out)) {
      LOG_WARN("unable to package clipboard files");
      return {};
    }
    names.insert(key);
  }
  return archive.toStdString();
}

QStringList stage(std::string_view data)
{
  if (data.size() < sizeof(kMagic) || data.size() > kMaxBytes)
    return {};

  static QTemporaryDir storage(QDir::tempPath() + QStringLiteral("/deskflow-clipboard-XXXXXX"));
  static std::mutex mutex;
  static QHash<QByteArray, QStringList> staged;
  static qsizetype usedBytes = 0;
  std::scoped_lock lock(mutex);
  if (!storage.isValid())
    return {};

  const auto archive = QByteArray::fromRawData(data.data(), data.size());
  const auto digest = QCryptographicHash::hash(archive, QCryptographicHash::Sha256);
  if (auto existing = staged.constFind(digest); existing != staged.cend())
    return existing.value();

  QTemporaryDir transfer(storage.filePath(QStringLiteral("files-XXXXXX")));
  if (!transfer.isValid())
    return {};

  qsizetype cost = 0;
  auto paths = extract(archive, transfer.path(), kMaxStagedBytes - usedBytes, cost);
  if (paths.isEmpty()) {
    LOG_WARN("unable to stage clipboard files: invalid bundle or staging limit reached");
    return {};
  }

  usedBytes += cost;
  staged.insert(digest, paths);
  transfer.setAutoRemove(false);
  return paths;
}

std::string fromUriList(std::string_view data, bool gnome)
{
  if (data.size() > kMaxBytes)
    return {};

  if (gnome) {
    const auto end = data.find('\n');
    if (end == std::string_view::npos || (data.substr(0, end) != "copy" && data.substr(0, end) != "cut"))
      return {};
    data.remove_prefix(end + 1);
  }

  QStringList paths;
  for (const auto &line : QByteArray::fromRawData(data.data(), data.size()).split('\n')) {
    const auto uri = line.trimmed();
    if (uri.isEmpty() || uri.startsWith('#'))
      continue;
    const auto url = QUrl::fromEncoded(uri, QUrl::StrictMode);
    if (paths.size() >= kMaxEntries || !url.isValid() || !url.isLocalFile() || !url.host().isEmpty())
      return {};
    paths.append(url.toLocalFile());
  }
  return pack(paths);
}

std::string toUriList(std::string_view data, bool gnome)
{
  const auto paths = stage(data);
  if (paths.isEmpty())
    return {};

  QByteArray uris = gnome ? QByteArrayLiteral("copy\n") : QByteArray();
  for (const auto &path : paths) {
    uris += QUrl::fromLocalFile(path).toEncoded();
    uris += gnome ? "\n" : "\r\n";
  }
  return uris.toStdString();
}

} // namespace deskflow::clipboardFiles
