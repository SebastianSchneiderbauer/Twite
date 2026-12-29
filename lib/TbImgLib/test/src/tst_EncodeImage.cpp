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

#include "img/DecodeImage.h"
#include "img/EncodeImage.h"
#include "img/Image.h"

#include "kd/result.h"

#include <string>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace tb::img
{
namespace
{

Image makeImage(const size_t width, const size_t height, const bool opaque)
{
  auto image = Image{width, height, {}, ImageAlphaDomain::Opaque};
  for (size_t i = 0; i < width * height; ++i)
  {
    image.pixels.push_back(static_cast<unsigned char>(i * 7));
    image.pixels.push_back(static_cast<unsigned char>(i * 13 + 50));
    image.pixels.push_back(static_cast<unsigned char>(i * 29 + 100));
    image.pixels.push_back(opaque ? 255 : static_cast<unsigned char>(i * 85));
  }
  return image;
}

Result<Image> decode(const std::string& data)
{
  return decodeImage(reinterpret_cast<const unsigned char*>(data.data()), data.size());
}

} // namespace

TEST_CASE("encodeImage")
{
  SECTION("keeps all pixels")
  {
    const auto extension = GENERATE(".png", ".tga", ".PNG");
    const auto opaque = GENERATE(true, false);
    CAPTURE(extension, opaque);

    CHECK(canEncodeImage(extension));

    // The rows of a 24 bit image with an odd width are padded in memory
    const auto image = makeImage(5, 3, opaque);
    const auto decoded =
      encodeImage(image, extension) | kdl::and_then(decode) | kdl::value();
    CHECK(decoded.width == 5);
    CHECK(decoded.height == 3);
    CHECK(decoded.pixels == image.pixels);
    CHECK((decoded.alphaDomain == ImageAlphaDomain::Opaque) == opaque);
  }

  SECTION("refuses formats that would change pixels, and unknown formats")
  {
    const auto extension = GENERATE(".jpg", ".wal", "");
    CAPTURE(extension);
    CHECK(!canEncodeImage(extension));
    CHECK(encodeImage(makeImage(2, 2, true), extension).is_error());
  }

  SECTION("refuses invalid images")
  {
    CHECK(encodeImage(Image{}, ".png").is_error());

    auto image = makeImage(2, 2, true);
    image.pixels.pop_back();
    CHECK(encodeImage(image, ".png").is_error());
  }
}

} // namespace tb::img
