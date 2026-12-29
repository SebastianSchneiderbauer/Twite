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

#include "paint/PaintPalette.h"

#include <algorithm>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::paint
{

TEST_CASE("makePalette")
{
  using Pixels = std::vector<unsigned char>;
  using Colors = std::vector<RgbaB>;

  SECTION("no colours")
  {
    CHECK(makePalette(Pixels{}, 4).empty());
    CHECK(makePalette(Pixels{255, 0, 0, 0}, 4).empty());
  }

  SECTION("lists every colour once and makes it opaque")
  {
    CHECK(
      makePalette(Pixels{9, 0, 0, 255, 9, 0, 0, 255, 9, 0, 0, 7}, 4)
      == Colors{RgbaB{9, 0, 0, 255}});
  }

  SECTION("sorts by hue and lightness")
  {
    CHECK(
      makePalette(
        Pixels{0,   0, 255, 255, 255, 0, 0, 255, 255, 255, 255, 255,
               100, 0, 0,   255, 0,   0, 0, 255, 0,   255, 0,   255},
        6)
      == Colors{
        RgbaB{0, 0, 0, 255},
        RgbaB{255, 255, 255, 255},
        RgbaB{100, 0, 0, 255},
        RgbaB{255, 0, 0, 255},
        RgbaB{0, 255, 0, 255},
        RgbaB{0, 0, 255, 255}});
  }

  SECTION("merges similar colours if there are too many")
  {
    CHECK(
      makePalette(
        Pixels{250, 0, 0, 255, 252, 0, 0, 255, 0, 0, 100, 255, 0, 0, 102, 255}, 2)
      == Colors{RgbaB{251, 0, 0, 255}, RgbaB{0, 0, 101, 255}});
  }

  SECTION("never returns more colours than asked for")
  {
    auto pixels = Pixels{};
    for (int i = 0; i < 64 * 64; ++i)
    {
      const auto x = i % 64;
      const auto y = i / 64;
      pixels.insert(
        pixels.end(),
        {static_cast<unsigned char>(x * 4),
         static_cast<unsigned char>(y * 4),
         static_cast<unsigned char>((x * y) % 256),
         255});
    }

    for (const auto maxCount : {1u, 2u, 16u, 256u})
    {
      CAPTURE(maxCount);
      const auto palette = makePalette(pixels, maxCount);
      CHECK(palette.size() <= maxCount);
      CHECK(palette.size() >= maxCount * 3 / 4);
    }
  }
}

} // namespace tb::paint
