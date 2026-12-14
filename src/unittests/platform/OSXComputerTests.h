/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include <QTest>

class OSXComputerTests : public QObject
{
  Q_OBJECT
private Q_SLOTS:
  void appSwitcherOpenAfter_inputEvent_tracksOpenState_data();
  void appSwitcherOpenAfter_inputEvent_tracksOpenState();
};
