/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "platform/MSWindowsFileClipboard.h"

#include "deskflow/FileClipboard.h"

#include <QDir>
#include <QFile>
#include <QStandardPaths>
#include <QTemporaryDir>

#include <objidl.h>
#include <shellapi.h>
#include <shlobj.h>

#include <cstring>
#include <utility>

namespace {

using namespace deskflow::fileClipboard;

constexpr auto kDropEffectFormat = L"Preferred DropEffect";
constexpr size_t kRetainedSelections = 4;

struct FileHandleCloser
{
  void operator()(HANDLE handle) const { CloseHandle(handle); }
};

bool isCopyOperation()
{
  const auto format = RegisterClipboardFormatW(kDropEffectFormat);
  if (!format || !IsClipboardFormatAvailable(format))
    return true;
  const HGLOBAL data = GetClipboardData(format);
  if (!data || GlobalSize(data) < sizeof(DWORD))
    return false;
  const auto *effect = static_cast<const DWORD *>(GlobalLock(data));
  if (!effect)
    return false;
  const bool copy = (*effect & DROPEFFECT_COPY) != 0 && (*effect & DROPEFFECT_MOVE) == 0;
  GlobalUnlock(data);
  return copy;
}

bool writeClipboardData(UINT format, const void *bytes, size_t size)
{
  const HGLOBAL data = GlobalAlloc(GMEM_MOVEABLE, size);
  if (!data)
    return false;
  void *memory = GlobalLock(data);
  if (memory) {
    std::memcpy(memory, bytes, size);
    GlobalUnlock(data);
    if (SetClipboardData(format, data))
      return true;
  }
  GlobalFree(data);
  return false;
}

bool isFixedDrivePath(const std::wstring &path)
{
  if (path.size() < 4 || path[1] != L':' || path[2] != L'\\' || path.find(L':', 2) != std::wstring::npos)
    return false;
  const auto drive = path.substr(0, 3);
  return GetDriveTypeW(drive.c_str()) == DRIVE_FIXED;
}

} // namespace

MSWindowsFileClipboard::MSWindowsFileClipboard() = default;
MSWindowsFileClipboard::~MSWindowsFileClipboard() = default;

std::vector<std::wstring> MSWindowsFileClipboard::paths()
{
  if (!IsClipboardFormatAvailable(CF_HDROP) || !isCopyOperation())
    return {};
  const auto drop = static_cast<HDROP>(GetClipboardData(CF_HDROP));
  if (!drop)
    return {};
  const UINT count = DragQueryFileW(drop, 0xffffffff, nullptr, 0);
  if (count == 0 || count > kMaxFiles)
    return {};

  std::vector<std::wstring> result;
  result.reserve(count);
  for (UINT index = 0; index < count; ++index) {
    const UINT length = DragQueryFileW(drop, index, nullptr, 0);
    if (length == 0 || length >= 32767)
      return {};
    std::wstring path(length + 1, L'\0');
    if (DragQueryFileW(drop, index, path.data(), length + 1) != length)
      return {};
    path.resize(length);
    result.push_back(std::move(path));
  }
  return result;
}

std::string MSWindowsFileClipboard::read(const std::vector<std::wstring> &paths)
{
  if (paths.empty() || paths.size() > kMaxFiles)
    return {};

  std::vector<std::string> contents;
  std::vector<FileView> files;
  contents.reserve(paths.size());
  files.reserve(paths.size());
  size_t remaining = kMaxBundleBytes - 6; // DFC1 header and file count

  for (const auto &path : paths) {
    if (!isFixedDrivePath(path))
      return {};
    const auto basename = path.substr(path.find_last_of(L'\\') + 1);
    std::u16string name(basename.begin(), basename.end());
    const auto headerSize = 6 + name.size() * 2;
    if (!isSafeName(name) || headerSize > remaining)
      return {};
    remaining -= headerSize;

    const DWORD attrs = GetFileAttributesW(path.c_str());
    constexpr DWORD rejected = FILE_ATTRIBUTE_DIRECTORY | FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_OFFLINE;
    if (attrs == INVALID_FILE_ATTRIBUTES || (attrs & rejected))
      return {};
    const auto handle = CreateFileW(
        path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
        FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_SEQUENTIAL_SCAN, nullptr
    );
    if (handle == INVALID_HANDLE_VALUE)
      return {};
    const std::unique_ptr<void, FileHandleCloser> owned(handle);
    BY_HANDLE_FILE_INFORMATION info{};
    LARGE_INTEGER size{};
    if (GetFileType(handle) != FILE_TYPE_DISK || !GetFileInformationByHandle(handle, &info) ||
        (info.dwFileAttributes & rejected) || !GetFileSizeEx(handle, &size) || size.QuadPart < 0 ||
        static_cast<unsigned long long>(size.QuadPart) > remaining)
      return {};

    auto &bytes = contents.emplace_back(static_cast<size_t>(size.QuadPart), '\0');
    if (!bytes.empty()) {
      DWORD bytesRead = 0;
      if (!ReadFile(handle, bytes.data(), static_cast<DWORD>(bytes.size()), &bytesRead, nullptr) ||
          bytesRead != bytes.size())
        return {};
    }
    remaining -= bytes.size();
    files.push_back({std::move(name), bytes});
  }
  return encode(files);
}

bool MSWindowsFileClipboard::publish(std::string_view bundle)
{
  const auto files = decode(bundle);
  if (!files)
    return false;

  const auto localData = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
  if (localData.isEmpty())
    return false;
  const auto cache = localData + QStringLiteral("/file-clipboard");
  if (!QDir().mkpath(cache))
    return false;
  auto directory = std::make_unique<QTemporaryDir>(cache + QStringLiteral("/paste-XXXXXX"));
  if (!directory->isValid())
    return false;

  std::wstring dropPaths;
  for (const auto &entry : *files) {
    const auto path = directory->filePath(QString::fromStdU16String(entry.name));
    // NewOnly also rejects collisions between names that differ only by case.
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::NewOnly) ||
        file.write(entry.contents.data(), static_cast<qint64>(entry.contents.size())) !=
            static_cast<qint64>(entry.contents.size()) ||
        !file.flush())
      return false;
    dropPaths.append(QDir::toNativeSeparators(path).toStdWString());
    dropPaths.push_back(L'\0');
  }
  dropPaths.push_back(L'\0');

  DROPFILES header{};
  header.pFiles = sizeof(header);
  header.fWide = TRUE;
  std::string buffer(sizeof(header) + dropPaths.size() * sizeof(wchar_t), '\0');
  std::memcpy(buffer.data(), &header, sizeof(header));
  std::memcpy(buffer.data() + sizeof(header), dropPaths.data(), dropPaths.size() * sizeof(wchar_t));

  const DWORD copyEffect = DROPEFFECT_COPY;
  const auto format = RegisterClipboardFormatW(kDropEffectFormat);
  if (!format || !writeClipboardData(format, &copyEffect, sizeof(copyEffect)) ||
      !writeClipboardData(CF_HDROP, buffer.data(), buffer.size()))
    return false;

  m_directories.push_back(std::move(directory));
  if (m_directories.size() > kRetainedSelections)
    m_directories.pop_front();
  return true;
}

bool MSWindowsFileClipboard::isPublished()
{
  return IsClipboardFormatAvailable(CF_HDROP) != FALSE;
}
