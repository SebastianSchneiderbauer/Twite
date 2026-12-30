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

#include "paint/ColorRamp.h"

#include <algorithm>

#include <catch2/catch_test_macros.hpp>

namespace tb::paint
{
namespace
{

const auto Black = RgbaB{0, 0, 0, 255};
const auto White = RgbaB{255, 255, 255, 255};
const auto Brown = RgbaB{120, 80, 50, 255};

int brightness(const RgbaB& color)
{
  return color.get<ColorChannel::r>() + 2 * color.get<ColorChannel::g>()
         + color.get<ColorChannel::b>();
}

} // namespace

TEST_CASE("makeRamp")
{
  SECTION("goes from one end to the other")
  {
    const auto ramp = makeRamp({Black, White, 5, 0});
    REQUIRE(ramp.size() == 5);
    CHECK(ramp.front() == Black);
    CHECK(ramp.back() == White);
    CHECK(std::ranges::is_sorted(ramp, {}, brightness));

    // Greys stay grey
    CHECK(ramp[2].get<ColorChannel::r>() == ramp[2].get<ColorChannel::g>());
    CHECK(ramp[2].get<ColorChannel::g>() == ramp[2].get<ColorChannel::b>());
  }

  SECTION("clamps the number of colours")
  {
    CHECK(makeRamp({Black, White, 0, 0}) == std::vector{Black, White});
    CHECK(makeRamp({Black, White, 1000, 0}).size() == size_t(RampSettings::MaxCount));
  }

  SECTION("shifts the hue only between the ends")
  {
    const auto from = RgbaB{60, 20, 20, 255};
    const auto to = RgbaB{250, 150, 140, 255};
    const auto plain = makeRamp({from, to, 5, 0});
    const auto shifted = makeRamp({from, to, 5, 60});
    CHECK(shifted.front() == from);
    CHECK(shifted.back() == to);
    // From red towards yellow
    CHECK(shifted[2].get<ColorChannel::g>() > plain[2].get<ColorChannel::g>());
    CHECK(shifted[2].get<ColorChannel::b>() < plain[2].get<ColorChannel::b>());
  }
}

TEST_CASE("suggestRampEnds")
{
  for (const auto& color : {Brown, Black, White, RgbaB{255, 0, 0, 255}})
  {
    const auto [dark, light] = suggestRampEnds(color);
    CHECK(brightness(dark) <= brightness(color));
    CHECK(brightness(light) >= brightness(color));
    CHECK(brightness(dark) < brightness(light));
  }
}

TEST_CASE("shadeColor")
{
  const auto ramp = makeRamp({Black, White, 4, 0});

  SECTION("follows the ramp")
  {
    CHECK(shadeColor(ramp[1], ramp, true) == ramp[2]);
    CHECK(shadeColor(ramp[1], ramp, false) == ramp[0]);
    CHECK(shadeColor(ramp[3], ramp, true) == ramp[3]);
    CHECK(shadeColor(ramp[0], ramp, false) == ramp[0]);
  }

  SECTION("follows a ramp that starts with the lighter end")
  {
    const auto reversed = makeRamp({White, Black, 4, 0});
    CHECK(shadeColor(reversed[1], reversed, true) == White);
  }

  SECTION("skips equal colours")
  {
    CHECK(shadeColor(Black, {Black, Black, White}, true) == White);
  }

  SECTION("keeps the opacity")
  {
    const auto translucent = RgbaB{0, 0, 0, 100};
    CHECK(shadeColor(translucent, ramp, true).get<ColorChannel::a>() == 100);
    CHECK(shadeColor(RgbaB{0, 0, 0, 0}, ramp, true) == RgbaB{0, 0, 0, 0});
  }

  SECTION("changes other colours a bit")
  {
    const auto lighter = shadeColor(Brown, ramp, true);
    const auto darker = shadeColor(Brown, ramp, false);
    CHECK(brightness(lighter) > brightness(Brown));
    CHECK(brightness(darker) < brightness(Brown));
    CHECK(brightness(lighter) - brightness(darker) < 200);
  }
}

} // namespace tb::paint
