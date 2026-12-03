/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "base/Log.h"

#include <QObject>

class ServerProxyTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void initTestCase();
  void handleKeepAliveAlarm_timeout_queuesDisconnectRequest();
  void handleData_incompleteMessage_queuesDisconnectRequest();
  void handleData_bufferedBurst_yieldsBeforeDraining();
  void handleData_smallBatch_drainsWithoutRescheduling_data();
  void handleData_smallBatch_drainsWithoutRescheduling();
  void handleData_continuations_preserveAllMessages();
  void handleData_continuationWithIncompleteMessage_queuesDisconnectRequest();
  void handleData_continuationWithClose_stopsRescheduling();
  void parseHandshakeMessage_protocolError_queuesRefusalRequest();

private:
  Log m_log;
};
