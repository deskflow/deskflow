/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "arch/Arch.h"
#include "base/Log.h"

#include <QObject>

class EventQueueTests : public QObject
{
  Q_OBJECT

private Q_SLOTS:
  void initTestCase();
  void dispatchEvent_noHandler_returnsFalse();
  void dispatchEvent_noTypeHandler_dispatchesUnknownHandler();
  void dispatchEvent_handlerRemovesItself_keepsHandlerAliveUntilReturn();
  void waitForReady_loopSignalledBeforeWait_returns();
  void coalescer_consecutiveMatchingEvents_mergesInPlace();
  void coalescer_interveningEvent_preservesStrictOrder();
  void coalescer_returnsFalse_enqueuesSeparately();
  void coalescer_removeCoalescer_stopsMerging();

private:
  Arch m_arch;
  Log m_log;
};
