/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "common/Settings.h"
#include "gui/LoginShortcut.h"
#include "gui/dialogs/SettingsDialog.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

using deskflow::gui::LoginShortcut;

class LoginShortcutTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void initTestCase();
  void roundTrip();
  void leavesOtherInstallationsAlone();
  void leavesDamagedShortcutAlone();
  void cannotRegisterWithoutAStartupFolder();
  void cancelAndResetDoNotRegister();
  void saveAndRestoreDefaults();
  void unrelatedSaveDoesNotRecreateShortcut();
  void failedSaveLeavesDialogOpen();

private:
  QTemporaryDir m_profile;
};

void LoginShortcutTests::initTestCase()
{
  QVERIFY(m_profile.isValid());
  QVERIFY2(QFileInfo::exists(Settings::portableSettingsFile()), "Run with the test target's portable settings directory");
  qputenv("XDG_STATE_HOME", m_profile.path().toUtf8());
  Settings::setSettingsFile(m_profile.filePath("Deskflow.conf"));
}

void LoginShortcutTests::roundTrip()
{
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const auto exe = dir.filePath(QStringLiteral("\u4fbf\u643a Deskflow.exe"));
  QVERIFY(QFile::copy(QCoreApplication::applicationFilePath(), exe));
  const auto folder = dir.filePath("Windows Startup");
  const auto link = QDir(folder).filePath("Deskflow.lnk");
  const LoginShortcut shortcut(folder, exe);
  QVERIFY(!shortcut.isEnabled());
  QVERIFY(shortcut.setEnabled(false));
  QVERIFY(!QDir(folder).exists());
  QVERIFY(shortcut.setEnabled(true));
  QVERIFY(shortcut.setEnabled(true));
  QVERIFY(shortcut.isEnabled());
  QVERIFY(QFileInfo(link).isShortcut());
  QCOMPARE(QFileInfo(QFileInfo(link).symLinkTarget()), QFileInfo(exe));
  QCOMPARE(QDir(folder).entryList(QDir::Files).size(), 1);
  QVERIFY(shortcut.setEnabled(false));
  QVERIFY(shortcut.setEnabled(false));
  QVERIFY(!QFileInfo::exists(link));
  QVERIFY(QFileInfo::exists(exe));
}

void LoginShortcutTests::leavesOtherInstallationsAlone()
{
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const auto exe = QCoreApplication::applicationFilePath();
  const auto otherExe = dir.filePath("other.exe");
  QVERIFY(QFile::copy(exe, otherExe));
  const LoginShortcut other(dir.path(), otherExe);
  const LoginShortcut ours(dir.path(), exe);
  QVERIFY(other.setEnabled(true));
  QVERIFY(!ours.isEnabled());
  QVERIFY(!ours.setEnabled(true));
  QVERIFY(ours.setEnabled(false));
  QVERIFY(other.isEnabled());
  QVERIFY(QFile::remove(otherExe));
  QVERIFY(!ours.setEnabled(true)); // Do not replace a broken shortcut either.
  QVERIFY(QDir(dir.path()).entryList(QDir::Files | QDir::System).contains("Deskflow.lnk"));
}

void LoginShortcutTests::leavesDamagedShortcutAlone()
{
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  QFile file(dir.filePath("Deskflow.lnk"));
  QVERIFY(file.open(QIODevice::WriteOnly));
  QCOMPARE(file.write("sentinel"), 8);
  file.close();
  const LoginShortcut shortcut(dir.path(), QCoreApplication::applicationFilePath());
  QVERIFY(!shortcut.isEnabled());
  QVERIFY(!shortcut.setEnabled(true));
  QVERIFY(shortcut.setEnabled(false));
  QVERIFY(file.open(QIODevice::ReadOnly));
  QCOMPARE(file.readAll(), QByteArray("sentinel"));
}

void LoginShortcutTests::cannotRegisterWithoutAStartupFolder()
{
  const auto exe = QCoreApplication::applicationFilePath();
  QVERIFY(!LoginShortcut({}, exe).setEnabled(true));
  QVERIFY(!LoginShortcut(exe, exe).setEnabled(true)); // A file cannot be a Startup directory.
}

