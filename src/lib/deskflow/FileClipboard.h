/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace deskflow::fileClipboard {

// Limit the total size, including the wire headers. A file list is one
// clipboard update, so a selection that exceeds either limit is skipped.
inline constexpr size_t kMaxBundleBytes = 16 * 1024 * 1024;
inline constexpr size_t kMaxFiles = 32;
inline constexpr size_t kMaxNameLength = 255;

struct FileView
{
  std::u16string name;
  std::string_view contents;
};

// Wire layout (little endian): magic, u16 file count, then for each file:
// u16 filename length (UTF-16 code units), u32 content length, name, contents.
std::string encode(const std::vector<FileView> &files);
// The returned contents refer to the input buffer.
std::optional<std::vector<FileView>> decode(std::string_view bytes);
bool isSafeName(std::u16string_view name);

} // namespace deskflow::fileClipboard
