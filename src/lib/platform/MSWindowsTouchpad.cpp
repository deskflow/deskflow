// SPDX-FileCopyrightText: 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
#include "platform/MSWindowsTouchpad.h"

#include "base/Log.h"
#include "platform/MSWindowsHook.h"

namespace {
constexpr UINT_PTR focusTimer = 1;
constexpr UINT focusIntervalMs = 70;
constexpr ULONGLONG retryDelayMs = 650;
constexpr int radius = 24;
constexpr int width = 2 * radius + 1;

bool enabled(const wchar_t *name)
{
  wchar_t value[2]{};
  return GetEnvironmentVariableW(name, value, 2) == 1 && value[0] == L'1';
}

bool ownsFocus(HWND window)
{
  DWORD pid = 0;
  return window && GetWindowThreadProcessId(window, &pid) && pid == GetCurrentProcessId();
}
} // namespace

MSWindowsTouchpad::~MSWindowsTouchpad()
{
  stop();
}

void MSWindowsTouchpad::start(DWORD target, ATOM windowClass, HINSTANCE instance, int x, int y)
{
  const bool swipes = enabled(L"DESKFLOW_MAC_SWIPES");
  const bool scroll = enabled(L"DESKFLOW_TOUCHPAD_SCROLL");
  if ((!scroll && !swipes) || !target || !ownsFocus(GetForegroundWindow()))
    return;

  if (swipes) {
    // Use a new, transparent foreground window on each crossing. It must
    // remain independent of the non-activating scroll target below.
    m_receiver = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_TRANSPARENT, L"STATIC", L"", WS_POPUP, x, y, 1, 1, nullptr, nullptr,
        instance, nullptr
    );
    if (m_receiver && SetLayeredWindowAttributes(m_receiver, 0, 0, LWA_ALPHA)) {
      ShowWindow(m_receiver, SW_SHOWNOACTIVATE);
      SetForegroundWindow(m_receiver);
      SetFocus(m_receiver);
      if (m_swipes.start([target](MSWindowsSwipes::Swipe swipe) {
            using Profile = MSWindowsSwipes::Profile;
            const auto action =
                MSWindowsSwipes::map(swipe.direction, swipe.fingers == 4 ? Profile::Browser : Profile::Desktop);
            PostThreadMessage(target, DESKFLOW_MSG_SWIPE, static_cast<WPARAM>(action), 0);
          })) {
        SetTimer(m_receiver, focusTimer, focusIntervalMs, nullptr);
      } else {
        stop();
      }
    } else {
      stop();
    }
    if (!m_receiver)
      LOG_DEBUG("Windows touchpad swipe capture unavailable");
  }

  if (scroll) {
    // Allow for jitter around the parked pointer. Never activate on a tap.
    m_scrollTarget = CreateWindowExW(
        WS_EX_TOOLWINDOW | WS_EX_LAYERED | WS_EX_NOACTIVATE, MAKEINTATOM(windowClass), L"", WS_POPUP, x - radius,
        y - radius, width, width, nullptr, nullptr, instance, nullptr
    );
    if (!m_scrollTarget || !SetLayeredWindowAttributes(m_scrollTarget, 0, 1, LWA_ALPHA) ||
        !m_scroll.start(m_scrollTarget, target) ||
        !SetWindowPos(
            m_scrollTarget, HWND_TOPMOST, x - radius, y - radius, width, width, SWP_NOACTIVATE | SWP_SHOWWINDOW
        )) {
      m_scroll.stop();
      if (m_scrollTarget)
        DestroyWindow(m_scrollTarget);
      m_scrollTarget = nullptr;
      LOG_DEBUG("Windows touchpad scrolling unavailable");
    }
  }
}

void MSWindowsTouchpad::stop()
{
  if (m_receiver)
    KillTimer(m_receiver, focusTimer);
  m_swipes.stop();
  m_scroll.stop();
  if (m_scrollTarget)
    DestroyWindow(m_scrollTarget);
  if (m_receiver)
    DestroyWindow(m_receiver);
  m_receiver = m_scrollTarget = nullptr;
  m_attempts = 0;
  m_nextAttempt = 0;
}

bool MSWindowsTouchpad::handle(const MSG &message)
{
  if (!m_receiver)
    return false;
  if (message.message == WM_POINTERDOWN)
    m_attempts = 0;
  if (message.hwnd != m_receiver || message.message != WM_TIMER || message.wParam != focusTimer)
    return false;

  // The shell may briefly regain focus as the gesture starts. Allow at
  // most two attempts per contact, and never wait on a hung application.
  const auto now = GetTickCount64();
  const HWND foreground = GetForegroundWindow();
  if (m_attempts >= 2 || now < m_nextAttempt || ownsFocus(foreground) || !IsWindowVisible(m_receiver) ||
      !IsWindowEnabled(m_receiver) || IsIconic(m_receiver))
    return true;
  ++m_attempts;
  m_nextAttempt = now + retryDelayMs;
  if (foreground && IsHungAppWindow(foreground))
    return true;
  const DWORD self = GetCurrentThreadId();
  const DWORD other = foreground ? GetWindowThreadProcessId(foreground, nullptr) : 0;
  const bool joined = other && other != self && AttachThreadInput(self, other, TRUE);
  if (GetForegroundWindow() == foreground)
    SetForegroundWindow(m_receiver);
  if (joined)
    AttachThreadInput(self, other, FALSE);
  return true;
}
