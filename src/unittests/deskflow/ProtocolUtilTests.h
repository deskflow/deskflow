/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "base/Log.h"

#include <QTest>

class ProtocolUtilTests : public QObject
{
  Q_OBJECT
private Q_SLOTS:
  void initTestCase();
  void emptyFormatWritesNothing();
  void writeAndReadIntegers();
  void writeAndReadLiteralPercent();
  void writeAndReadIntegerVectors();
  void writeAndReadStringsAndRawBytes();
  void writeStackAndHeapBoundaryPayloads();

private:
  Log m_log;
};
