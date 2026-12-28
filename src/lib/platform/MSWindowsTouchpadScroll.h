// SPDX-FileCopyrightText: 2026 Deskflow Developers
// SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
#pragma once

#include <Windows.h>
#include <span>

class MSWindowsTouchpadScroll
{
public:
  struct Delta
  {
    int x = 0;
    int y = 0;
  };

  // One instance for each primary desktop. Coordinates are in HIMETRIC units.
  class Motion
  {
  public:
    Delta update(std::span<const POINTER_TOUCH_INFO> frame);

  private:
    enum class Axis
    {
      Undecided,
      Horizontal,
      Vertical
    };
    Axis m_axis = Axis::Undecided;
    bool m_tracking = false;
    UINT32 m_frame = 0;
    DWORD m_time = 0;
    HANDLE m_device = nullptr;
    UINT32 m_first = 0, m_second = 0;
    double m_x = 0, m_y = 0, m_remainder = 0;
  };

  MSWindowsTouchpadScroll() = default;
  MSWindowsTouchpadScroll(const MSWindowsTouchpadScroll &) = delete;
  MSWindowsTouchpadScroll &operator=(const MSWindowsTouchpadScroll &) = delete;
  ~MSWindowsTouchpadScroll();
  bool start(HWND window, DWORD target);
  void stop();
  bool handle(UINT message, WPARAM param);

private:
  HWND m_window = nullptr;
  DWORD m_target = 0;
  Motion m_motion;
};
