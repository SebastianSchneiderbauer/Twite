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

#include "paint/BrushEffects.h"
#include "paint/PaintDocument.h"

#include <algorithm>
#include <optional>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::paint
{
namespace
{

const auto Clear = RgbaB{0, 0, 0, 0};
const auto Black = RgbaB{0, 0, 0, 255};
const auto Red = RgbaB{255, 0, 0, 255};
const auto Blue = RgbaB{0, 0, 255, 255};

} // namespace

TEST_CASE("makeNoise")
{
  const auto count = [](const auto& noise, const std::optional<RgbaB>& color) {
    auto result = 0;
    for (auto y = 0; y < 100; ++y)
    {
      for (auto x = 0; x < 100; ++x)
      {
        result += noise(x, y, Black) == color;
      }
    }
    return result;
  };

  SECTION("changes the given share of the pixels")
  {
    CHECK(count(makeNoise({Red}, 100, 1), Red) == 10000);
    CHECK(count(makeNoise({Red}, 0, 1), Red) == 0);

    const auto quarter = count(makeNoise({Red}, 25, 1), Red);
    CHECK(quarter > 2300);
    CHECK(quarter < 2700);
  }

  SECTION("uses all colours")
  {
    const auto noise = makeNoise({Red, Blue}, 100, 7);
    const auto red = count(noise, Red);
    CHECK(red > 4700);
    CHECK(red < 5300);
    CHECK(count(noise, Blue) == 10000 - red);
  }

  SECTION("depends on the seed only")
  {
    const auto noise = makeNoise({Red}, 50, 1);
    const auto same = makeNoise({Red}, 50, 1);
    const auto other = makeNoise({Red}, 50, 2);
    auto differences = 0;
    for (auto x = 0; x < 100; ++x)
    {
      CHECK(noise(x, 3, Black) == same(x, 3, Black));
      differences += noise(x, 3, Black) != other(x, 3, Black);
    }
    CHECK(differences > 20);
  }
}

TEST_CASE("makeShading")
{
  auto document = PaintDocument{PaintImage{4, 1}};
  document.beginStroke(0);
  document.draw([](auto& image) { return image.fillRect({0, 0, 3, 1}, Black); });
  document.endStroke();

  // Going back and forth changes a pixel only once
  auto stroke =
    FreehandStroke{makeShading({Black, RgbaB{99, 99, 99, 255}}, true), {}, false};
  document.beginStroke(0);
  stroke.lineTo(document, 0, 0);
  stroke.lineTo(document, 3, 0);
  stroke.lineTo(document, 0, 0);
  document.endStroke();

  const auto& image = document.layers().front().image();
  CHECK(image.pixel(0, 0) == RgbaB{99, 99, 99, 255});
  CHECK(image.pixel(2, 0) == RgbaB{99, 99, 99, 255});
  CHECK(image.pixel(3, 0) == Clear);
}

TEST_CASE("makeBlur")
{
  auto image = PaintImage{9, 9};

  SECTION("doesn't change an even area")
  {
    image.fillRect(image.bounds(), Red);
    const auto blur = makeBlur(image, false);
    CHECK(blur(0, 0, Red) == Red);
    CHECK(blur(4, 4, Red) == Red);
  }

  SECTION("softens an edge")
  {
    image.fillRect(image.bounds(), Red);
    image.fillRect({4, 0, 5, 9}, Blue);
    const auto blur = makeBlur(image, false);
    const auto left = *blur(3, 4, Red);
    const auto right = *blur(4, 4, Blue);
    CHECK(left.get<ColorChannel::b>() > 0);
    CHECK(left.get<ColorChannel::r>() > left.get<ColorChannel::b>());
    CHECK(right.get<ColorChannel::r>() == left.get<ColorChannel::b>());
    CHECK(blur(0, 4, Red) == Red);

    // The other side is next to it if the image is repeated
    CHECK(makeBlur(image, true)(0, 4, Red) != Red);
  }

  SECTION("takes no colour from transparent pixels")
  {
    image.setPixel(4, 4, Red);
    const auto blur = makeBlur(image, false);
    const auto color = *blur(5, 4, Clear);
    CHECK(color.get<ColorChannel::r>() == 255);
    CHECK(color.get<ColorChannel::a>() > 0);
    CHECK(color.get<ColorChannel::a>() < 255);
    CHECK(blur(0, 0, Clear) == Clear);
  }
}

} // namespace tb::paint
