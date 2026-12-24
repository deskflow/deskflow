/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "LoginShortcut.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>

#ifdef Q_OS_WIN
#include <shlobj.h>
#endif

namespace deskflow::gui {

LoginShortcut LoginShortcut::forCurrentUser()
{
  QString folder;
#ifdef Q_OS_WIN
  PWSTR path = nullptr;
  if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Startup, KF_FLAG_DONT_VERIFY, nullptr, &path)))
    folder = QString::fromWCharArray(path);
  CoTaskMemFree(path);
#endif
  return {folder, QCoreApplication::applicationFilePath()};
}

LoginShortcut::LoginShortcut(const QString &startupDir, const QString &executable) : m_executable(executable)
{
  if (!startupDir.isEmpty() && QDir::isAbsolutePath(startupDir))
    m_linkPath = QDir(startupDir).filePath(QStringLiteral("Deskflow.lnk"));
}

bool LoginShortcut::isEnabled() const
{
  if (m_linkPath.isEmpty())
    return false;
  const QFileInfo link(m_linkPath);
  return link.isShortcut() && QFileInfo(link.symLinkTarget()) == QFileInfo(m_executable);
}

bool LoginShortcut::setEnabled(bool enabled) const
{
  if (isEnabled())
    return enabled || QFile::remove(m_linkPath);
  if (!enabled)
    return true; // No shortcut owned by this copy to remove.
  if (m_linkPath.isEmpty() || !QFileInfo(m_executable).isFile())
    return false;

  const QFileInfo link(m_linkPath);
  // Do not overwrite a shortcut belonging to another Deskflow installation.
  return !link.exists() && !link.isSymLink() && QDir().mkpath(link.absolutePath()) &&
         QFile::link(m_executable, m_linkPath);
}

} // namespace deskflow::gui
