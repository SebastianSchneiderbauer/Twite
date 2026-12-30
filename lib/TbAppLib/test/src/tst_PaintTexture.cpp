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

#include "gl/Texture.h"
#include "gl/TextureBuffer.h"
#include "paint/PaintDocument.h"
#include "ui/PaintTexture.h"

#include "kd/result.h"

#include <algorithm>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace tb::ui
{
namespace
{

using Pixels = std::vector<unsigned char>;

gl::Texture makeTexture(
  const size_t width, const size_t height, const GLenum format, const Pixels& pixels)
{
  auto buffer = gl::TextureBuffer{pixels.size()};
  std::ranges::copy(pixels, buffer.data());
  return gl::Texture{
    width, height, RgbaF{}, format, gl::NoEmbeddedDefaults{}, std::move(buffer)};
}

Pixels pixels(const gl::TexturePatch& patch)
{
  return {patch.buffer.data(), patch.buffer.data() + patch.buffer.size()};
}

paint::PaintDocument makeDocument(const int width, const int height, const Pixels& pixels)
{
  return paint::PaintDocument{paint::PaintImage{width, height, pixels}};
}

/** An image in which neighbouring pixels differ, including their alpha. */
paint::PaintDocument makeNoise(const int width, const int height)
{
  auto pixels = Pixels(size_t(width * height * 4));
  auto value = 1u;
  for (auto& byte : pixels)
  {
    value = value * 1103515245u + 12345u;
    byte = static_cast<unsigned char>(value >> 16);
  }
  return makeDocument(width, height, pixels);
}

} // namespace

TEST_CASE("PaintTexture")
{
  SECTION("makePaintImage")
  {
    SECTION("converts every format to RGBA")
    {
      const auto [format, source, expected] = GENERATE(
        std::tuple{
          GLenum(GL_RGBA),
          Pixels{1, 2, 3, 4, 5, 6, 7, 8},
          Pixels{1, 2, 3, 4, 5, 6, 7, 8}},
        std::tuple{
          GLenum(GL_BGRA),
          Pixels{1, 2, 3, 4, 5, 6, 7, 8},
          Pixels{3, 2, 1, 4, 7, 6, 5, 8}},
        std::tuple{
          GLenum(GL_RGB), Pixels{1, 2, 3, 4, 5, 6}, Pixels{1, 2, 3, 255, 4, 5, 6, 255}},
        std::tuple{
          GLenum(GL_BGR), Pixels{1, 2, 3, 4, 5, 6}, Pixels{3, 2, 1, 255, 6, 5, 4, 255}});

      const auto image = makePaintImage(makeTexture(2, 1, format, source)) | kdl::value();
      CHECK(image.bounds() == paint::PaintRect{0, 0, 2, 1});
      CHECK(image.pixels(image.bounds()) == expected);
    }

    SECTION("refuses compressed textures")
    {
      const auto texture =
        makeTexture(4, 4, GL_COMPRESSED_RGBA_S3TC_DXT1_EXT, Pixels(size_t(8)));
      CHECK(makePaintImage(texture).is_error());
    }

    SECTION("refuses textures without pixels")
    {
      CHECK(makePaintImage(gl::Texture{4, 4}).is_error());
    }
  }

  SECTION("makeTexturePatches")
  {
    SECTION("uses the format of the texture")
    {
      const auto [format, expected] = GENERATE(
        std::pair{GLenum(GL_RGBA), Pixels{1, 2, 3, 255}},
        std::pair{GLenum(GL_BGRA), Pixels{3, 2, 1, 255}},
        std::pair{GLenum(GL_RGB), Pixels{1, 2, 3}},
        std::pair{GLenum(GL_BGR), Pixels{3, 2, 1}});

      const auto document = makeDocument(1, 1, {1, 2, 3, 255});
      const auto patches = makeTexturePatches(document, {0, 0, 1, 1}, format, 1);
      REQUIRE(patches.size() == 1);
      CHECK(pixels(patches.front()) == expected);
    }

    SECTION("creates no patches for an empty or outside rectangle")
    {
      const auto document = makeNoise(4, 4);
      CHECK(makeTexturePatches(document, {}, GL_RGBA, 1).empty());
      CHECK(makeTexturePatches(document, {4, 0, 2, 2}, GL_RGBA, 1).empty());
    }

    SECTION("averages the smaller mip levels")
    {
      const auto document =
        makeDocument(2, 2, {10, 0, 0, 255, 20, 0, 0, 255, 30, 0, 0, 255, 40, 0, 0, 255});
      const auto patches = makeTexturePatches(document, {0, 0, 1, 1}, GL_RGBA, 2);
      REQUIRE(patches.size() == 2);
      CHECK(patches[1].mipLevel == 1);
      CHECK(pixels(patches[1]) == Pixels{25, 0, 0, 255});
    }

    SECTION("transparent pixels don't change the colour of smaller mip levels")
    {
      const auto document = makeDocument(2, 1, {200, 100, 50, 255, 0, 0, 0, 0});
      const auto patches = makeTexturePatches(document, {0, 0, 2, 1}, GL_RGBA, 2);
      REQUIRE(patches.size() == 2);
      CHECK(pixels(patches[1]) == Pixels{200, 100, 50, 128});
    }

    SECTION("a part has the same pixels as the whole image")
    {
      const auto [width, height] = GENERATE(
        std::pair{16, 16},
        std::pair{1, 1},
        std::pair{13, 7},
        std::pair{1, 9},
        std::pair{32, 2});
      const auto mipLevelCount = GENERATE(size_t(1), size_t(4), size_t(6));
      CAPTURE(width, height, mipLevelCount);

      const auto document = makeNoise(width, height);
      const auto whole =
        makeTexturePatches(document, document.bounds(), GL_RGBA, mipLevelCount);
      REQUIRE(whole.size() == mipLevelCount);

      auto allInside = true;
      auto allEqual = true;
      auto allCovered = true;
      for (auto y = 0; y < height; ++y)
      {
        for (auto x = 0; x < width; ++x)
        {
          const auto patches =
            makeTexturePatches(document, {x, y, 1, 1}, GL_RGBA, mipLevelCount);
          for (const auto& patch : patches)
          {
            const auto& full = whole[patch.mipLevel];
            const auto size =
              gl::sizeAtMipLevel(size_t(width), size_t(height), patch.mipLevel);
            allInside = allInside && patch.x + patch.width <= size.x()
                        && patch.y + patch.height <= size.y();
            for (size_t py = 0; py < patch.height; ++py)
            {
              const auto* actual = patch.buffer.data() + py * patch.width * 4;
              const auto* expected =
                full.buffer.data() + ((patch.y + py) * full.width + patch.x) * 4;
              allEqual =
                allEqual && std::equal(actual, actual + patch.width * 4, expected);
            }
          }

          // Every smaller pixel that is averaged from the changed one must be updated
          for (size_t level = 0; level < mipLevelCount; ++level)
          {
            const auto size = gl::sizeAtMipLevel(size_t(width), size_t(height), level);
            const auto mx = size_t(x) >> level;
            const auto my = size_t(y) >> level;
            if (mx < size.x() && my < size.y())
            {
              allCovered =
                allCovered && std::ranges::any_of(patches, [&](const auto& patch) {
                  return patch.mipLevel == level && mx >= patch.x && my >= patch.y
                         && mx < patch.x + patch.width && my < patch.y + patch.height;
                });
            }
          }
        }
      }
      CHECK(allInside);
      CHECK(allEqual);
      CHECK(allCovered);
    }
  }
}

TEST_CASE("ShownFrame")
{
  // Two frames of three pixels in a row
  auto images = std::vector<paint::PaintImage>{};
  images.emplace_back(3, 1, Pixels{1, 0, 0, 255, 2, 0, 0, 255, 3, 0, 0, 255});
  images.emplace_back(3, 1, Pixels{4, 0, 0, 255, 5, 0, 0, 255, 6, 0, 0, 0});
  auto layers = std::vector<paint::PaintLayer>{};
  layers.emplace_back("Background", std::move(images));
  const auto document =
    paint::PaintDocument{std::move(layers), paint::AnimationSettings{}};

  const auto shownReds = [&](const ShownFrame& shownFrame) {
    const auto shown = flatten(document, document.bounds(), shownFrame);
    return Pixels{shown[0], shown[4], shown[8]};
  };

  SECTION("flatten")
  {
    CHECK(shownReds({}) == Pixels{1, 2, 3});
    CHECK(shownReds({0, 1, 0}) == Pixels{3, 1, 2});
    CHECK(shownReds({0, -1, 0}) == Pixels{2, 3, 1});
    CHECK(shownReds({0, 7, 5}) == Pixels{3, 1, 2});
    CHECK(shownReds({1, 0, 0})[0] == 4);
    CHECK(flatten(document, {1, 0, 1, 1}, {0, 1, 0}) == Pixels{1, 0, 0, 255});
  }

  SECTION("shownRect")
  {
    const auto rect = paint::PaintRect{1, 0, 1, 1};
    CHECK(shownRect(document, rect, {1, 0, 0}) == rect);
    CHECK(shownRect(document, rect, {0, 1, 0}) == document.bounds());
    CHECK(shownRect(document, {}, {0, 1, 0}).empty());
  }

  SECTION("makeTexturePatches")
  {
    const auto patches =
      makeTexturePatches(document, {0, 0, 1, 1}, GL_RGBA, 1, ShownFrame{0, 1, 0});
    REQUIRE(patches.size() == 1);
    CHECK(pixels(patches[0]) == Pixels{3, 0, 0, 255, 1, 0, 0, 255, 2, 0, 0, 255});
  }

  SECTION("alphaDomain")
  {
    CHECK(alphaDomain(document, document.bounds(), 0) == img::ImageAlphaDomain::Opaque);
    CHECK(alphaDomain(document, document.bounds(), 1) == img::ImageAlphaDomain::Binary);
    CHECK(alphaDomain(document) == img::ImageAlphaDomain::Binary);
  }
}

} // namespace tb::ui
