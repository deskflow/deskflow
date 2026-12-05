/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <QStringList>

#include <string>
#include <string_view>

namespace deskflow::clipboardFiles {

std::string pack(const QStringList &paths);
QStringList stage(std::string_view data);
std::string fromUriList(std::string_view data, bool gnome = false);
std::string toUriList(std::string_view data, bool gnome = false);

} // namespace deskflow::clipboardFiles
