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

#include "img/EncodeImage.h"
#include "img/Image.h"
#include "paint/PaintDocument.h"
#include "ui/OpenRaster.h"

#include "kd/result.h"

#include <miniz.h>

#include <string>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{
namespace
{

const auto Red = RgbaB{255, 0, 0, 255};
const auto Blue = RgbaB{0, 0, 255, 255};
const auto Clear = RgbaB{0, 0, 0, 0};

paint::PaintImage filled(const int width, const int height, const RgbaB& color)
{
  auto image = paint::PaintImage{width, height};
  image.fillRect(image.bounds(), color);
  return image;
}

std::string makePng(const int width, const int height, const RgbaB& color)
{
  const auto image = filled(width, height, color);
  return img::encodeImage(
           img::Image{size_t(width), size_t(height), image.pixels(image.bounds())},
           ".png")
         | kdl::value();
}

std::string makeZip(const std::vector<std::pair<std::string, std::string>>& files)
{
  auto archive = mz_zip_archive{};
  mz_zip_zero_struct(&archive);
  REQUIRE(mz_zip_writer_init_heap(&archive, 0, 0));
  for (const auto& [name, data] : files)
  {
    REQUIRE(mz_zip_writer_add_mem(
      &archive, name.c_str(), data.data(), data.size(), MZ_DEFAULT_LEVEL));
  }
  auto* data = static_cast<void*>(nullptr);
  auto size = size_t(0);
  REQUIRE(mz_zip_writer_finalize_heap_archive(&archive, &data, &size));
  auto result = std::string{static_cast<const char*>(data), size};
  mz_free(data);
  mz_zip_writer_end(&archive);
  return result;
}

std::string makeOra(const std::string& stackXml)
{
  return makeZip({
    {"mimetype", "image/openraster"},
    {"stack.xml", stackXml},
    {"data/red.png", makePng(2, 2, Red)},
    {"data/blue.png", makePng(4, 4, Blue)},
  });
}

} // namespace

TEST_CASE("encodeOpenRaster")
{
  auto layers = std::vector<paint::PaintLayer>{};
  layers.emplace_back("Background", filled(5, 3, Blue));
  layers.emplace_back("Rust & <dirt> \u00fc", filled(5, 3, Red), true, uint8_t(77));
  layers.emplace_back("Hidden", paint::PaintImage{5, 3}, false);
  const auto document = paint::PaintDocument{std::move(layers)};

  const auto contents = encodeOpenRaster(document) | kdl::value();

  SECTION("can be read again")
  {
    const auto decoded = decodeOpenRaster(contents) | kdl::value();
    CHECK(decoded.bounds() == document.bounds());
    CHECK(decoded.flatten(decoded.bounds()) == document.flatten(document.bounds()));
    REQUIRE(decoded.layers().size() == 3);
    for (size_t i = 0; i < 3; ++i)
    {
      const auto& expected = document.layers()[i];
      const auto& actual = decoded.layers()[i];
      CHECK(actual.name() == expected.name());
      CHECK(actual.visible() == expected.visible());
      CHECK(actual.opacity() == expected.opacity());
      CHECK(
        actual.image().pixels(decoded.bounds())
        == expected.image().pixels(document.bounds()));
    }
  }

  SECTION("frames can be read again")
  {
    auto frames = std::vector<paint::PaintImage>{};
    frames.push_back(filled(5, 3, Red));
    frames.push_back(filled(5, 3, Blue));
    auto animatedLayers = std::vector<paint::PaintLayer>{};
    animatedLayers.emplace_back("Bottom", frames);
    animatedLayers.emplace_back("Top", std::move(frames), false, uint8_t(51));
    const auto animated =
      paint::PaintDocument{std::move(animatedLayers), paint::AnimationSettings{}};

    const auto decoded =
      encodeOpenRaster(animated)
      | kdl::and_then([](const auto& data) { return decodeOpenRaster(data); })
      | kdl::value();
    CHECK(decoded.frameCount() == 2);
    CHECK(decoded.animation() == paint::AnimationSettings{});
    REQUIRE(decoded.layers().size() == 2);
    CHECK(decoded.layers()[0].name() == "Bottom");
    CHECK(decoded.layers()[0].image(0).pixel(4, 2) == Red);
    CHECK(decoded.layers()[0].image(1).pixel(4, 2) == Blue);
    CHECK(decoded.layers()[1].name() == "Top");
    CHECK(!decoded.layers()[1].visible());
    CHECK(decoded.layers()[1].opacity() == 51);
    CHECK(decoded.layers()[1].image(1).pixel(4, 2) == Blue);
  }

  SECTION("keeps every opacity")
  {
    for (auto opacity = 0; opacity < 256; ++opacity)
    {
      auto layer = std::vector<paint::PaintLayer>{};
      layer.emplace_back("Layer", filled(1, 1, Red), true, uint8_t(opacity));
      const auto decoded =
        encodeOpenRaster(paint::PaintDocument{std::move(layer)})
        | kdl::and_then([](const auto& data) { return decodeOpenRaster(data); })
        | kdl::value();
      CHECK(decoded.layers()[0].opacity() == opacity);
    }
  }

  SECTION("starts with the uncompressed mime type")
  {
    // Other programs recognize the file by these bytes
    CHECK(contents.substr(30, 24) == "mimetypeimage/openraster");
  }
}

