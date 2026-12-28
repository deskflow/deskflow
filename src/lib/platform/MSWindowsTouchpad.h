// SPDX-FileCopyrightText: 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
#pragma once

#include "platform/MSWindowsSwipes.h"
#include "platform/MSWindowsTouchpadScroll.h"

// Owned by the desktop message thread. Windows routes global swipes to the
// foreground process and two-finger frames to the window under the pointer.
class MSWindowsTouchpad
{
public:
  ~MSWindowsTouchpad();
  void start(DWORD target, ATOM windowClass, HINSTANCE instance, int x, int y);
  void stop();
  bool active() const
  {
    return m_receiver || m_scrollTarget;
  }
  bool handle(const MSG &message);

private:
  HWND m_receiver = nullptr;
  HWND m_scrollTarget = nullptr;
  MSWindowsSwipes m_swipes;
  MSWindowsTouchpadScroll m_scroll;
  unsigned m_attempts = 0;
  ULONGLONG m_nextAttempt = 0;
};
