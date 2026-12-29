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

#include "paint/ImportImage.h"
#include "paint/PaintPalette.h"

#include <algorithm>
#include <cstdlib>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::paint
{
namespace
{

const auto Black = RgbaB{0, 0, 0, 255};
const auto White = RgbaB{255, 255, 255, 255};
const auto Red = RgbaB{255, 0, 0, 255};
const auto Clear = RgbaB{0, 0, 0, 0};

PaintImage makeGradient(const int width, const int height)
{
  auto image = PaintImage{width, height};
  for (auto y = 0; y < height; ++y)
  {
    for (auto x = 0; x < width; ++x)
    {
      const auto grey = uint8_t(x * 255 / (width - 1));
      image.setPixel(x, y, RgbaB{grey, grey, grey, uint8_t(255)});
    }
  }
  return image;
}

double averageRed(const PaintImage& image, const PaintRect& rect)
{
  const auto pixels = image.pixels(rect);
  auto sum = 0.0;
  for (size_t i = 0; i < pixels.size(); i += 4)
  {
    sum += pixels[i];
  }
  return sum / double(pixels.size() / 4);
}

} // namespace

TEST_CASE("importedRect")
{
  SECTION("keeps the proportions of the result")
  {
    CHECK(
      importedRect(400, 300, {.width = 64, .height = 64}) == PaintRect{50, 0, 300, 300});
    CHECK(
      importedRect(300, 400, {.width = 64, .height = 64}) == PaintRect{0, 50, 300, 300});
    CHECK(
      importedRect(400, 200, {.width = 64, .height = 32}) == PaintRect{0, 0, 400, 200});
    CHECK(importedRect(1, 100, {.width = 64, .height = 1}) == PaintRect{0, 50, 1, 1});
  }

  SECTION("stays within the image")
  {
    CHECK(
      importedRect(400, 300, {.width = 64, .height = 64, .centerX = 0.0})
      == PaintRect{0, 0, 300, 300});
    CHECK(
      importedRect(400, 300, {.width = 64, .height = 64, .centerX = 1.0})
      == PaintRect{100, 0, 300, 300});
  }

  SECTION("is everything when stretching")
  {
    CHECK(
      importedRect(400, 300, {.width = 64, .height = 64, .crop = false})
      == PaintRect{0, 0, 400, 300});
  }
}

TEST_CASE("importImage")
{
  SECTION("doesn't change an image with the right size")
  {
    auto image = makeGradient(8, 4);
    image.setPixel(2, 2, RgbaB{10, 20, 30, 40});
    const auto result = importImage(image, {.width = 8, .height = 4});
    CHECK(result.pixels(result.bounds()) == image.pixels(image.bounds()));
  }

  SECTION("scaling")
  {
    auto image = PaintImage{4, 2};
    image.fillRect({0, 0, 1, 2}, Black);
    image.fillRect({1, 0, 1, 2}, White);
    image.fillRect({2, 0, 1, 2}, Red);

    SECTION("smooth blends pixels, but not the colour of transparent ones")
    {
      const auto result = importImage(image, {.width = 2, .height = 1});
      CHECK(result.pixel(0, 0) == RgbaB{128, 128, 128, 255});
      CHECK(result.pixel(1, 0) == RgbaB{255, 0, 0, 128});
    }

    SECTION("sharp picks single pixels")
    {
      const auto result = importImage(image, {.width = 2, .height = 1, .smooth = false});
      CHECK(result.pixel(0, 0) == White);
      CHECK(result.pixel(1, 0) == Clear);

      const auto larger = importImage(image, {.width = 8, .height = 4, .smooth = false});
      CHECK(larger.pixel(1, 3) == Black);
      CHECK(larger.pixel(2, 0) == White);
      CHECK(larger.pixel(5, 1) == Red);
      CHECK(larger.pixel(6, 1) == Clear);
    }

    SECTION("smooth to a larger size starts and ends with the same colours")
    {
      const auto larger = importImage(makeGradient(2, 1), {.width = 8, .height = 4});
      CHECK(larger.pixel(0, 0) == Black);
      CHECK(larger.pixel(7, 3) == White);
      CHECK(larger.pixel(3, 0).get<ColorChannel::r>() > 64);
      CHECK(larger.pixel(3, 0).get<ColorChannel::r>() < 128);
    }

    SECTION("by a fraction keeps the brightness")
    {
      const auto gradient = makeGradient(100, 10);
      const auto result = importImage(gradient, {.width = 7, .height = 3, .crop = false});
      CHECK(
        std::abs(
          averageRed(result, result.bounds()) - averageRed(gradient, gradient.bounds()))
        < 1.0);
    }
  }

  SECTION("takes the chosen part")
  {
    auto image = PaintImage{4, 2};
    image.fillRect({0, 0, 2, 2}, Red);
    image.fillRect({2, 0, 2, 2}, White);
    CHECK(
      importImage(image, {.width = 1, .height = 1, .centerX = 0.0}).pixel(0, 0) == Red);
    CHECK(
      importImage(image, {.width = 1, .height = 1, .centerX = 1.0}).pixel(0, 0) == White);
  }

  SECTION("colours")
  {
    SECTION("are the most similar ones of the palette")
    {
      // Compared with every colour, so that the shortcuts cannot miss one
      auto palette = std::vector<RgbaB>{};
      for (auto i = 0; i < 40; ++i)
      {
        palette.emplace_back(
          uint8_t(i * 97 % 256),
          uint8_t(i * 57 % 256),
          uint8_t(i * 31 % 256),
          uint8_t(255));
      }
      auto image = PaintImage{64, 64};
      for (auto i = 0; i < 64 * 64; ++i)
      {
        image.setPixel(
          i % 64,
          i / 64,
          RgbaB{
            uint8_t(i * 7 % 256), uint8_t(i * 13 % 256), uint8_t(i / 16), uint8_t(255)});
      }

      const auto distance = [](const RgbaB& lhs, const RgbaB& rhs) {
        const auto red = lhs.get<ColorChannel::r>() - rhs.get<ColorChannel::r>();
        const auto green = lhs.get<ColorChannel::g>() - rhs.get<ColorChannel::g>();
        const auto blue = lhs.get<ColorChannel::b>() - rhs.get<ColorChannel::b>();
        return red * red * 2 + green * green * 4 + blue * blue * 3;
      };

      const auto result =
        importImage(image, {.width = 64, .height = 64, .palette = palette});
      auto mistakes = 0;
      for (auto i = 0; i < 64 * 64; ++i)
      {
        const auto color = image.pixel(i % 64, i / 64);
        auto minDistance = distance(color, palette.front());
        for (const auto& paletteColor : palette)
        {
          minDistance = std::min(minDistance, distance(color, paletteColor));
        }
        mistakes += distance(color, result.pixel(i % 64, i / 64)) != minDistance;
      }
      CHECK(mistakes == 0);
    }

    SECTION("are limited, with either kind of dithering")
    {
      const auto gradient = makeGradient(64, 16);
      for (const auto dithering :
           {Dithering::None, Dithering::Pattern, Dithering::Diffusion})
      {
        const auto result = importImage(
          gradient, {.width = 64, .height = 16, .maxColors = 4, .dithering = dithering});
        CHECK(makePalette(result.pixels(result.bounds()), 256).size() == 4);
      }
    }

    SECTION("dithering keeps the brightness")
    {
      auto image = PaintImage{128, 128};
      image.fillRect(image.bounds(), RgbaB{64, 64, 64, 255});
      const auto import = [&](const auto dithering) {
        return importImage(
          image,
          {.width = 128,
           .height = 128,
           .palette = {Black, White},
           .dithering = dithering});
      };

      CHECK(averageRed(import(Dithering::None), image.bounds()) == 0.0);
      CHECK(
        std::abs(averageRed(import(Dithering::Pattern), image.bounds()) - 64.0) < 1.0);
      CHECK(
        std::abs(averageRed(import(Dithering::Diffusion), image.bounds()) - 64.0) < 1.0);
    }

    SECTION("of the palette stay the way they are")
    {
      auto image = PaintImage{16, 16};
      image.fillRect(image.bounds(), Red);
      image.fillRect({4, 4, 8, 8}, White);
      for (const auto dithering :
           {Dithering::None, Dithering::Pattern, Dithering::Diffusion})
      {
        const auto result = importImage(
          image,
          {.width = 16,
           .height = 16,
           .palette = {Black, Red, White},
           .dithering = dithering});
        CHECK(result.pixels(result.bounds()) == image.pixels(image.bounds()));
      }
    }

    SECTION("translucent pixels become opaque or transparent")
    {
      auto image = PaintImage{3, 1};
      image.setPixel(0, 0, RgbaB{255, 0, 0, 200});
      image.setPixel(1, 0, RgbaB{255, 0, 0, 50});
      const auto result = importImage(image, {.width = 3, .height = 1, .maxColors = 8});
      CHECK(result.pixel(0, 0) == Red);
      CHECK(result.pixel(1, 0) == Clear);

      const auto clear =
        importImage(PaintImage{2, 2}, {.width = 2, .height = 2, .maxColors = 8});
      CHECK(clear.pixel(1, 1) == Clear);
    }
  }
}

} // namespace tb::paint
