/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2015 Synergy App Ltd
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QString>

#include <Availability.h>
#include <functional>

#if defined(Q_OS_MACOS) && __MAC_OS_X_VERSION_MAX_ALLOWED >= 270000
#define USING_MAC_OS_27_SDK
#endif

void requestOSXNotificationPermission();
bool isOSXDevelopmentBuild();
bool showOSXNotification(const QString &title, const QString &body);
bool isOSXInterfaceStyleDark();
void forceAppActive();
void macOSNativeHide();
void installQuitHandler(std::function<bool()> shouldQuit);

#ifdef USING_MAC_OS_27_SDK
class QMenu;
class QSystemTrayIcon;

void attachTrayMenuOnDemand(QSystemTrayIcon *trayIcon, QMenu *menu);
#endif
