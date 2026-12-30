/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <cstdint>
#include <vector>

namespace deskflow::platform::osx {

struct DisplayRect
{
  int32_t x = 0;
  int32_t y = 0;
  int32_t width = 0;
  int32_t height = 0;

  int32_t right() const
  {
    return x + width;
  }

  int32_t bottom() const
  {
    return y + height;
  }

  bool contains(int32_t px, int32_t py) const
  {
    return width > 0 && height > 0 && px >= x && px < right() && py >= y && py < bottom();
  }
};

struct DisplayPoint
{
  int32_t x = 0;
  int32_t y = 0;
};

struct EdgeProjectionResult
{
  int32_t x = 0;
  int32_t y = 0;
  bool projected = false;
};

/**
 * @brief Project cursor coordinates when pushing outward against a recessed outer display edge.
 *
 * On macOS with non-rectangular multi-display layouts (for example a narrower laptop display
 * centered beneath a wider external monitor), the recessed display's outer edge lies strictly
 * inside the union bounding box reported to Server. macOS clamps the cursor to that display's
 * edge so Server never sees the cursor reach the union bounding box. When the cursor rests on
 * a true outer edge of its display and receives outward hardware motion delta (dx/dy) along an
 * active linked side, this projects the coordinate onto the corresponding bounding-box edge.
 */
EdgeProjectionResult projectOuterEdgeMotion(
    const std::vector<DisplayRect> &displays, const DisplayRect &bounds, uint32_t activeSides, int32_t zoneSize,
    int32_t x, int32_t y, int32_t dx, int32_t dy
);

/**
 * @brief Clamp a re-entry warp point from dead space inside the union bounding box onto a real display.
 *
 * When returning from a remote client onto a non-rectangular macOS server layout, Server computes
 * an entry coordinate on the union bounding box that may fall outside every active display.
 * This maps such dead-space coordinates onto the nearest display covering the cursor's row or column,
 * inset by zoneSize from the crossed edge so the cursor lands naturally without immediately re-crossing.
 */
DisplayPoint
clampEntryPointToDisplays(const std::vector<DisplayRect> &displays, int32_t x, int32_t y, int32_t zoneSize);

} // namespace deskflow::platform::osx
