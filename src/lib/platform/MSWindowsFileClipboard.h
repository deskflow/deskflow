/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

#include <deque>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

class QTemporaryDir;

class MSWindowsFileClipboard
{
public:
  MSWindowsFileClipboard();
  ~MSWindowsFileClipboard();

  // Call with the Windows clipboard open. Returns no paths for a cut operation.
  static std::vector<std::wstring> paths();
  static std::string read(const std::vector<std::wstring> &paths);

  // Call with the clipboard open and owned by Deskflow. The backing files
  // remain available after the clipboard changes while Explorer finishes a paste.
  bool publish(std::string_view bundle);
  static bool isPublished();

private:
  std::deque<std::unique_ptr<QTemporaryDir>> m_directories;
};
