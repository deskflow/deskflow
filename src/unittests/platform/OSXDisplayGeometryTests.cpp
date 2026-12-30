/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "OSXDisplayGeometryTests.h"

#include "base/DirectionTypes.h"
#include "platform/OSXDisplayGeometry.h"

using deskflow::platform::osx::clampEntryPointToDisplays;
using deskflow::platform::osx::DisplayRect;
using deskflow::platform::osx::projectOuterEdgeMotion;

void OSXDisplayGeometryTests::singleDisplayNeverProjects()
{
  const std::vector<DisplayRect> displays = {{0, 0, 1512, 982}};
  const DisplayRect bounds{0, 0, 1512, 982};
  const auto leftMask = static_cast<uint32_t>(DirectionMask::LeftMask);

  const auto res = projectOuterEdgeMotion(displays, bounds, leftMask, 1, 0, 400, -5, 0);
  QVERIFY(!res.projected);
  QCOMPARE(res.x, 0);
  QCOMPARE(res.y, 400);
}

void OSXDisplayGeometryTests::stackedAsymmetricLeftEdgeProjectsOutwardPush()
{
  // Upper 2560x1440 external monitor centered over lower 1512x982 MacBook display
  const std::vector<DisplayRect> displays = {
      {-487, -1440, 2560, 1440},
      {0, 0, 1512, 982},
  };
  const DisplayRect bounds{-487, -1440, 2560, 2422};
  const auto leftMask = static_cast<uint32_t>(DirectionMask::LeftMask);
  const auto rightMask = static_cast<uint32_t>(DirectionMask::RightMask);

  // Pushing left on the lower display's outer left edge projects to bounds.x (-487)
  const auto crossed = projectOuterEdgeMotion(displays, bounds, leftMask, 1, 0, 500, -4, 0);
  QVERIFY(crossed.projected);
  QCOMPARE(crossed.x, -487);
  QCOMPARE(crossed.y, 500);

  // Sliding vertically along the edge without leftward delta does NOT project
  const auto verticalSlide = projectOuterEdgeMotion(displays, bounds, leftMask, 1, 0, 500, 0, -6);
  QVERIFY(!verticalSlide.projected);

  // Moving inward (rightward) from the edge does NOT project
  const auto inward = projectOuterEdgeMotion(displays, bounds, leftMask, 1, 0, 500, 3, 0);
  QVERIFY(!inward.projected);

  // Disabled LeftMask does NOT project
  const auto disabledSide = projectOuterEdgeMotion(displays, bounds, rightMask, 1, 0, 500, -4, 0);
  QVERIFY(!disabledSide.projected);

  // Upper monitor is already at bounds.x (-487): normal server path handles it, no projection needed
  const auto upperEdge = projectOuterEdgeMotion(displays, bounds, leftMask, 1, -487, -700, -4, 0);
  QVERIFY(!upperEdge.projected);
  QCOMPARE(upperEdge.x, -487);
}

void OSXDisplayGeometryTests::stackedAsymmetricRightEdgeProjectsOutwardPush()
{
  const std::vector<DisplayRect> displays = {
      {-487, -1440, 2560, 1440},
      {0, 0, 1512, 982},
  };
  const DisplayRect bounds{-487, -1440, 2560, 2422};
  const auto rightMask = static_cast<uint32_t>(DirectionMask::RightMask);

  const auto crossed = projectOuterEdgeMotion(displays, bounds, rightMask, 1, 1511, 400, 5, 0);
  QVERIFY(crossed.projected);
  QCOMPARE(crossed.x, 2072);
  QCOMPARE(crossed.y, 400);
}

void OSXDisplayGeometryTests::recessedTopAndBottomEdgesProject()
{
  // Left monitor taller than right monitor: right monitor has recessed top & bottom edges
  const std::vector<DisplayRect> displays = {
      {0, 0, 1920, 1200},
      {1920, 150, 1440, 900},
  };
  const DisplayRect bounds{0, 0, 3360, 1200};
  const auto topMask = static_cast<uint32_t>(DirectionMask::TopMask);
  const auto bottomMask = static_cast<uint32_t>(DirectionMask::BottomMask);

  const auto topCross = projectOuterEdgeMotion(displays, bounds, topMask, 1, 2500, 150, 0, -3);
  QVERIFY(topCross.projected);
  QCOMPARE(topCross.x, 2500);
  QCOMPARE(topCross.y, 0);

  const auto bottomCross = projectOuterEdgeMotion(displays, bounds, bottomMask, 1, 2500, 1049, 0, 3);
  QVERIFY(bottomCross.projected);
  QCOMPARE(bottomCross.x, 2500);
  QCOMPARE(bottomCross.y, 1199);
}

void OSXDisplayGeometryTests::sideBySideInteriorSeamDoesNotProject()
{
  const std::vector<DisplayRect> displays = {
      {-1920, 0, 1920, 1080},
      {0, 0, 1512, 982},
  };
  const DisplayRect bounds{-1920, 0, 3432, 1080};
  const auto leftMask = static_cast<uint32_t>(DirectionMask::LeftMask);

  // Pushing left across the interior seam between right and left local displays MUST NOT project
  const auto seam = projectOuterEdgeMotion(displays, bounds, leftMask, 1, 0, 500, -4, 0);
  QVERIFY(!seam.projected);
  QCOMPARE(seam.x, 0);
}

void OSXDisplayGeometryTests::uShapedGapDoesNotSkipLocalDisplay()
{
  // Three displays with a local display further left at the same y band
  const std::vector<DisplayRect> displays = {
      {-2000, 0, 1000, 1000},
      {-1000, -800, 1000, 800},
      {0, 0, 1000, 1000},
  };
  const DisplayRect bounds{-2000, -800, 3000, 1800};
  const auto leftMask = static_cast<uint32_t>(DirectionMask::LeftMask);

  // Pushing left from x=0, y=500 faces another local display at [-2000, -1000): must not jump past it
  const auto res = projectOuterEdgeMotion(displays, bounds, leftMask, 1, 0, 500, -4, 0);
  QVERIFY(!res.projected);
}

void OSXDisplayGeometryTests::clampEntryPointFromDeadSpace()
{
  const std::vector<DisplayRect> displays = {
      {-487, -1440, 2560, 1440},
      {0, 0, 1512, 982},
  };

  // Re-entering from left at lower MacBook y=500 (dead space x=-486) clamps just inside MacBook left edge
  const auto lowerLeft = clampEntryPointToDisplays(displays, -486, 500, 1);
  QCOMPARE(lowerLeft.x, 1);
  QCOMPARE(lowerLeft.y, 500);

  // Re-entering from left at upper monitor y=-700 is already inside upper display: unchanged
  const auto upperLeft = clampEntryPointToDisplays(displays, -486, -700, 1);
  QCOMPARE(upperLeft.x, -486);
  QCOMPARE(upperLeft.y, -700);

  // Re-entering from right at lower MacBook y=500 (dead space x=2071) clamps just inside MacBook right edge
  const auto lowerRight = clampEntryPointToDisplays(displays, 2071, 500, 1);
  QCOMPARE(lowerRight.x, 1510);
  QCOMPARE(lowerRight.y, 500);
}

QTEST_MAIN(OSXDisplayGeometryTests)
