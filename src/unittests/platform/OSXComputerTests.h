/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "base/Log.h"

#include <QTest>

class OSXComputerTests : public QObject
{
  Q_OBJECT
private Q_SLOTS:
  void appSwitcherOpenAfter_inputEvent_tracksOpenState_data();
  void appSwitcherOpenAfter_inputEvent_tracksOpenState();
  void rehideCursorWith_shownByMacOS_hidesAgain();
  void rehideCursorWith_away_keepsHideCount();
  void rehideCursorWith_returnedBefore_leavesCursorShown();
  void rehideCursorWith_returnedBetweenShowAndHide_leavesCursorShown();
  void rehideCursorWith_hideRefused_reportsVisible();
  void parkPointOnEdge_oneDisplay_middleOfRightEdge();
  void parkPointOnEdge_externalOnRight_externalRightEdge();
  void parkPointOnEdge_externalOnLeft_mainRightEdge();
  void parkPointOnEdge_dockOnRight_middleOfBottomEdge();
  void parkPointOnEdge_dockOnRightExternalBelow_externalBottomEdge();
  void parkPointOnEdge_noDisplays_fallback();
  void isUnknownWarp_largeDeltaWhileExpected_true();
  void isUnknownWarp_mouseDeltaWhileExpected_false();
  void isUnknownWarp_largeDeltaAfterExpected_false();

private:
  Log m_log;
};
