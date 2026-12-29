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

#include "paint/PaintRect.h"

#include <catch2/catch_test_macros.hpp>

namespace tb::paint
{

TEST_CASE("PaintRect")
{
  SECTION("empty")
  {
    CHECK(PaintRect{}.empty());
    CHECK(PaintRect{1, 2, 0, 3}.empty());
    CHECK(PaintRect{1, 2, 3, -1}.empty());
    CHECK(!PaintRect{1, 2, 1, 1}.empty());
  }

  SECTION("contains")
  {
    const auto rect = PaintRect{1, 2, 3, 4};

    CHECK(rect.contains(1, 2));
    CHECK(rect.contains(3, 5));
    CHECK(!rect.contains(4, 5));
    CHECK(!rect.contains(3, 6));
    CHECK(!rect.contains(0, 2));

    CHECK(rect.contains(rect));
    CHECK(rect.contains(PaintRect{2, 3, 1, 1}));
    CHECK(rect.contains(PaintRect{}));
    CHECK(!rect.contains(PaintRect{0, 2, 3, 4}));
    CHECK(!rect.contains(PaintRect{1, 2, 4, 4}));
  }

  SECTION("intersect")
  {
    CHECK(intersect({0, 0, 4, 4}, {2, 1, 4, 2}) == PaintRect{2, 1, 2, 2});
    CHECK(intersect({0, 0, 4, 4}, {-2, -2, 3, 3}) == PaintRect{0, 0, 1, 1});
    CHECK(intersect({0, 0, 4, 4}, {4, 0, 4, 4}) == PaintRect{});
  }

  SECTION("merge")
  {
    CHECK(merge({0, 0, 1, 1}, {3, 4, 1, 1}) == PaintRect{0, 0, 4, 5});
    CHECK(merge({}, {3, 4, 1, 1}) == PaintRect{3, 4, 1, 1});
    CHECK(merge({3, 4, 1, 1}, {}) == PaintRect{3, 4, 1, 1});
    CHECK(merge({}, {}) == PaintRect{});
  }
}

} // namespace tb::paint
