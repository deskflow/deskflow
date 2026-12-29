/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QTest>

class PortalReconnectTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void repeatedFailures_backOffUntilCapped();
  void successfulSession_resetsDelay();
  void replacingPendingAttempt_onlyRunsLatest();
  void destruction_cancelsPendingAttempt();
  void screenSaverInactive_expeditesSingleRetry();
};
