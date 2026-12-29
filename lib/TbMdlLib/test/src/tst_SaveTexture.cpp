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

#include "fs/TestEnvironment.h"
#include "img/DecodeImage.h"
#include "img/Image.h"
#include "mdl/SaveTexture.h"

#include "kd/result.h"

#include <filesystem>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::mdl
{
namespace
{

using Paths = std::vector<std::filesystem::path>;

img::Image makeImage(const unsigned char value)
{
  return {1, 2, std::vector<unsigned char>(8, value), img::ImageAlphaDomain::Graduated};
}

} // namespace

TEST_CASE("saveTexture")
{
  auto env = fs::TestEnvironment{};
  const auto path = env.dir() / "wall.png";

  const auto pixels = [&](const std::filesystem::path& name) {
    const auto data = env.loadBinaryFile(name);
    return (img::decodeImage(
              reinterpret_cast<const unsigned char*>(data.data()), data.size())
            | kdl::value())
      .pixels;
  };

  SECTION("creates a new file")
  {
    REQUIRE(saveTexture(path, makeImage(10)).is_success());
    CHECK(pixels("wall.png") == makeImage(10).pixels);
    CHECK(env.directoryContents("") == Paths{"wall.png"});
  }

  SECTION("replaces a file and keeps the original")
  {
    env.createFile("wall.png", "original");
    REQUIRE(saveTexture(path, makeImage(10)).is_success());
    REQUIRE(saveTexture(path, makeImage(20)).is_success());

    CHECK(pixels("wall.png") == makeImage(20).pixels);
    CHECK(env.loadBinaryFile("wall.png.bak") == "original");
    CHECK(env.directoryContents("").size() == 2);
  }

  SECTION("leaves the file alone if it cannot be saved")
  {
    env.createFile("wall.jpg", "original");
    CHECK(saveTexture(env.dir() / "wall.jpg", makeImage(10)).is_error());
    CHECK(env.loadBinaryFile("wall.jpg") == "original");
    CHECK(env.directoryContents("") == Paths{"wall.jpg"});

    CHECK(saveTexture(env.dir() / "missing" / "wall.png", makeImage(10)).is_error());
  }

  SECTION("respects write protection")
  {
    env.createFile("wall.png", "original");
    std::filesystem::permissions(path, std::filesystem::perms::owner_read);
    CHECK(saveTexture(path, makeImage(10)).is_error());
    std::filesystem::permissions(path, std::filesystem::perms::owner_all);

    CHECK(env.loadBinaryFile("wall.png") == "original");
    CHECK(env.directoryContents("") == Paths{"wall.png"});
  }

#ifndef _WIN32
  SECTION("writes through a symbolic link")
  {
    env.createDirectory("shared");
    env.createFile("shared/brick.png", "original");
    env.createSymLink(env.dir() / "shared/brick.png", "wall.png");

    REQUIRE(saveTexture(path, makeImage(10)).is_success());
    CHECK(std::filesystem::is_symlink(path));
    CHECK(pixels("shared/brick.png") == makeImage(10).pixels);
    CHECK(env.loadBinaryFile("shared/brick.png.bak") == "original");
  }
#endif
}

} // namespace tb::mdl
