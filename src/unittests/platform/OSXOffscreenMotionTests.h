/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2027 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "base/Log.h"

#include <QTest>

class OSXOffscreenMotionTests : public QObject
{
  Q_OBJECT
private Q_SLOTS:
  void rawDelta_passedThroughAndClearsSyntheticAnchor();
  void zeroDelta_firstEventAnchorsWithoutEmitting();
  void zeroDelta_subsequentEventsEmitPositionDeltas();
  void zeroDelta_stationaryEventEmitsNothing();
  void zeroDelta_fractionalMovesAccumulateWithoutDrift();
  void zeroDelta_afterStateResetReanchorsCleanly();
  void zeroDelta_nonFinitePositionIgnored();
  void cgEvent_syntheticMouseMoveHasZeroRawDeltaAndValidLocation();

private:
  Log m_log;
};
