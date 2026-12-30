/*
 Copyright (C) 2026 Sebastian Schneiderbauer

 This file is part of Twite, a fork of TrenchBroom.

 Twite is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 Twite is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with Twite. If not, see <http://www.gnu.org/licenses/>.
 */

#include "paint/PaintMask.h"

#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::paint
{

TEST_CASE("PaintMask")
{
  const auto corner = merge(PaintMask{{1, 1, 2, 1}}, PaintMask{{1, 1, 1, 3}});

  SECTION("contains")
  {
    CHECK(PaintMask{}.empty());
    CHECK(PaintMask{{2, 2, 0, 5}} == PaintMask{});
    CHECK(!PaintMask{}.contains(0, 0));

    CHECK(corner.bounds() == PaintRect{1, 1, 2, 3});
    CHECK(!corner.isRect());
    CHECK(corner.contains(2, 1));
    CHECK(corner.contains(1, 3));
    CHECK(!corner.contains(2, 2));
    CHECK(!corner.contains(0, 0));
  }

  SECTION("has the smallest bounds")
  {
    const auto isInside = [](const int x, const int y) {
      return x >= 2 && x < 4 && y == 1;
    };
    const auto mask = PaintMask{{0, 0, 8, 8}, isInside};
    CHECK(mask == PaintMask{{2, 1, 2, 1}});
    CHECK(mask.isRect());
    CHECK(PaintMask{{0, 0, 2, 2}, isInside}.empty());
  }

  SECTION("merge")
  {
    CHECK(merge(PaintMask{}, corner) == corner);
    CHECK(merge(corner, PaintMask{}) == corner);
    CHECK(merge(PaintMask{{0, 0, 1, 2}}, PaintMask{{1, 0, 1, 2}}).isRect());

    // They don't have to touch each other
    const auto apart = merge(PaintMask{{0, 0, 1, 1}}, PaintMask{{4, 0, 1, 1}});
    CHECK(apart.bounds() == PaintRect{0, 0, 5, 1});
    CHECK(!apart.contains(2, 0));
  }

  SECTION("translated")
  {
    const auto moved = corner.translated(3, -1);
    CHECK(moved.bounds() == PaintRect{4, 0, 2, 3});
    CHECK(moved.contains(5, 0));
    CHECK(!moved.contains(5, 1));
    CHECK(moved.hasSameShape(corner));
    CHECK(moved != corner);
    CHECK(!moved.hasSameShape(PaintMask{{1, 1, 2, 3}}));
  }

  SECTION("clampMask")
  {
    const auto bounds = PaintRect{0, 0, 4, 4};
    CHECK(clampMask(corner, bounds, true) == corner);
    CHECK(clampMask(PaintMask{{3, 0, 2, 1}}, bounds, false) == PaintMask{{3, 0, 1, 1}});
    CHECK(clampMask(PaintMask{{5, 0, 2, 1}}, bounds, false).empty());
    CHECK(
      clampMask(PaintMask{{3, 0, 2, 1}}, bounds, true)
      == merge(PaintMask{{3, 0, 1, 1}}, PaintMask{{0, 0, 1, 1}}));
    CHECK(clampMask(PaintMask{{-3, -3, 9, 9}}, bounds, true) == PaintMask{bounds});
  }

  SECTION("outline")
  {
    using Edges = std::vector<MaskEdge>;
    CHECK(PaintMask{}.outline().empty());
    CHECK(
      PaintMask{{5, 5, 2, 1}}.outline()
      == Edges{{0, 0, 2, true}, {0, 1, 2, true}, {0, 0, 1, false}, {2, 0, 1, false}});
    CHECK(
      corner.outline()
      == Edges{
        {0, 0, 2, true},
        {1, 1, 1, true},
        {0, 3, 1, true},
        {0, 0, 3, false},
        {1, 1, 2, false},
        {2, 0, 1, false}});
  }
}

} // namespace tb::paint
