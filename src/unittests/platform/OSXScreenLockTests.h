/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2027 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "base/Log.h"

#include <QTest>

class OSXScreenLockTests : public QObject
{
  Q_OBJECT
private Q_SLOTS:
  void isSessionScreenLocked_nullDictionary_false();
  void isSessionScreenLocked_missingKey_false();
  void isSessionScreenLocked_booleanValues_matchKey();
  void isSessionScreenLocked_numberValues_matchKey();
  void isSessionScreenLocked_unexpectedType_false();
  void shouldSuppressPrimaryMotion_matrix_data();
  void shouldSuppressPrimaryMotion_matrix();

private:
  Log m_log;
};