void LoginShortcutTests::cancelAndResetDoNotRegister()
{
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const LoginShortcut shortcut(dir.path(), QCoreApplication::applicationFilePath());
  ServerConfig server;
  SettingsDialog dialog(nullptr, server, shortcut);
  auto *toggle = dialog.findChild<QCheckBox *>("cbStartAtLogin");
  auto *buttons = dialog.findChild<QDialogButtonBox *>();
  QVERIFY(toggle && buttons);
  QVERIFY(!toggle->isHidden() && !toggle->isChecked());
  toggle->setChecked(true);
  QVERIFY(buttons->button(QDialogButtonBox::Save)->isEnabled());
  buttons->button(QDialogButtonBox::Reset)->click();
  QVERIFY(!toggle->isChecked());
  toggle->setChecked(true);
  buttons->button(QDialogButtonBox::Cancel)->click();
  QVERIFY(!shortcut.isEnabled());
}

void LoginShortcutTests::saveAndRestoreDefaults()
{
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const LoginShortcut shortcut(dir.path(), QCoreApplication::applicationFilePath());
  ServerConfig server;
  {
    SettingsDialog dialog(nullptr, server, shortcut);
    auto *toggle = dialog.findChild<QCheckBox *>("cbStartAtLogin");
    auto *buttons = dialog.findChild<QDialogButtonBox *>();
    QVERIFY(toggle && buttons);
    toggle->setChecked(true);
    QVERIFY(!shortcut.isEnabled());
    buttons->button(QDialogButtonBox::Save)->click();
    QCOMPARE(dialog.result(), QDialog::Accepted);
    QVERIFY(shortcut.isEnabled());
  }
  SettingsDialog reopened(nullptr, server, shortcut);
  auto *toggle = reopened.findChild<QCheckBox *>("cbStartAtLogin");
  auto *buttons = reopened.findChild<QDialogButtonBox *>();
  QVERIFY(toggle && buttons);
  QVERIFY(toggle->isChecked());
  buttons->button(QDialogButtonBox::RestoreDefaults)->click();
  QVERIFY(!toggle->isChecked());
  QVERIFY(shortcut.isEnabled()); // Defaults are staged until Save.
  buttons->button(QDialogButtonBox::Save)->click();
  QCOMPARE(reopened.result(), QDialog::Accepted);
  QVERIFY(!shortcut.isEnabled());
}

void LoginShortcutTests::unrelatedSaveDoesNotRecreateShortcut()
{
  QTemporaryDir dir;
  QVERIFY(dir.isValid());
  const LoginShortcut shortcut(dir.path(), QCoreApplication::applicationFilePath());
  QVERIFY(shortcut.setEnabled(true));
  ServerConfig server;
  SettingsDialog dialog(nullptr, server, shortcut);
  QVERIFY(QFile::remove(dir.filePath("Deskflow.lnk"))); // Removed outside Deskflow.
  auto *other = dialog.findChild<QCheckBox *>("cbShowVersion");
  auto *buttons = dialog.findChild<QDialogButtonBox *>();
  QVERIFY(other && buttons);
  other->toggle();
  buttons->button(QDialogButtonBox::Save)->click();
  QCOMPARE(dialog.result(), QDialog::Accepted);
  QVERIFY(!shortcut.isEnabled());
}

void LoginShortcutTests::failedSaveLeavesDialogOpen()
{
  const LoginShortcut unavailable({}, QCoreApplication::applicationFilePath());
  ServerConfig server;
  SettingsDialog dialog(nullptr, server, unavailable);
  auto *toggle = dialog.findChild<QCheckBox *>("cbStartAtLogin");
  auto *buttons = dialog.findChild<QDialogButtonBox *>();
  QVERIFY(toggle && buttons);
  QSignalSpy accepted(&dialog, &QDialog::accepted);
  toggle->setChecked(true);
  bool warned = false;
  QTimer::singleShot(0, &dialog, [&] {
    if (auto *box = dialog.findChild<QMessageBox *>()) {
      warned = true;
      box->accept();
    }
  });
  buttons->button(QDialogButtonBox::Save)->click();
  QVERIFY(warned);
  QCOMPARE(accepted.count(), 0);
  QVERIFY(!unavailable.isEnabled());
}

QTEST_MAIN(LoginShortcutTests)
#include "LoginShortcutTests.moc"
