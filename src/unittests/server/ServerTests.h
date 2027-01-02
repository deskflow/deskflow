/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2027 Deskflow Developers
 * SPDX-FileCopyrightText: (C) 2025 Chris Rizzitello <sithlord48@gmail.com>
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "arch/Arch.h"
#include "base/Log.h"
#include "deskflow/ipc/CoreIpcServer.h"

#include <QTemporaryDir>
#include <QTest>
#include <memory>

class ServerTests : public QObject
{
  Q_OBJECT
private Q_SLOTS:
  void initTestCase();
  void cleanupTestCase();
  void SwitchToComputerInfo_alloc_computer();
  void KeyboardBroadcastInfo_alloc_stateAndComputers();
  void primaryScreenUnlocked_whenOnSecondary_returnsToPrimaryWithoutWarp();
  void primaryScreenUnlocked_cursorInJumpZone_clampsInsideSafeArea();
  void primaryScreenUnlocked_whenAlreadyOnPrimary_isNoOp();
  void primaryScreenUnlocked_whenCursorLockedToSecondary_stillReturnsToPrimary();
  void primaryScreenUnlocked_clearsSavedScreensaverTarget();
  void switchToSecondary_whenPrimaryCannotLeave_staysOnPrimary();

private:
  Arch m_arch;
  Log m_log;
  QTemporaryDir m_tempDir;
  std::unique_ptr<deskflow::core::ipc::CoreIpcServer> m_ipcServer;
};
