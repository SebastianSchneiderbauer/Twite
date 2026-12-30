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

#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::paint
{
namespace
{

using Pixels = std::vector<unsigned char>;

const auto Red = RgbaB{255, 0, 0, 255};
const auto Green = RgbaB{0, 255, 0, 255};
const auto Blue = RgbaB{0, 0, 255, 255};

PaintImage filled(const int width, const int height, const RgbaB& color)
{
  auto image = PaintImage{width, height};
  image.fillRect(image.bounds(), color);
  return image;
}

PaintRect fill(
  PaintDocument& document,
  const size_t layerIndex,
  const PaintRect& rect,
  const RgbaB& color,
  const size_t frame = 0)
{
  document.beginStroke(layerIndex, frame);
  const auto changed =
    document.draw([&](auto& image) { return image.fillRect(rect, color); });
  document.endStroke();
  return changed;
}

RgbaB flattenedPixel(
  const PaintDocument& document, const int x, const int y, const size_t frame = 0)
{
  const auto pixels = document.flatten({x, y, 1, 1}, frame);
  return RgbaB{pixels[0], pixels[1], pixels[2], pixels[3]};
}

std::vector<std::string> layerNames(const PaintDocument& document)
{
  auto result = std::vector<std::string>{};
  for (const auto& layer : document.layers())
  {
    result.push_back(layer.name());
  }
  return result;
}

} // namespace

TEST_CASE("PaintDocument")
{
  using Names = std::vector<std::string>;

  auto document = PaintDocument{filled(4, 2, Blue)};
  const auto bounds = PaintRect{0, 0, 4, 2};

  SECTION("mergeLayerDown")
  {
    document.addLayer(1, "Middle");
    document.addLayer(2, "Top");
    document.beginStroke(1);
    document.draw(
      [](auto& image) { return image.setPixel(1, 0, RgbaB{255, 0, 0, 255}); });
    document.endStroke();
    document.setLayerOpacity(1, 100);

    const auto before = document.flatten(bounds);
    CHECK(document.mergeLayerDown(1) == bounds);
    REQUIRE(document.layers().size() == 2);
    CHECK(document.layers()[0].name() == "Background");
    CHECK(document.layers()[0].opacity() == 255);
    CHECK(document.layers()[1].name() == "Top");
    CHECK(document.flatten(bounds) == before);

    document.undo();
    REQUIRE(document.layers().size() == 3);
    CHECK(document.layers()[1].opacity() == 100);
    CHECK(document.flatten(bounds) == before);
  }

  SECTION("animation")
  {
    const auto settings = AnimationSettings{4.0, 1.0, 2.0, 3.0};
    const auto frameColors = [&]() {
      auto result = std::vector<RgbaB>{};
      for (size_t i = 0; i < document.frameCount(); ++i)
      {
        result.push_back(flattenedPixel(document, 0, 0, i));
      }
      return result;
    };
    using Colors = std::vector<RgbaB>;
    const auto Clear = RgbaB{0, 0, 0, 0};

    CHECK(document.frameCount() == 1);
    CHECK(document.animation() == std::nullopt);
    CHECK(document.removeAnimation().empty());
    CHECK(!document.isModified());

    CHECK(document.setAnimation(settings).empty());
    CHECK(document.animation() == settings);
    CHECK(document.frameCount() == 1);
    CHECK(document.isModified());

    // the same settings are not another step
    document.markAsSaved();
    document.setAnimation(settings);
    CHECK(!document.isModified());

    SECTION("settings can be undone")
    {
      document.setAnimation({});
      CHECK(document.undo() == bounds);
      CHECK(document.animation() == settings);
      document.undo();
      CHECK(document.animation() == std::nullopt);
      document.redo();
      CHECK(document.animation() == settings);
    }

    SECTION("frames can be added, moved and removed")
    {
      CHECK(document.duplicateFrame(0) == bounds);
      fill(document, 0, bounds, Red, 1);
      CHECK(frameColors() == Colors{Blue, Red});

      CHECK(document.addFrame(1) == bounds);
      CHECK(frameColors() == Colors{Blue, Clear, Red});

      CHECK(document.moveFrame(0, 2) == bounds);
      CHECK(frameColors() == Colors{Clear, Red, Blue});
      CHECK(document.moveFrame(1, 1).empty());

      CHECK(document.removeFrame(0) == bounds);
      CHECK(frameColors() == Colors{Red, Blue});

      document.undo();
      document.undo();
      CHECK(frameColors() == Colors{Blue, Clear, Red});
      document.undo();
      CHECK(document.undoFrame() == 1);
      document.undo();
      CHECK(frameColors() == Colors{Blue, Blue});
      CHECK(document.undoFrame() == std::nullopt);
      CHECK(document.redoFrame() == 1);
      document.undo();
      CHECK(frameColors() == Colors{Blue});
      CHECK(document.redoFrame() == std::nullopt);

      while (document.canRedo())
      {
        document.redo();
      }
      CHECK(frameColors() == Colors{Red, Blue});
    }

    SECTION("every layer has all frames")
    {
      document.duplicateFrame(0);
      document.addLayer(1, "Top");
      fill(document, 1, {0, 0, 1, 1}, Green, 1);
      CHECK(document.layers()[1].frameCount() == 2);
      CHECK(frameColors() == Colors{Blue, Green});

      document.setLayerVisible(1, false);
      CHECK(frameColors() == Colors{Blue, Blue});
      document.setLayerVisible(1, true);

      document.mergeLayerDown(1);
      CHECK(document.layers().size() == 1);
      CHECK(frameColors() == Colors{Blue, Green});
    }

    SECTION("removeAnimation keeps the first frame")
    {
      document.addFrame(0);
      fill(document, 0, bounds, Green, 0);
      CHECK(document.removeAnimation() == bounds);
      CHECK(frameColors() == Colors{Green});
      CHECK(document.animation() == std::nullopt);

      document.undo();
      CHECK(frameColors() == Colors{Green, Blue});
      CHECK(document.animation() == settings);
    }

    SECTION("cropRepeated keeps it")
    {
      document.addFrame(1);
      fill(document, 0, bounds, Red, 1);
      const auto cropped = cropRepeated(document, {3, 1, 2, 2});
      CHECK(cropped.animation() == settings);
      REQUIRE(cropped.frameCount() == 2);
      CHECK(flattenedPixel(cropped, 1, 1, 0) == Blue);
      CHECK(flattenedPixel(cropped, 1, 1, 1) == Red);
    }
  }

  SECTION("constructor with layers")
  {
    auto layers = std::vector<PaintLayer>{};
    layers.emplace_back("Bottom", filled(4, 2, Blue));
    layers.emplace_back("Top", filled(4, 2, Blue), false, uint8_t(128));

    const auto layered = PaintDocument{std::move(layers)};
    CHECK(layered.bounds() == bounds);
    REQUIRE(layered.layers().size() == 2);
    CHECK(layered.layers()[0].visible());
    CHECK(layered.layers()[1].name() == "Top");
    CHECK(!layered.layers()[1].visible());
    CHECK(layered.layers()[1].opacity() == 128);
    CHECK(!layered.isModified());
  }

  SECTION("constructor")
  {
    CHECK(document.width() == 4);
    CHECK(document.height() == 2);
    CHECK(document.bounds() == bounds);
    CHECK(!document.canUndo());
    CHECK(!document.canRedo());

    REQUIRE(document.layers().size() == 1);
    CHECK(document.layers()[0].name() == "Background");
    CHECK(document.layers()[0].visible());
    CHECK(document.layers()[0].opacity() == 255);
    CHECK(document.layers()[0].image().pixel(0, 0) == Blue);
  }

  SECTION("layers can be added, moved and removed")
  {
    CHECK(document.addLayer(1, "A") == bounds);
    CHECK(document.addLayer(2, "B") == bounds);
    CHECK(layerNames(document) == Names{"Background", "A", "B"});
    CHECK(flattenedPixel(document, 0, 0) == Blue);

    CHECK(document.moveLayer(0, 2) == bounds);
    CHECK(layerNames(document) == Names{"A", "B", "Background"});
    CHECK(document.moveLayer(2, 1) == bounds);
    CHECK(layerNames(document) == Names{"A", "Background", "B"});
    CHECK(document.moveLayer(1, 1) == PaintRect{});

    CHECK(document.removeLayer(1) == bounds);
    CHECK(layerNames(document) == Names{"A", "B"});
    CHECK(flattenedPixel(document, 0, 0) == RgbaB{0, 0, 0, 0});

    document.undo();
    CHECK(layerNames(document) == Names{"A", "Background", "B"});
    CHECK(flattenedPixel(document, 0, 0) == Blue);
    document.undo();
    document.undo();
    CHECK(layerNames(document) == Names{"Background", "A", "B"});
    document.undo();
    document.undo();
    CHECK(layerNames(document) == Names{"Background"});
    CHECK(!document.canUndo());
  }

  SECTION("layer properties")
  {
    document.addLayer(1, "A");
    fill(document, 1, bounds, Red);
    CHECK(flattenedPixel(document, 0, 0) == Red);

    CHECK(document.setLayerVisible(1, false) == bounds);
    CHECK(flattenedPixel(document, 0, 0) == Blue);
    document.undo();
    CHECK(flattenedPixel(document, 0, 0) == Red);

    CHECK(document.setLayerOpacity(1, 128) == bounds);
    CHECK(flattenedPixel(document, 0, 0) == RgbaB{128, 0, 127, 255});
    document.undo();
    CHECK(flattenedPixel(document, 0, 0) == Red);

    // a new name does not change how the document looks
    CHECK(document.setLayerName(1, "B") == PaintRect{});
    CHECK(layerNames(document) == Names{"Background", "B"});
    document.undo();
    CHECK(layerNames(document) == Names{"Background", "A"});

    // setting the current value is not a step
    document.setLayerVisible(1, true);
    document.setLayerOpacity(1, 255);
    document.setLayerName(1, "A");
    CHECK(document.canRedo());
  }

  SECTION("a stroke is one undo step")
  {
    document.beginStroke(0);
    CHECK(document.strokeActive());
    CHECK(document.draw([](auto& image) {
      return image.setPixel(1, 0, Red);
    }) == PaintRect{1, 0, 1, 1});
    CHECK(document.draw([](auto& image) {
      return image.setPixel(3, 1, Red);
    }) == PaintRect{3, 1, 1, 1});

    // changes are visible during the stroke
    CHECK(flattenedPixel(document, 1, 0) == Red);
    CHECK(!document.canUndo());

    document.endStroke();
    CHECK(!document.strokeActive());
    CHECK(document.canUndo());

    CHECK(document.undo() == PaintRect{1, 0, 3, 2});
    CHECK(document.flatten(bounds) == filled(4, 2, Blue).pixels(bounds));
    CHECK(!document.canUndo());

    CHECK(document.redo() == PaintRect{1, 0, 3, 2});
    CHECK(flattenedPixel(document, 1, 0) == Red);
    CHECK(flattenedPixel(document, 2, 0) == Blue);
    CHECK(flattenedPixel(document, 3, 1) == Red);
    CHECK(!document.canRedo());
  }

  SECTION("a stroke that changes nothing is not an undo step")
  {
    document.beginStroke(0);
    document.endStroke();
    CHECK(!document.canUndo());

    fill(document, 0, bounds, Blue);
    CHECK(!document.canUndo());
  }

  SECTION("cancelStroke")
  {
    document.beginStroke(0);
    document.draw([](auto& image) { return image.setPixel(1, 0, Red); });
    document.draw([](auto& image) { return image.setPixel(2, 0, Red); });

    CHECK(document.cancelStroke() == PaintRect{1, 0, 2, 1});
    CHECK(!document.strokeActive());
    CHECK(!document.canUndo());
    CHECK(document.flatten(bounds) == filled(4, 2, Blue).pixels(bounds));
  }

  SECTION("a new step discards the steps that were undone")
  {
    fill(document, 0, {0, 0, 1, 1}, Red);
    fill(document, 0, {1, 0, 1, 1}, Red);
    document.undo();
    REQUIRE(document.canRedo());

    fill(document, 0, {2, 0, 1, 1}, Green);
    CHECK(!document.canRedo());
    CHECK(flattenedPixel(document, 1, 0) == Blue);

    document.undo();
    document.undo();
    CHECK(!document.canUndo());
    CHECK(document.flatten(bounds) == filled(4, 2, Blue).pixels(bounds));
  }

  SECTION("isModified")
  {
    CHECK(!document.isModified());

    document.beginStroke(0);
    CHECK(document.isModified());
    document.cancelStroke();
    CHECK(!document.isModified());

    fill(document, 0, {0, 0, 1, 1}, Red);
    CHECK(document.isModified());

    document.markAsSaved();
    CHECK(!document.isModified());
    CHECK(document.canUndo());

    document.undo();
    CHECK(document.isModified());

    SECTION("returning to the saved state")
    {
      document.redo();
      CHECK(!document.isModified());
    }

    SECTION("the saved state was discarded")
    {
      fill(document, 0, {1, 0, 1, 1}, Red);
      CHECK(document.isModified());
      document.undo();
      CHECK(document.isModified());
    }
  }

  SECTION("undo and redo across a removed layer")
  {
    document.addLayer(1, "A");
    fill(document, 1, {0, 0, 1, 1}, Red);
    document.removeLayer(1);
    CHECK(flattenedPixel(document, 0, 0) == Blue);

    document.undo();
    CHECK(flattenedPixel(document, 0, 0) == Red);
    document.undo();
    CHECK(flattenedPixel(document, 0, 0) == Blue);

    document.redo();
    CHECK(flattenedPixel(document, 0, 0) == Red);
    document.redo();
    CHECK(flattenedPixel(document, 0, 0) == Blue);
    CHECK(layerNames(document) == Names{"Background"});
  }

  SECTION("flatten returns the requested rectangle")
  {
    fill(document, 0, {1, 1, 1, 1}, Red);
    fill(document, 0, {2, 1, 1, 1}, Green);

    CHECK(document.flatten({1, 1, 2, 1}) == Pixels{255, 0, 0, 255, 0, 255, 0, 255});
    CHECK(document.flatten({}).empty());
  }

  SECTION("a clipped stroke only changes the pixels within the clip")
  {
    const auto clip =
      merge(PaintMask{PaintRect{0, 0, 1, 1}}, PaintMask{PaintRect{2, 0, 1, 1}});
    const auto color = RgbaB{1, 2, 3, 255};
    const auto before = document.layers().front().image().pixel(1, 0);

    document.beginStroke(0, 0, clip);
    CHECK(document.draw([&](auto& image) {
      return image.fillRect(bounds, color);
    }) == PaintRect{0, 0, 3, 1});
    CHECK(document.draw([&](auto& image) {
      return image.setPixel(1, 0, color);
    }) == PaintRect{});
    CHECK(document.endStroke());

    const auto& image = document.layers().front().image();
    CHECK(image.pixel(0, 0) == color);
    CHECK(image.pixel(1, 0) == before);
    CHECK(image.pixel(2, 0) == color);

    document.undo();
    CHECK(image.pixel(0, 0) != color);
  }
}

TEST_CASE("cropRepeated")
{
  auto bottom = PaintImage{2, 2};
  bottom.setPixel(0, 0, Red);
  auto layers = std::vector<PaintLayer>{};
  layers.emplace_back("Bottom", std::move(bottom));
  layers.emplace_back("Top", PaintImage{2, 2}, false, uint8_t(100));
  const auto document = PaintDocument{std::move(layers)};

  const auto result = cropRepeated(document, {-1, 2, 4, 1});
  CHECK(result.bounds() == PaintRect{0, 0, 4, 1});
  CHECK(!result.isModified());
  CHECK(!result.canUndo());
  REQUIRE(result.layers().size() == 2);
  CHECK(result.layers()[1].name() == "Top");
  CHECK(!result.layers()[1].visible());
  CHECK(result.layers()[1].opacity() == 100);

  const auto& image = result.layers()[0].image();
  CHECK(image.pixel(0, 0) == RgbaB{0, 0, 0, 0});
  CHECK(image.pixel(1, 0) == Red);
  CHECK(image.pixel(2, 0) == RgbaB{0, 0, 0, 0});
  CHECK(image.pixel(3, 0) == Red);
}

TEST_CASE("PaintDocument: resize")
{
  auto layers = std::vector<PaintLayer>{};
  layers.emplace_back("Bottom", std::vector{filled(4, 2, Red), filled(4, 2, Green)});
  layers.emplace_back("Top", std::vector(2, PaintImage{4, 2}), false, uint8_t(100));
  auto document = PaintDocument{std::move(layers), AnimationSettings{}};
  fill(document, 0, {3, 1, 1, 1}, Blue);

  SECTION("cuts and extends all layers and frames")
  {
    // One column less on the left, one row more at the top, and two more at the bottom
    CHECK(document.resize({1, -1, 3, 5}) == PaintRect{0, 0, 3, 5});
    CHECK(document.bounds() == PaintRect{0, 0, 3, 5});
    REQUIRE(document.layers().size() == 2);
    CHECK(document.layers()[1].name() == "Top");
    CHECK(!document.layers()[1].visible());
    CHECK(document.layers()[1].opacity() == 100);
    for (const auto& layer : document.layers())
    {
      CHECK(layer.image(0).bounds() == document.bounds());
      CHECK(layer.image(1).bounds() == document.bounds());
    }

    CHECK(flattenedPixel(document, 0, 0) == RgbaB{0, 0, 0, 0});
    CHECK(flattenedPixel(document, 0, 1) == Red);
    CHECK(flattenedPixel(document, 2, 2) == Blue);
    CHECK(flattenedPixel(document, 2, 3) == RgbaB{0, 0, 0, 0});
    CHECK(flattenedPixel(document, 2, 2, 1) == Green);
  }

  SECTION("is one step of the undo history")
  {
    document.resize({2, 0, 2, 2});
    fill(document, 0, {0, 0, 1, 1}, Green);

    document.undo();
    CHECK(document.undo() == PaintRect{0, 0, 4, 2});
    CHECK(document.bounds() == PaintRect{0, 0, 4, 2});
    CHECK(flattenedPixel(document, 0, 0) == Red);
    CHECK(flattenedPixel(document, 3, 1) == Blue);

    document.undo();
    CHECK(flattenedPixel(document, 3, 1) == Red);
    CHECK(!document.isModified());

    document.redo();
    CHECK(document.redo() == PaintRect{0, 0, 2, 2});
    document.redo();
    CHECK(flattenedPixel(document, 0, 0) == Green);
    CHECK(flattenedPixel(document, 1, 1) == Blue);
  }

  SECTION("can lose everything")
  {
    document.resize({10, 10, 2, 2});
    CHECK(document.flatten(document.bounds()) == Pixels(16, 0));
  }

  SECTION("does nothing if the size stays the same")
  {
    document.undo();
    CHECK(document.resize({0, 0, 4, 2}) == PaintRect{});
    CHECK(!document.canUndo());
  }
}

TEST_CASE("PaintDocument: the first frame operation starts the animation")
{
  auto document = PaintDocument{PaintImage{2, 2}};
  document.addFrame(1);
  CHECK(document.animation() == AnimationSettings{});
  CHECK(document.frameCount() == 2);

  document.undo();
  CHECK(document.animation() == std::nullopt);
  CHECK(document.frameCount() == 1);
  CHECK(!document.canUndo());
}

} // namespace tb::paint
