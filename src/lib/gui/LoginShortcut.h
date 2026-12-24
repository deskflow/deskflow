/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QString>

namespace deskflow::gui {

// The shortcut itself, not a portable application setting, records this user's choice.
class LoginShortcut
{
public:
  static LoginShortcut forCurrentUser();
  LoginShortcut(const QString &startupDir, const QString &executable);

  bool isEnabled() const;
  bool setEnabled(bool enabled) const;

private:
  QString m_linkPath;
  QString m_executable;
};

} // namespace deskflow::gui
