/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "base/Log.h"
#include "deskflow/Clipboard.h"
#include "platform/ClipboardFiles.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>
#include <QUrl>

using namespace deskflow::clipboardFiles;

class ClipboardFilesTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void roundTrip()
  {
    QTemporaryDir source;
    QVERIFY(source.isValid());
    QVERIFY(QDir(source.path()).mkpath("Folder/Empty"));
    const QByteArray contents("a\0b", 3);
    QFile file(source.filePath("Folder/文件.bin"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write(contents), contents.size());
    file.close();

    const auto folder = source.filePath("Folder");
    const auto urls = QUrl::fromLocalFile(folder).toEncoded() + "\r\n";
    const auto archive = fromUriList(urls.toStdString());
    QVERIFY(!archive.empty());
    Clipboard outgoing;
    QVERIFY(outgoing.open(1));
    outgoing.add(IClipboard::Format::Files, archive);
    outgoing.add(IClipboard::Format::Text, "clipboard text");
    outgoing.close();

    Clipboard incoming;
    incoming.unmarshall(outgoing.marshall(), 2);
    QVERIFY(incoming.open(2));
    QCOMPARE(incoming.get(IClipboard::Format::Text), "clipboard text");
    const auto paths = stage(incoming.get(IClipboard::Format::Files));
    incoming.close();
    QCOMPARE(paths.size(), 1);
    QCOMPARE(QFileInfo(paths.first()).fileName(), QStringLiteral("Folder"));
    QVERIFY(QFileInfo(paths.first() + "/Empty").isDir());

    QFile copy(paths.first() + "/文件.bin");
    QVERIFY(copy.open(QIODevice::ReadOnly));
    QCOMPARE(copy.readAll(), contents);
    QCOMPARE(stage(archive), paths);
    QVERIFY(toUriList(archive, true).starts_with("copy\nfile:"));
  }

  void rejectsMalformedBundles()
  {
    QTemporaryDir source;
    QVERIFY(source.isValid());
    QFile file(source.filePath("abcd"));
    QVERIFY(file.open(QIODevice::WriteOnly));
    QCOMPARE(file.write("text"), 4);
    file.close();

    auto archive = pack({file.fileName()});
    QVERIFY(!archive.empty());
    auto traversal = archive;
    const auto offset = traversal.find("abcd");
    QVERIFY(offset != std::string::npos);
    traversal.replace(offset, 4, "../x");
    QVERIFY(stage(traversal).isEmpty());
    archive.pop_back();
    QVERIFY(stage(archive).isEmpty());
    QVERIFY(fromUriList("file://remote.example/path\r\n").empty());
  }

private:
  Log m_log;
};

QTEST_GUILESS_MAIN(ClipboardFilesTests)
#include "ClipboardFilesTests.moc"
