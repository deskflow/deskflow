/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "deskflow/IClipboard.h"

#include <QMetaObject>
#include <atomic>
#include <memory>

namespace deskflow {

class XWaylandClipboard
{
public:
  XWaylandClipboard();
  ~XWaylandClipboard();
  bool takeChanged() { return m_selectionChanged->exchange(false); }
  bool read(IClipboard *target, size_t limit) const;
  bool write(const IClipboard *source) const;

private:
  std::shared_ptr<std::atomic_bool> m_selectionChanged = std::make_shared<std::atomic_bool>(true);
  QMetaObject::Connection m_selectionConnection;
};

} // namespace deskflow
