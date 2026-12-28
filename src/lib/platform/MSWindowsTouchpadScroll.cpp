// SPDX-FileCopyrightText: 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
#include "platform/MSWindowsTouchpadScroll.h"

#include "platform/MSWindowsHook.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace {
// The precision touchpad entry points are missing on older Windows releases.
// Resolve both before changing the default gesture handling of the desk window.
using RegisterWindow = BOOL(WINAPI *)(HWND, BOOL);
using ReadFrame = BOOL(WINAPI *)(UINT32, UINT32 *, POINTER_TOUCH_INFO *);
const auto user32 = GetModuleHandleW(L"user32.dll");
const auto registerWindow = reinterpret_cast<RegisterWindow>(GetProcAddress(user32, "RegisterTouchpadCapableWindow"));
const auto readFrame = reinterpret_cast<ReadFrame>(GetProcAddress(user32, "GetPointerFrameTouchpadInfo"));
constexpr double unitsPerStep = 125.0;
constexpr double axisThreshold = 32.0;
constexpr DWORD timeoutMs = 220;
} // namespace

MSWindowsTouchpadScroll::Delta MSWindowsTouchpadScroll::Motion::update(std::span<const POINTER_TOUCH_INFO> frame)
{
  const POINTER_INFO *a = nullptr, *b = nullptr;
  for (const auto &touch : frame) {
    const auto &p = touch.pointerInfo;
    if ((p.pointerFlags & POINTER_FLAG_CANCELED) || (b && (p.pointerFlags & POINTER_FLAG_INCONTACT))) {
      *this = {};
      return {};
    }
    if (!(p.pointerFlags & POINTER_FLAG_INCONTACT))
      continue;
    if (!a)
      a = &p;
    else
      b = &p;
  }
  if (!b || a->sourceDevice != b->sourceDevice || a->frameId != b->frameId) {
    *this = {};
    return {};
  }
  if (a->pointerId > b->pointerId)
    std::swap(a, b);
  const double x = (double(a->ptHimetricLocation.x) + b->ptHimetricLocation.x) / 2;
  const double y = (double(a->ptHimetricLocation.y) + b->ptHimetricLocation.y) / 2;
  if (!m_tracking || m_device != a->sourceDevice || m_first != a->pointerId || m_second != b->pointerId ||
      a->dwTime - m_time > timeoutMs) {
    *this = {};
    m_tracking = true;
    m_first = a->pointerId;
    m_second = b->pointerId;
    m_device = a->sourceDevice;
    m_frame = a->frameId;
    m_time = a->dwTime;
    m_x = x;
    m_y = y;
    return {};
  }
  if (a->frameId == m_frame)
    return {};
  m_frame = a->frameId;
  m_time = a->dwTime;
  const auto dx = x - m_x;
  const auto dy = y - m_y;
  if (m_axis == Axis::Undecided) {
    if ((std::max)(std::abs(dx), std::abs(dy)) < axisThreshold)
      return {};
    m_axis = std::abs(dy) >= std::abs(dx) ? Axis::Vertical : Axis::Horizontal;
  }
  m_x = x;
  m_y = y;
  const double delta = m_axis == Axis::Vertical ? dy : -dx;
  if (std::abs(delta) > 1500) {
    m_remainder = 0;
    return {};
  }
  if (delta * m_remainder < 0 && std::abs(delta) > 10)
    m_remainder = 0;
  m_remainder += delta;
  // Whole detents survive clients that divide each protocol delta by 120.
  const auto steps = static_cast<int>(m_remainder / unitsPerStep);
  m_remainder -= steps * unitsPerStep;
  const int wheel = std::clamp(steps, -5, 5) * WHEEL_DELTA;
  return m_axis == Axis::Vertical ? Delta{0, wheel} : Delta{wheel, 0};
}

MSWindowsTouchpadScroll::~MSWindowsTouchpadScroll()
{
  stop();
}

bool MSWindowsTouchpadScroll::start(HWND window, DWORD target)
{
  stop();
  if (!window || !target || GetWindowLongPtrW(window, GWLP_USERDATA) || !registerWindow || !readFrame ||
      !registerWindow(window, TRUE))
    return false;
  // Only the private primary desk window uses this slot.
  SetLastError(ERROR_SUCCESS);
  if (!SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this)) && GetLastError() != ERROR_SUCCESS) {
    registerWindow(window, FALSE);
    return false;
  }
  m_window = window;
  m_target = target;
  return true;
}

void MSWindowsTouchpadScroll::stop()
{
  if (m_window) {
    SetWindowLongPtrW(m_window, GWLP_USERDATA, 0);
    registerWindow(m_window, FALSE);
    m_window = nullptr;
  }
  m_motion = {};
}

bool MSWindowsTouchpadScroll::handle(UINT message, WPARAM param)
{
  if (message == WM_POINTERCAPTURECHANGED || message == WM_KILLFOCUS)
    m_motion = {};
  if (!m_window || (message != WM_POINTERDOWN && message != WM_POINTERUPDATE && message != WM_POINTERUP))
    return false;
  const UINT32 id = GET_POINTERID_WPARAM(param);
  POINTER_INFO pointer{};
  if (!GetPointerInfo(id, &pointer) || pointer.pointerType != PT_TOUCHPAD)
    return false;
  std::array<POINTER_TOUCH_INFO, 12> frame{};
  UINT32 size = static_cast<UINT32>(frame.size());
  if (!readFrame(id, &size, frame.data()) || size > frame.size()) {
    m_motion = {};
    return true;
  }
  const auto delta = m_motion.update(std::span(frame).first(size));
  // Consume the complete touchpad frame once. DefWindowProc would also turn
  // the contacts into wheel messages and could scroll the client twice.
  // The frame ID filters duplicates without discarding the swipe controller's messages.
  if (delta.x || delta.y)
    PostThreadMessage(
        m_target, DESKFLOW_MSG_TOUCHPAD_SCROLL, static_cast<WPARAM>(delta.y), static_cast<LPARAM>(delta.x)
    );
  return true;
}