TEST_CASE("decodeOpenRaster")
{
  SECTION("resolves groups and offsets")
  {
    const auto document = decodeOpenRaster(makeOra(R"(<?xml version="1.0"?>
<image w="4" h="4">
  <stack>
    <layer name="Top" src="data/red.png" x="3" y="-1"/>
    <stack visibility="hidden">
      <layer name="In group" src="data/red.png" opacity="0.5"/>
    </stack>
    <layer name="Bottom" src="data/blue.png" composite-op="svg:src-over"/>
  </stack>
</image>)")) | kdl::value();

    REQUIRE(document.layers().size() == 3);
    CHECK(document.layers()[0].name() == "Bottom");
    CHECK(document.layers()[1].name() == "In group");
    CHECK(!document.layers()[1].visible());
    CHECK(document.layers()[1].opacity() == 128);

    const auto& top = document.layers()[2];
    CHECK(top.name() == "Top");
    CHECK(top.visible());
    CHECK(top.image().pixel(3, 0) == Red);
    CHECK(top.image().pixel(2, 0) == Clear);
    CHECK(top.image().pixel(3, 1) == Clear);
  }

  SECTION("only reads a file as an animation if every group is a frame")
  {
    const auto document = decodeOpenRaster(makeOra(R"(<image w="4" h="4"><stack>
      <stack name="Frame 1"><layer name="A" src="data/red.png"/></stack>
      <stack name="Frame 2"><layer name="B" src="data/blue.png"/></stack>
      <layer name="C" src="data/blue.png"/></stack></image>)"))
                          | kdl::value();
    CHECK(document.frameCount() == 1);
    CHECK(document.animation() == std::nullopt);
    CHECK(document.layers().size() == 3);
  }

  SECTION("refuses frames with different layers")
  {
    CHECK(decodeOpenRaster(makeOra(R"(<image w="4" h="4"><stack>
      <stack name="Frame 1"><layer name="A" src="data/red.png"/></stack>
      <stack name="Frame 2"><layer name="B" src="data/blue.png"/></stack>
      </stack></image>)"))
            .is_error());
    CHECK(decodeOpenRaster(makeOra(R"(<image w="4" h="4"><stack>
      <stack name="Frame 1"><layer name="A" src="data/red.png"/></stack>
      <stack name="Frame 2"/></stack></image>)"))
            .is_error());
  }

  SECTION("refuses what a paint document cannot hold")
  {
    CHECK(decodeOpenRaster(makeOra(R"(<image w="4" h="4"><stack>
      <layer src="data/red.png" composite-op="svg:multiply"/></stack></image>)"))
            .is_error());
    CHECK(decodeOpenRaster(makeOra(R"(<image w="4" h="4"><stack><stack opacity="0.5">
      <layer src="data/red.png"/></stack></stack></image>)"))
            .is_error());
  }

  SECTION("refuses broken files")
  {
    CHECK(decodeOpenRaster("").is_error());
    CHECK(decodeOpenRaster("not a zip file").is_error());
    CHECK(decodeOpenRaster(makeZip({{"mimetype", "image/openraster"}})).is_error());
    CHECK(decodeOpenRaster(makeOra("<image")).is_error());
    CHECK(decodeOpenRaster(makeOra(R"(<image w="4" h="4"><stack/></image>)")).is_error());
    CHECK(decodeOpenRaster(makeOra(R"(<image w="4" h="4"><stack>
      <layer src="data/missing.png"/></stack></image>)"))
            .is_error());
    CHECK(decodeOpenRaster(makeOra(R"(<image w="4" h="4"><stack>
      <layer src="data/red.png" opacity="2"/></stack></image>)"))
            .is_error());
    CHECK(decodeOpenRaster(makeOra(R"(<image w="0" h="99999"><stack>
      <layer src="data/red.png"/></stack></image>)"))
            .is_error());
  }
}

TEST_CASE("layerSourcePath")
{
  CHECK(
    layerSourcePath("game/textures/base/wall.png", "textures")
    == "game/textures_src/base/wall.ora");
  CHECK(
    layerSourcePath("textures/game/Textures/wall.v2.tga", "textures")
    == "textures/game/Textures_src/wall.v2.ora");
  CHECK(layerSourcePath("game/models/wall.png", "textures") == "game/models/wall.ora");
  CHECK(layerSourcePath("game/textures", "textures") == "game/textures.ora");
}

TEST_CASE("animationPaths")
{
  const auto paths = animationPaths("game/Textures/base/wall.v2.tga", "textures");
  REQUIRE(paths);
  CHECK(paths->folder == "game/Textures_anim");
  CHECK(paths->strip == "game/Textures_anim/base/wall.v2.png");

  // the strip would replace the texture itself
  CHECK(animationPaths("game/models/wall.png", "textures") == std::nullopt);
}

} // namespace tb::ui
