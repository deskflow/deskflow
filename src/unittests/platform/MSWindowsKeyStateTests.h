/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include <QTest>

class MSWindowsKeyStateTests : public QObject
{
  Q_OBJECT
private Q_SLOTS:
  void toWindowsAltGr_altGrKey_becomesRightAlt();
  void toWindowsAltGr_altGrMask_becomesCtrlAlt();
  void toWindowsAltGr_noAltGr_unchanged();
};
