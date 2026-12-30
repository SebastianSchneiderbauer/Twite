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

#include "paint/PaintDocument.h"
#include "paint/PaintSelection.h"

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

void move(
  PaintDocument& document,
  PaintSelection& selection,
  const int x,
  const int y,
  const bool wrap = false)
{
  document.beginStroke(0);
  selection.move(document, x, y, wrap);
  selection.finishMove(document.endStroke());
}

} // namespace

TEST_CASE("PaintSelection")
{
  auto image = PaintImage{5, 3};
  image.fillRect({0, 0, 2, 1}, Red);
  image.fillRect({0, 1, 5, 1}, Blue);
  auto document = PaintDocument{std::move(image)};
  auto selection = PaintSelection{};
  REQUIRE(shape(document) == Shape{"rr...", "bbbbb", "....."});

  SECTION("contains")
  {
    CHECK(!selection.contains(0, 0, document.bounds(), false));
    CHECK(!selection.contains(0, 0, document.bounds(), true));

    selection.select({3, 0, 2, 2});
    CHECK(selection.contains(4, 1, document.bounds(), false));
    CHECK(!selection.contains(-1, 1, document.bounds(), false));
    CHECK(selection.contains(-1, 1, document.bounds(), true));
    CHECK(!selection.contains(5, 1, document.bounds(), true));
  }

  SECTION("moves pixels")
  {
    selection.select({0, 0, 2, 1});
    move(document, selection, 1, 1);
    CHECK(shape(document) == Shape{".....", "brrbb", "....."});
    CHECK(selection.rect() == PaintRect{1, 1, 2, 1});

    SECTION("and brings back what they covered")
    {
      move(document, selection, 1, 1);
      CHECK(shape(document) == Shape{".....", "bbbbb", "..rr."});

      SECTION("also when undone")
      {
        document.undo();
        CHECK(selection.undoMove());
        CHECK(selection.rect() == PaintRect{1, 1, 2, 1});
        move(document, selection, 0, 1);
        CHECK(shape(document) == Shape{".....", "bbbbb", ".rr.."});

        document.undo();
        CHECK(selection.undoMove());
        document.redo();
        CHECK(selection.redoMove());
        CHECK(selection.rect() == PaintRect{1, 2, 2, 1});
      }
    }

    SECTION("until they are released")
    {
      selection.release();
      move(document, selection, 0, 1);
      CHECK(shape(document) == Shape{".....", "b..bb", ".rr.."});
    }

    SECTION("and undoes anything else as usual")
    {
      document.undo();
      CHECK(selection.undoMove());
      CHECK(!selection.undoMove());
      CHECK(!selection.redoMove());
      CHECK(selection.rect() == PaintRect{0, 0, 2, 1});
    }

    SECTION("and erases only them")
    {
      document.beginStroke(0);
      selection.erase(document);
      document.endStroke();
      CHECK(shape(document) == Shape{".....", "bbbbb", "....."});
    }
  }

  SECTION("follows the pointer during a stroke")
  {
    selection.select({0, 0, 2, 1});
    document.beginStroke(0);
    selection.move(document, 1, 1, false);
    selection.move(document, 3, 2, false);
    CHECK(shape(document) == Shape{".....", "bbbbb", "...rr"});

    document.cancelStroke();
    selection.cancelMove();
    CHECK(shape(document) == Shape{"rr...", "bbbbb", "....."});
    CHECK(selection.rect() == PaintRect{0, 0, 2, 1});
  }

  SECTION("keeps what is moved out of the image")
  {
    selection.select({0, 0, 2, 1});
    move(document, selection, -1, 0);
    CHECK(shape(document).front() == "r....");
    move(document, selection, 3, 0);
    CHECK(shape(document).front() == "..rr.");
  }

  SECTION("moving nothing cannot be undone")
  {
    selection.select({3, 2, 1, 1});
    move(document, selection, 1, 0);
    CHECK(selection.rect() == PaintRect{4, 2, 1, 1});
    CHECK(!document.canUndo());
    CHECK(!selection.undoMove());
  }

  SECTION("wraps")
  {
    selection.select({0, 0, 2, 1});
    move(document, selection, -1, 0, true);
    CHECK(shape(document).front() == "r...r");
    CHECK(selection.rect() == PaintRect{4, 0, 2, 1});
    move(document, selection, 0, -1, true);
    CHECK(shape(document) == Shape{".....", "bbbbb", "r...r"});
  }

  SECTION("moves everything")
  {
    selection.select(document.bounds());
    move(document, selection, 2, 1, true);
    CHECK(shape(document) == Shape{".....", "..rr.", "bbbbb"});
  }

  SECTION("transparent pixels cover nothing")
  {
    selection.select({1, 0, 2, 1});
    move(document, selection, 0, 1);
    CHECK(shape(document) == Shape{"r....", "brbbb", "....."});
  }

  SECTION("stretches")
  {
    const auto reshape = [&](const SelectionShape& newShape) {
      document.beginStroke(0);
      selection.reshape(document, newShape, false);
      selection.finishMove(document.endStroke());
    };

    selection.select({1, 0, 2, 1});
    reshape(SelectionShape{PaintRect{1, 0, 4, 1}});
    CHECK(shape(document) == Shape{"rrr..", "bbbbb", "....."});

    SECTION("without losing pixels")
    {
      reshape(SelectionShape{PaintRect{1, 0, 1, 1}});
      reshape(SelectionShape{PaintRect{1, 0, 2, 1}});
      CHECK(shape(document) == Shape{"rr...", "bbbbb", "....."});
    }

    SECTION("and can be undone")
    {
      document.undo();
      CHECK(selection.undoMove());
      CHECK(selection.rect() == PaintRect{1, 0, 2, 1});
      CHECK(shape(document) == Shape{"rr...", "bbbbb", "....."});
    }

    SECTION("but never to nothing")
    {
      reshape(SelectionShape{PaintRect{1, 0, 0, 0}});
      CHECK(selection.rect().width == 1);
    }
  }

  SECTION("rotates")
  {
    const auto turn = [&](const bool clockwise) {
      document.beginStroke(0);
      selection.turn(document, clockwise, false);
      selection.finishMove(document.endStroke());
    };

    selection.select({1, 0, 3, 2});
    const auto before = shape(document);
    turn(true);
    CHECK(selection.rect() == PaintRect{1, -1, 2, 3});
    turn(true);
    CHECK(shape(document) == Shape{"rbbb.", "b..rb", "....."});
    CHECK(selection.rect() == PaintRect{1, 0, 3, 2});
    turn(false);
    turn(false);
    CHECK(shape(document) == before);
  }

  SECTION("rotates by any angle")
  {
    selection.select({0, 0, 3, 3});
    auto newShape = selection.shape();
    newShape.angle = 90.0;
    document.beginStroke(0);
    selection.reshape(document, newShape, false);
    selection.finishMove(document.endStroke());
    CHECK(selection.rect() == PaintRect{0, 0, 3, 3});
    CHECK(shape(document) == Shape{".br..", ".brbb", ".b..."});

    newShape.angle = 45.0;
    CHECK(newShape.bounds() == PaintRect{-1, -1, 5, 5});
    CHECK(newShape.contains(1, 1));
    CHECK(newShape.contains(-1, 1));
    CHECK(!newShape.contains(-1, -1));
  }

  SECTION("flips")
  {
    selection.select({1, 0, 3, 2});
    document.beginStroke(0);
    selection.flip(document, true, false);
    selection.finishMove(document.endStroke());
    CHECK(shape(document) == Shape{"r..r.", "bbbbb", "....."});

    document.beginStroke(0);
    selection.flip(document, false, false);
    selection.finishMove(document.endStroke());
    CHECK(shape(document) == Shape{"rbbb.", "b..rb", "....."});
  }

  SECTION("erases")
  {
    selection.select({1, 0, 2, 2});
    document.beginStroke(0);
    selection.erase(document);
    document.endStroke();
    CHECK(shape(document) == Shape{"r....", "b..bb", "....."});
  }

  SECTION("other shapes than rectangles")
  {
    const auto corner =
      merge(PaintMask{PaintRect{0, 0, 2, 1}}, PaintMask{PaintRect{0, 0, 1, 2}});
    selection.select(corner);
    CHECK(selection.rect() == PaintRect{0, 0, 2, 2});
    CHECK(!selection.contains(1, 1, document.bounds(), false));

    SECTION("move only their pixels")
    {
      move(document, selection, 3, 1);
      CHECK(shape(document) == Shape{".....", ".bbrr", "...b."});
      CHECK(selection.mask() == corner.translated(3, 1));

      document.undo();
      CHECK(selection.undoMove());
      CHECK(selection.mask() == corner);
    }

    SECTION("keep their shape after they are released")
    {
      move(document, selection, 3, 1);
      selection.release();
      CHECK(selection.mask() == corner.translated(3, 1));
      move(document, selection, 0, -1);
      CHECK(shape(document) == Shape{"...rr", ".bbb.", "....."});
    }

    SECTION("turn and flip")
    {
      document.beginStroke(0);
      selection.flip(document, true, false);
      selection.finishMove(document.endStroke());
      CHECK(!selection.mask().contains(0, 1));
      CHECK(selection.mask().contains(1, 1));

      document.beginStroke(0);
      selection.turn(document, true, false);
      selection.finishMove(document.endStroke());
      CHECK(!selection.mask().contains(0, 0));
      CHECK(selection.mask().contains(0, 1));
    }

    SECTION("stretch")
    {
      document.beginStroke(0);
      selection.reshape(document, SelectionShape{PaintRect{0, 0, 4, 2}}, false);
      selection.finishMove(document.endStroke());
      CHECK(selection.mask().contains(3, 0));
      CHECK(selection.mask().contains(1, 1));
      CHECK(!selection.mask().contains(2, 1));
    }

    SECTION("erase only their pixels")
    {
      document.beginStroke(0);
      selection.erase(document);
      document.endStroke();
      CHECK(shape(document) == Shape{".....", ".bbbb", "....."});
      CHECK(selection.mask() == corner);
    }
  }

  SECTION("copy")
  {
    const auto& layer = document.layers().front().image();
    CHECK(selection.copy(layer, false) == std::nullopt);

    selection.select(
      merge(PaintMask{PaintRect{0, 0, 2, 1}}, PaintMask{PaintRect{0, 0, 1, 2}}));
    const auto copied = selection.copy(layer, false);
    REQUIRE(copied);
    CHECK(copied->x == 0);
    CHECK(copied->image.pixel(1, 0) == Red);
    CHECK(copied->image.pixel(0, 1) == Blue);
    CHECK(copied->image.pixel(1, 1) == Clear);

    SECTION("without what the pixels cover")
    {
      move(document, selection, 0, 1);
      const auto copiedAgain = selection.copy(layer, false);
      REQUIRE(copiedAgain);
      CHECK(copiedAgain->y == 1);
      CHECK(copiedAgain->image.pixel(1, 1) == Clear);
    }

    SECTION("across the edges of a repeated image")
    {
      selection.select({4, 0, 2, 1});
      const auto wrapped = selection.copy(layer, true);
      REQUIRE(wrapped);
      CHECK(wrapped->image.width() == 2);
      CHECK(wrapped->image.pixel(1, 0) == Red);
    }

    SECTION("and paste")
    {
      auto pixels = *copied;
      pixels.x = 3;
      pixels.y = 1;
      document.beginStroke(0);
      selection.paste(document, pixels, false);
      CHECK(document.endStroke());
      CHECK(shape(document) == Shape{"rr...", "bbbrr", "...b."});
      CHECK(selection.mask() == pixels.mask.translated(3, 1));

      // What the pasted pixels cover comes back
      move(document, selection, 0, 1);
      CHECK(shape(document) == Shape{"rr...", "bbbbb", "...rr"});

      document.undo();
      CHECK(selection.undoMove());
      document.undo();
      CHECK(!selection.undoMove());
      CHECK(shape(document) == Shape{"rr...", "bbbbb", "....."});
    }
  }
}

} // namespace tb::paint
