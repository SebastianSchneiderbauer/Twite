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

#include "paint/PaintImage.h"
#include "paint/PaintMask.h"

#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace tb::paint
{
namespace
{

const auto Clear = RgbaB{0, 0, 0, 0};
const auto Red = RgbaB{255, 0, 0, 255};
const auto Blue = RgbaB{0, 0, 255, 255};

/** Shows which pixels have the given colour, one string per row. */
std::vector<std::string> shape(const PaintImage& image, const RgbaB& color)
{
  auto result = std::vector<std::string>{};
  for (int y = 0; y < image.height(); ++y)
  {
    auto& row = result.emplace_back();
    for (int x = 0; x < image.width(); ++x)
    {
      row += image.pixel(x, y) == color ? '#' : '.';
    }
  }
  return result;
}

} // namespace

TEST_CASE("PaintImage")
{
  using Shape = std::vector<std::string>;

  SECTION("constructor")
  {
    const auto image = PaintImage{3, 2};
    CHECK(image.width() == 3);
    CHECK(image.height() == 2);
    CHECK(image.bounds() == PaintRect{0, 0, 3, 2});
    CHECK(shape(image, Clear) == Shape{"###", "###"});
  }

  SECTION("constructor with pixels")
  {
    const auto pixels = std::vector<unsigned char>{1, 2, 3, 4, 5, 6, 7, 8};
    const auto image = PaintImage{1, 2, pixels};
    CHECK(image.pixel(0, 0) == RgbaB{1, 2, 3, 4});
    CHECK(image.pixel(0, 1) == RgbaB{5, 6, 7, 8});
    CHECK(image.pixels(image.bounds()) == pixels);
  }

  SECTION("copies are independent")
  {
    auto image = PaintImage{2, 1};
    auto copy = image;
    copy.setPixel(0, 0, Red);
    CHECK(shape(image, Red) == Shape{".."});
    CHECK(shape(copy, Red) == Shape{"#."});

    image = copy;
    copy.setPixel(1, 0, Red);
    CHECK(shape(image, Red) == Shape{"#."});
  }

  SECTION("pixels and setPixels")
  {
    const auto rect = PaintRect{1, 1, 2, 1};
    const auto pixels = std::vector<unsigned char>{1, 2, 3, 4, 5, 6, 7, 8};

    auto image = PaintImage{4, 3};
    image.setPixels(rect, pixels);
    CHECK(image.pixels(rect) == pixels);
    CHECK(image.pixel(2, 1) == RgbaB{5, 6, 7, 8});
    CHECK(shape(image, Clear) == Shape{"####", "#..#", "####"});

    CHECK(image.pixels({}).empty());
  }

  SECTION("setPixel")
  {
    auto image = PaintImage{2, 2};
    CHECK(image.setPixel(1, 0, Red) == PaintRect{1, 0, 1, 1});
    CHECK(image.setPixel(2, 0, Red) == PaintRect{});
    CHECK(image.setPixel(0, -1, Red) == PaintRect{});
    CHECK(shape(image, Red) == Shape{".#", ".."});
  }

  SECTION("drawLine")
  {
    auto image = PaintImage{4, 4};

    SECTION("draws both end points")
    {
      CHECK(image.drawLine(0, 0, 3, 3, Red) == PaintRect{0, 0, 4, 4});
      CHECK(shape(image, Red) == Shape{"#...", ".#..", "..#.", "...#"});
    }

    SECTION("draws a single pixel")
    {
      CHECK(image.drawLine(2, 1, 2, 1, Red) == PaintRect{2, 1, 1, 1});
      CHECK(shape(image, Red) == Shape{"....", "..#.", "....", "...."});
    }

    SECTION("works in both directions")
    {
      const auto [x1, x2] = GENERATE(std::pair{-2, 1}, std::pair{1, -2});
      CHECK(image.drawLine(x1, 2, x2, 2, Red) == PaintRect{0, 2, 2, 1});
      CHECK(shape(image, Red) == Shape{"....", "....", "##..", "...."});
    }

    SECTION("ignores lines outside of the image")
    {
      CHECK(image.drawLine(-5, -1, 5, -1, Red) == PaintRect{});
      CHECK(shape(image, Clear) == Shape{"####", "####", "####", "####"});
    }

    SECTION("replaces instead of blending")
    {
      const auto halfRed = RgbaB{255, 0, 0, 128};
      image.fillRect(image.bounds(), Blue);
      image.drawLine(0, 0, 0, 0, halfRed);
      CHECK(image.pixel(0, 0) == halfRed);
    }
  }

  SECTION("fillRect")
  {
    auto image = PaintImage{4, 3};
    CHECK(image.fillRect({2, 1, 5, 5}, Red) == PaintRect{2, 1, 2, 2});
    CHECK(shape(image, Red) == Shape{"....", "..##", "..##"});
    CHECK(image.fillRect({4, 0, 1, 1}, Red) == PaintRect{});
  }

  SECTION("floodFill")
  {
    auto image = PaintImage{5, 4};
    image.drawLine(2, 0, 2, 3, Blue);

    SECTION("stops at other colours")
    {
      CHECK(image.floodFill(0, 0, Red) == PaintRect{0, 0, 2, 4});
      CHECK(shape(image, Red) == Shape{"##...", "##...", "##...", "##..."});
      CHECK(shape(image, Blue) == Shape{"..#..", "..#..", "..#..", "..#.."});
    }

    SECTION("does not cross diagonal gaps")
    {
      auto diagonal = PaintImage{3, 3};
      diagonal.drawLine(0, 2, 2, 0, Blue);
      CHECK(diagonal.floodFill(0, 0, Red) == PaintRect{0, 0, 2, 2});
      CHECK(shape(diagonal, Red) == Shape{"##.", "#..", "..."});
    }

    SECTION("fills with the colour that is already there")
    {
      CHECK(image.floodFill(0, 0, Clear) == PaintRect{0, 0, 2, 4});
      CHECK(shape(image, Clear) == Shape{"##.##", "##.##", "##.##", "##.##"});
    }

    SECTION("uses the tolerance")
    {
      auto gradient = PaintImage{4, 1};
      gradient.setPixel(0, 0, RgbaB{100, 0, 0, 255});
      gradient.setPixel(1, 0, RgbaB{105, 0, 0, 255});
      gradient.setPixel(2, 0, RgbaB{110, 0, 0, 255});
      gradient.setPixel(3, 0, RgbaB{100, 0, 0, 255});

      SECTION("compares with the start and not with the neighbour")
      {
        CHECK(gradient.floodFill(0, 0, Blue, 5) == PaintRect{0, 0, 2, 1});
        CHECK(shape(gradient, Blue) == Shape{"##.."});
      }

      SECTION("fills completely even if the new colour is within the tolerance")
      {
        const auto close = RgbaB{104, 0, 0, 255};
        CHECK(gradient.floodFill(0, 0, close, 10) == PaintRect{0, 0, 4, 1});
        CHECK(shape(gradient, close) == Shape{"####"});
      }
    }

    SECTION("ignores positions outside of the image")
    {
      CHECK(image.floodFill(5, 0, Red) == PaintRect{});
      CHECK(shape(image, Red) == Shape{".....", ".....", ".....", "....."});
    }

    SECTION("fills a winding path")
    {
      auto maze = PaintImage{7, 7};
      maze.drawLine(0, 1, 5, 1, Blue);
      maze.drawLine(1, 3, 6, 3, Blue);
      maze.drawLine(0, 5, 5, 5, Blue);
      CHECK(maze.floodFill(0, 0, Red) == PaintRect{0, 0, 7, 7});
      CHECK(
        shape(maze, Red)
        == Shape{
          "#######", "......#", "#######", "#......", "#######", "......#", "#######"});
    }
  }

  SECTION("wrapping")
  {
    CHECK(wrapPosition(-1, 4) == 3);
    CHECK(wrapPosition(-4, 4) == 0);
    CHECK(wrapPosition(-9, 4) == 3);
    CHECK(wrapPosition(5, 4) == 1);

    auto image = PaintImage{4, 3};

    SECTION("lines come back on the other side")
    {
      CHECK(image.drawLine(3, 1, 5, 1, Red, {.wrap = true}) == PaintRect{0, 1, 4, 1});
      CHECK(shape(image, Red) == Shape{"....", "##.#", "...."});
    }

    SECTION("lines can start outside")
    {
      image.drawLine(-6, -4, -6, -4, Red, {.wrap = true});
      CHECK(shape(image, Red) == Shape{"....", "....", "..#."});
    }

    SECTION("fills cross the edges")
    {
      image.fillRect({1, 0, 1, 3}, Blue);
      image.fillRect({0, 1, 4, 1}, Blue);
      CHECK(image.floodFill(3, 2, Red, 0, {.wrap = true}) == PaintRect{0, 0, 4, 3});
      CHECK(shape(image, Red) == Shape{"#.##", "....", "#.##"});
    }

    SECTION("fills use the tolerance")
    {
      image.fillRect(image.bounds(), RgbaB{100, 0, 0, 255});
      image.setPixel(3, 0, RgbaB{104, 0, 0, 255});
      image.setPixel(0, 2, RgbaB{106, 0, 0, 255});
      image.floodFill(0, 0, Red, 5, {.wrap = true});
      CHECK(shape(image, Red) == Shape{"####", "####", ".###"});
    }

    SECTION("fills keep an area that has the colour already")
    {
      image.fillRect(image.bounds(), Red);
      image.floodFill(0, 0, Red, 0, {.wrap = true});
      CHECK(shape(image, Red) == Shape{"####", "####", "####"});
    }
  }

  SECTION("mirroring")
  {
    auto image = PaintImage{7, 5};

    SECTION("from left to right")
    {
      image.drawLine(0, 0, 2, 4, Red, {.mirrorX = true});
      const auto rows = shape(image, Red);
      for (const auto& row : rows)
      {
        CHECK(row == std::string{row.rbegin(), row.rend()});
        CHECK(row.find('#') != std::string::npos);
      }
    }

    SECTION("from top to bottom")
    {
      image.drawLine(1, 0, 2, 0, Red, {.mirrorY = true});
      CHECK(
        shape(image, Red)
        == Shape{".##....", ".......", ".......", ".......", ".##...."});
    }

    SECTION("both ways")
    {
      image.setPixel(3, 2, Blue);
      CHECK(
        image.drawLine(1, 1, 1, 1, Red, {.mirrorX = true, .mirrorY = true})
        == PaintRect{1, 1, 5, 3});
      CHECK(
        shape(image, Red)
        == Shape{".......", ".#...#.", ".......", ".#...#.", "......."});
    }

    SECTION("together with wrapping")
    {
      image.drawLine(8, 0, 8, 0, Red, {.wrap = true, .mirrorX = true});
      CHECK(shape(image, Red).front() == ".#...#.");
    }

    SECTION("fills both areas")
    {
      image.fillRect({2, 0, 1, 5}, Blue);
      image.fillRect({4, 0, 1, 5}, Blue);
      image.floodFill(0, 0, Red, 0, {.mirrorX = true});
      CHECK(shape(image, Red).front() == "##...##");
    }

    SECTION("fills a connected area once")
    {
      image.floodFill(0, 0, Red, 0, {.mirrorX = true, .mirrorY = true});
      CHECK(shape(image, Red) == Shape(5, "#######"));
    }
  }

  SECTION("drawRect")
  {
    auto image = PaintImage{5, 4};
    CHECK(image.drawRect({1, 0, 4, 4}, Red) == PaintRect{1, 0, 4, 4});
    CHECK(shape(image, Red) == Shape{".####", ".#..#", ".#..#", ".####"});
    CHECK(image.drawRect({}, Red).empty());

    image = PaintImage{5, 4};
    image.drawRect({3, 1, 4, 3}, Red, {.wrap = true});
    CHECK(shape(image, Red) == Shape{".....", "##.##", ".#.#.", "##.##"});

    image = PaintImage{5, 4};
    image.fillRect({0, 0, 2, 1}, Red, {.mirrorX = true, .mirrorY = true});
    CHECK(shape(image, Red) == Shape{"##.##", ".....", ".....", "##.##"});
  }

  SECTION("blendOver")
  {
    auto image = PaintImage{2, 1};
    image.setPixel(0, 0, Red);

    const auto backdrop = std::vector<unsigned char>{0, 0, 255, 255, 0, 0, 255, 255};

    auto result = backdrop;
    image.blendOver(result, image.bounds(), 255);
    CHECK(result == std::vector<unsigned char>{255, 0, 0, 255, 0, 0, 255, 255});

    result = backdrop;
    image.blendOver(result, image.bounds(), 0);
    CHECK(result == backdrop);

    result = backdrop;
    image.blendOver(result, image.bounds(), 128);
    CHECK(result == std::vector<unsigned char>{128, 0, 127, 255, 0, 0, 255, 255});
  }

  SECTION("floodFill stays within a clip")
  {
    auto image = PaintImage{5, 1};
    const auto clip =
      merge(PaintMask{PaintRect{0, 0, 2, 1}}, PaintMask{PaintRect{3, 0, 1, 1}});
    const auto color = RgbaB{1, 2, 3, 255};

    CHECK(image.floodFill(2, 0, color, 0, {}, &clip).empty());
    // The other part of the clip isn't connected
    CHECK(image.floodFill(0, 0, color, 0, {}, &clip) == PaintRect{0, 0, 2, 1});
    CHECK(
      image.floodFill(1, 0, RgbaB{4, 5, 6, 255}, 0, {true, true}, &clip)
      == PaintRect{0, 0, 4, 1});
  }

  SECTION("drawTranslucent mixes every pixel once")
  {
    auto image = PaintImage{4, 3};
    image.fillRect(image.bounds(), RgbaB{0, 0, 0, 255});
    const auto draw = [](auto& target, const auto& color) {
      // The corners belong to two sides, and everything is mirrored onto itself
      return target.drawRect({0, 0, 4, 3}, color, {false, true, true});
    };

    CHECK(drawTranslucent(image, RgbaB{200, 100, 0, 255}, 50, draw) == image.bounds());
    CHECK(image.pixel(0, 0) == RgbaB{100, 50, 0, 255});
    CHECK(image.pixel(3, 1) == RgbaB{100, 50, 0, 255});
    CHECK(image.pixel(1, 1) == RgbaB{0, 0, 0, 255});

    drawTranslucent(image, RgbaB{200, 100, 0, 255}, 100, draw);
    CHECK(image.pixel(0, 0) == RgbaB{200, 100, 0, 255});
  }
}

TEST_CASE("PaintImage ellipses")
{
  const auto Green = RgbaB{0, 255, 0, 255};
  const auto draw = [&](const PaintRect& rect, const bool filled) {
    auto image = PaintImage{8, 8};
    const auto changed =
      filled ? image.fillEllipse(rect, Green) : image.drawEllipse(rect, Green);
    CHECK(changed == intersect(rect, image.bounds()));

    auto rows = std::vector<std::string>{};
    for (auto y = 0; y < image.height(); ++y)
    {
      auto& row = rows.emplace_back();
      for (auto x = 0; x < image.width(); ++x)
      {
        row += image.pixel(x, y) == Green ? '#' : '.';
      }
    }
    return rows;
  };
  using Rows = std::vector<std::string>;

  CHECK(
    draw({0, 0, 8, 8}, false)
    == Rows{
      "..####..",
      ".#....#.",
      "#......#",
      "#......#",
      "#......#",
      "#......#",
      ".#....#.",
      "..####.."});
  CHECK(
    draw({0, 0, 7, 5}, true)
    == Rows{
      ".#####..",
      "#######.",
      "#######.",
      "#######.",
      ".#####..",
      "........",
      "........",
      "........"});
  CHECK(
    draw({1, 1, 5, 5}, false)
    == Rows{
      "........",
      "..###...",
      ".#...#..",
      ".#...#..",
      ".#...#..",
      "..###...",
      "........",
      "........"});

  // Without gaps, whatever the size is
  CHECK(draw({2, 3, 1, 1}, false)[3] == "..#.....");
  CHECK(draw({0, 3, 8, 1}, false)[3] == "########");
  CHECK(draw({0, 3, 8, 2}, true)[4] == draw({0, 3, 8, 2}, true)[3]);
  CHECK(draw({-4, 0, 8, 8}, true)[3] == "####....");
}

} // namespace tb::paint
