/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "deskflow/FileClipboard.h"

#include <cstdint>
#include <utility>

namespace deskflow::fileClipboard {
namespace {

constexpr std::string_view kMagic = "DFC1";
constexpr size_t kFileHeaderBytes = 6;

void appendLittleEndian(std::string &bytes, uint32_t value, size_t count)
{
  for (size_t i = 0; i < count; ++i) {
    bytes.push_back(static_cast<char>(value & 0xff));
    value >>= 8;
  }
}

uint32_t takeLittleEndian(std::string_view &bytes, size_t count)
{
  uint32_t value = 0;
  for (size_t i = 0; i < count; ++i)
    value |= static_cast<uint32_t>(static_cast<unsigned char>(bytes[i])) << (i * 8);
  bytes.remove_prefix(count);
  return value;
}

} // namespace

bool isSafeName(std::u16string_view name)
{
  if (name.empty() || name.size() > kMaxNameLength || name.back() == u'.' || name.back() == u' ')
    return false;

  for (size_t i = 0; i < name.size(); ++i) {
    const char16_t c = name[i];
    if (c < 0x20 || std::u16string_view(u"<>:\"/\\|?*").find(c) != std::u16string_view::npos)
      return false;
    if (c >= 0xd800 && c <= 0xdbff) {
      if (++i == name.size() || name[i] < 0xdc00 || name[i] > 0xdfff)
        return false;
    } else if (c >= 0xdc00 && c <= 0xdfff) {
      return false;
    }
  }

  const auto stem = name.substr(0, name.find(u'.'));
  // Win32 device names are special even when followed by an extension.
  auto last = stem.find_last_not_of(u' ');
  const auto trimmed = stem.substr(0, last == std::u16string_view::npos ? 0 : last + 1);
  std::u16string device;
  for (const char16_t c : trimmed)
    device.push_back(c >= u'a' && c <= u'z' ? c - u'a' + u'A' : c);
  if (device == u"CON" || device == u"PRN" || device == u"AUX" || device == u"NUL" || device == u"CONIN$" ||
      device == u"CONOUT$")
    return false;
  return !(device.size() == 4 && (device.starts_with(u"COM") || device.starts_with(u"LPT")) &&
           std::u16string_view(u"123456789\u00b9\u00b2\u00b3").find(device.back()) != std::u16string_view::npos);
}

std::string encode(const std::vector<FileView> &files)
{
  if (files.empty() || files.size() > kMaxFiles)
    return {};

  size_t totalBytes = kMagic.size() + 2;
  for (const auto &file : files) {
    if (!isSafeName(file.name) || file.contents.size() > kMaxBundleBytes)
      return {};
    totalBytes += kFileHeaderBytes + file.name.size() * 2 + file.contents.size();
    if (totalBytes > kMaxBundleBytes)
      return {};
  }

  std::string bytes(kMagic);
  bytes.reserve(totalBytes);
  appendLittleEndian(bytes, static_cast<uint32_t>(files.size()), 2);
  for (const auto &file : files) {
    appendLittleEndian(bytes, static_cast<uint32_t>(file.name.size()), 2);
    appendLittleEndian(bytes, static_cast<uint32_t>(file.contents.size()), 4);
    for (const char16_t c : file.name)
      appendLittleEndian(bytes, c, 2);
    bytes.append(file.contents);
  }
  return bytes;
}

std::optional<std::vector<FileView>> decode(std::string_view bytes)
{
  if (bytes.size() < kMagic.size() + 2 || bytes.size() > kMaxBundleBytes || !bytes.starts_with(kMagic))
    return std::nullopt;
  bytes.remove_prefix(kMagic.size());
  const auto count = takeLittleEndian(bytes, 2);
  if (count == 0 || count > kMaxFiles)
    return std::nullopt;

  std::vector<FileView> files;
  files.reserve(count);
  for (uint32_t i = 0; i < count; ++i) {
    if (bytes.size() < kFileHeaderBytes)
      return std::nullopt;
    const auto nameLength = takeLittleEndian(bytes, 2);
    const auto contentLength = takeLittleEndian(bytes, 4);
    if (nameLength == 0 || nameLength > kMaxNameLength || nameLength * 2 > bytes.size() ||
        contentLength > bytes.size() - nameLength * 2)
      return std::nullopt;

    std::u16string name;
    name.reserve(nameLength);
    for (uint32_t j = 0; j < nameLength; ++j)
      name.push_back(static_cast<char16_t>(takeLittleEndian(bytes, 2)));
    if (!isSafeName(name))
      return std::nullopt;
    files.push_back({std::move(name), bytes.substr(0, contentLength)});
    bytes.remove_prefix(contentLength);
  }
  if (!bytes.empty())
    return std::nullopt;
  return files;
}

} // namespace deskflow::fileClipboard
