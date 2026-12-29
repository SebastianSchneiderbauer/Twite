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

#include "paint/FreehandStroke.h"
#include "paint/PaintDocument.h"

#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::paint
{
namespace
{

const auto Clear = RgbaB{0, 0, 0, 0};
const auto Red = RgbaB{255, 0, 0, 255};
const auto Blue = RgbaB{0, 0, 255, 255};
using Shape = std::vector<std::string>;

/** One letter for the colour of each pixel, one string per row. */
Shape shape(const PaintDocument& document)
{
  const auto& image = document.layers().front().image();
  auto result = Shape{};
  for (int y = 0; y < image.height(); ++y)
  {
    auto& row = result.emplace_back();
    for (int x = 0; x < image.width(); ++x)
    {
      const auto color = image.pixel(x, y);
      row += color == Red ? 'r' : color == Blue ? 'b' : color == Clear ? '.' : '?';
    }
  }
  return result;
}

void draw(
  PaintDocument& document,
  const std::vector<std::pair<int, int>>& pixels,
  const StrokeOptions& options = {},
  const bool pixelPerfect = true)
{
  auto stroke = FreehandStroke{Red, options, pixelPerfect};
  document.beginStroke(0);
  for (const auto& [x, y] : pixels)
  {
    stroke.lineTo(document, x, y);
  }
  document.endStroke();
}

} // namespace

TEST_CASE("FreehandStroke")
{
  auto document = PaintDocument{PaintImage{5, 4}};

  SECTION("draws a single pixel")
  {
    draw(document, {{1, 1}});
    CHECK(shape(document) == Shape{".....", ".r...", ".....", "....."});
  }

  SECTION("connects distant pixels")
  {
    draw(document, {{0, 0}, {4, 0}});
    CHECK(shape(document) == Shape{"rrrrr", ".....", ".....", "....."});
  }

  SECTION("takes out corners")
  {
    draw(document, {{0, 0}, {1, 0}, {1, 1}, {2, 1}, {2, 2}});
    CHECK(shape(document) == Shape{"r....", ".r...", "..r..", "....."});
  }

  SECTION("unless it's not pixel-perfect")
  {
    draw(document, {{0, 0}, {1, 0}, {1, 1}, {2, 1}, {2, 2}}, {}, false);
    CHECK(shape(document) == Shape{"rr...", ".rr..", "..r..", "....."});
  }

  SECTION("restores what was in a corner")
  {
    document.beginStroke(0);
    document.draw([](auto& image) { return image.fillRect(image.bounds(), Blue); });
    document.endStroke();
    draw(document, {{0, 0}, {1, 0}, {1, 1}});
    CHECK(shape(document) == Shape{"rbbbb", "brbbb", "bbbbb", "bbbbb"});

    document.undo();
    CHECK(shape(document) == Shape(4, "bbbbb"));
  }

  SECTION("keeps a corner that the line went through before")
  {
    draw(document, {{1, 0}, {1, 3}, {3, 3}, {3, 1}, {0, 1}, {0, 2}, {1, 2}, {1, 3}});
    CHECK(shape(document)[1][1] == 'r');
    CHECK(shape(document)[2][1] == 'r');
  }

  SECTION("keeps lines that turn around")
  {
    draw(document, {{0, 0}, {2, 0}, {0, 0}});
    CHECK(shape(document).front() == "rrr..");
  }

  SECTION("mirrors and wraps")
  {
    draw(document, {{0, 0}, {1, 0}, {1, 1}}, {.mirrorX = true});
    CHECK(shape(document) == Shape{"r...r", ".r.r.", ".....", "....."});

    document.undo();
    draw(document, {{4, 3}, {5, 3}, {5, 4}}, {.wrap = true});
    CHECK(shape(document) == Shape{"r....", ".....", ".....", "....r"});
  }
}

TEST_CASE("brushRows")
{
  using Rows = std::vector<PaintRect>;
  CHECK(brushRows(1) == Rows{{0, 0, 1, 1}});
  CHECK(brushRows(2) == Rows{{-1, -1, 2, 1}, {-1, 0, 2, 1}});
  CHECK(brushRows(3) == Rows{{-1, -1, 3, 1}, {-1, 0, 3, 1}, {-1, 1, 3, 1}});
  CHECK(
    brushRows(4) == Rows{{-1, -2, 2, 1}, {-2, -1, 4, 1}, {-2, 0, 4, 1}, {-1, 1, 2, 1}});
  CHECK(brushRows(Brush::MaxSize).size() == size_t(Brush::MaxSize));
}

TEST_CASE("FreehandStroke with a brush")
{
  auto document = PaintDocument{PaintImage{5, 3}};
  const auto stroke = [&](
                        const RgbaB& color,
                        const Brush& brush,
                        const std::vector<std::pair<int, int>>& pixels) {
    document.beginStroke(0);
    auto freehandStroke = FreehandStroke{color, {}, true, brush};
    auto changed = PaintRect{};
    for (const auto& [x, y] : pixels)
    {
      changed = merge(changed, freehandStroke.lineTo(document, x, y));
    }
    document.endStroke();
    return changed;
  };

  SECTION("draws a thick line")
  {
    CHECK(stroke(Red, {2, 100}, {{1, 1}, {3, 1}}) == PaintRect{0, 0, 4, 2});
    CHECK(shape(document) == Shape{"rrrr.", "rrrr.", "....."});
  }

  SECTION("stops at the edges")
  {
    CHECK(stroke(Red, {3, 100}, {{0, 0}}) == PaintRect{0, 0, 2, 2});
    CHECK(stroke(Red, {3, 100}, {{-10, 0}}).empty());
  }

  SECTION("blends each pixel once")
  {
    stroke(Red, {3, 100}, {{1, 1}});
    stroke(Blue, {1, 50}, {{0, 1}, {4, 1}, {0, 1}});
    const auto& image = document.layers().front().image();
    CHECK(image.pixel(0, 1) == RgbaB{128, 0, 128, 255});
    CHECK(image.pixel(1, 1) == RgbaB{128, 0, 128, 255});
    CHECK(image.pixel(4, 1) == RgbaB{0, 0, 255, 128});
  }

  SECTION("erases partly")
  {
    stroke(Red, {3, 100}, {{1, 1}});
    stroke(Clear, {1, 25}, {{1, 1}});
    const auto& image = document.layers().front().image();
    CHECK(image.pixel(1, 1) == RgbaB{255, 0, 0, 191});
  }
}

} // namespace tb::paint
