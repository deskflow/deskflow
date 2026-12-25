/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "platform/OSXDisplayGeometry.h"

#include "base/DirectionTypes.h"

#include <algorithm>
#include <limits>

namespace deskflow::platform::osx {

namespace {

const DisplayRect *findDisplayContaining(const std::vector<DisplayRect> &displays, int32_t x, int32_t y)
{
  for (const auto &d : displays) {
    if (d.contains(x, y)) {
      return &d;
    }
  }
  return nullptr;
}

bool hasDisplayStrictlyLeftAtY(const std::vector<DisplayRect> &displays, const DisplayRect &current, int32_t y)
{
  for (const auto &d : displays) {
    if (&d == &current || d.width <= 0 || d.height <= 0) {
      continue;
    }
    if (y >= d.y && y < d.bottom() && d.x < current.x) {
      return true;
    }
  }
  return false;
}

bool hasDisplayStrictlyRightAtY(const std::vector<DisplayRect> &displays, const DisplayRect &current, int32_t y)
{
  for (const auto &d : displays) {
    if (&d == &current || d.width <= 0 || d.height <= 0) {
      continue;
    }
    if (y >= d.y && y < d.bottom() && d.right() > current.right()) {
      return true;
    }
  }
  return false;
}

bool hasDisplayStrictlyAboveAtX(const std::vector<DisplayRect> &displays, const DisplayRect &current, int32_t x)
{
  for (const auto &d : displays) {
    if (&d == &current || d.width <= 0 || d.height <= 0) {
      continue;
    }
    if (x >= d.x && x < d.right() && d.y < current.y) {
      return true;
    }
  }
  return false;
}

bool hasDisplayStrictlyBelowAtX(const std::vector<DisplayRect> &displays, const DisplayRect &current, int32_t x)
{
  for (const auto &d : displays) {
    if (&d == &current || d.width <= 0 || d.height <= 0) {
      continue;
    }
    if (x >= d.x && x < d.right() && d.bottom() > current.bottom()) {
      return true;
    }
  }
  return false;
}

int32_t clampXIntoDisplay(const DisplayRect &d, int32_t x, int32_t zone)
{
  if (x < d.x) {
    return std::min(d.x + zone, d.right() - 1);
  }
  if (x >= d.right()) {
    return std::max(d.right() - 1 - zone, d.x);
  }
  return x;
}

int32_t clampYIntoDisplay(const DisplayRect &d, int32_t y, int32_t zone)
{
  if (y < d.y) {
    return std::min(d.y + zone, d.bottom() - 1);
  }
  if (y >= d.bottom()) {
    return std::max(d.bottom() - 1 - zone, d.y);
  }
  return y;
}

} // namespace

EdgeProjectionResult projectOuterEdgeMotion(
    const std::vector<DisplayRect> &displays, const DisplayRect &bounds, uint32_t activeSides, int32_t zoneSize,
    int32_t x, int32_t y, int32_t dx, int32_t dy
)
{
  EdgeProjectionResult result{x, y, false};
  if (displays.size() <= 1 || activeSides == 0 || bounds.width <= 0 || bounds.height <= 0) {
    return result;
  }

  const DisplayRect *current = findDisplayContaining(displays, x, y);
  if (current == nullptr) {
    return result;
  }

  const int32_t zone = std::max<int32_t>(zoneSize, 1);
  using enum DirectionMask;

  if ((activeSides & static_cast<uint32_t>(LeftMask)) != 0 && dx < 0 && x < current->x + zone &&
      current->x > bounds.x && !hasDisplayStrictlyLeftAtY(displays, *current, y)) {
    result.x = bounds.x;
    result.projected = true;
  } else if ((activeSides & static_cast<uint32_t>(RightMask)) != 0 && dx > 0 && x >= current->right() - zone &&
             current->right() < bounds.right() && !hasDisplayStrictlyRightAtY(displays, *current, y)) {
    result.x = bounds.right() - 1;
    result.projected = true;
  }

  if ((activeSides & static_cast<uint32_t>(TopMask)) != 0 && dy < 0 && y < current->y + zone &&
      current->y > bounds.y && !hasDisplayStrictlyAboveAtX(displays, *current, x)) {
    result.y = bounds.y;
    result.projected = true;
  } else if ((activeSides & static_cast<uint32_t>(BottomMask)) != 0 && dy > 0 && y >= current->bottom() - zone &&
             current->bottom() < bounds.bottom() && !hasDisplayStrictlyBelowAtX(displays, *current, x)) {
    result.y = bounds.bottom() - 1;
    result.projected = true;
  }

  return result;
}

DisplayPoint
clampEntryPointToDisplays(const std::vector<DisplayRect> &displays, int32_t x, int32_t y, int32_t zoneSize)
{
  if (displays.empty() || findDisplayContaining(displays, x, y) != nullptr) {
    return {x, y};
  }

  const int32_t zone = std::max<int32_t>(zoneSize, 1);

  // 1. Prefer a display whose vertical span covers y (horizontal re-entry from left/right).
  const DisplayRect *bestRow = nullptr;
  int64_t bestRowDist = std::numeric_limits<int64_t>::max();
  for (const auto &d : displays) {
    if (d.width <= 0 || d.height <= 0 || y < d.y || y >= d.bottom()) {
      continue;
    }
    const int64_t dist = (x < d.x) ? static_cast<int64_t>(d.x) - x : static_cast<int64_t>(x) - (d.right() - 1);
    if (dist < bestRowDist) {
      bestRowDist = dist;
      bestRow = &d;
    }
  }
  if (bestRow != nullptr) {
    return {clampXIntoDisplay(*bestRow, x, zone), y};
  }

  // 2. Next prefer a display whose horizontal span covers x (vertical re-entry from top/bottom).
  const DisplayRect *bestCol = nullptr;
  int64_t bestColDist = std::numeric_limits<int64_t>::max();
  for (const auto &d : displays) {
    if (d.width <= 0 || d.height <= 0 || x < d.x || x >= d.right()) {
      continue;
    }
    const int64_t dist = (y < d.y) ? static_cast<int64_t>(d.y) - y : static_cast<int64_t>(y) - (d.bottom() - 1);
    if (dist < bestColDist) {
      bestColDist = dist;
      bestCol = &d;
    }
  }
  if (bestCol != nullptr) {
    return {x, clampYIntoDisplay(*bestCol, y, zone)};
  }

  // 3. Fallback: nearest point on the closest valid display.
  const DisplayRect *nearest = nullptr;
  int64_t bestDistSq = std::numeric_limits<int64_t>::max();
  for (const auto &d : displays) {
    if (d.width <= 0 || d.height <= 0) {
      continue;
    }
    const int64_t cx = std::clamp<int64_t>(x, d.x, d.right() - 1);
    const int64_t cy = std::clamp<int64_t>(y, d.y, d.bottom() - 1);
    const int64_t dx = static_cast<int64_t>(x) - cx;
    const int64_t dy = static_cast<int64_t>(y) - cy;
    const int64_t distSq = dx * dx + dy * dy;
    if (distSq < bestDistSq) {
      bestDistSq = distSq;
      nearest = &d;
    }
  }
  if (nearest == nullptr) {
    return {x, y};
  }
  return {clampXIntoDisplay(*nearest, x, zone), clampYIntoDisplay(*nearest, y, zone)};
}

} // namespace deskflow::platform::osx
