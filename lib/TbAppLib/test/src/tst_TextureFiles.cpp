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
#include "ui/GodotMaterial.h"
#include "ui/TextureFiles.h"

#include "kd/result.h"

#include <filesystem>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{

TEST_CASE("textureFiles")
{
  const auto material = writeGodotMaterial({
    "res://textures_anim/" + godotShaderName(img::ImageAlphaDomain::Opaque),
    "res://textures_anim/base/wall.png",
    2,
    {},
    false,
    "uid://abc",
  });
  const auto importSettings =
    std::string{"[deps]\nsource_file=\"res://textures/base/wall.png\"\n"};

  auto env = fs::TestEnvironment{[&](auto& e) {
    e.createFile("project.godot", "");
    e.createDirectory("textures/base");
    e.createDirectory("textures_src/base");
    e.createDirectory("textures_anim/base");
    e.createFile("textures/base/wall.png", "texture");
    e.createFile("textures/base/wall.png.import", importSettings);
    e.createFile("textures/base/wall.png.bak", "backup");
    e.createFile("textures/base/wall2.png", "other texture");
    e.createFile("textures/base/wall.tres", material);
    e.createFile("textures_src/base/wall.ora", "layers");
    e.createFile("textures_anim/base/wall.png", "strip");
  }};
  const auto path = env.dir() / "textures/base/wall.png";

  SECTION("finds everything that belongs to a texture")
  {
    CHECK(
      textureFiles(path, "textures")
      == std::vector<std::filesystem::path>{
        path,
        env.dir() / "textures/base/wall.png.import",
        env.dir() / "textures/base/wall.png.bak",
        env.dir() / "textures_src/base/wall.ora",
        env.dir() / "textures/base/wall.tres",
        env.dir() / "textures_anim/base/wall.png",
      });
  }

  SECTION("leaves out the material of someone else")
  {
    env.createFile("textures/base/wall.tres", "[gd_resource type=\"ShaderMaterial\"]");
    CHECK(textureFiles(path, "textures").size() == 4);
  }

  SECTION("moves everything")
  {
    REQUIRE(moveTextureFiles(path, env.dir() / "textures/new/brick.png", "textures")
              .is_success());

    CHECK(textureFiles(path, "textures").empty());
    CHECK(env.loadFile("textures/new/brick.png") == "texture");
    CHECK(env.loadFile("textures/new/brick.png.bak") == "backup");
    CHECK(env.loadFile("textures_src/new/brick.ora") == "layers");
    CHECK(env.loadFile("textures_anim/new/brick.png") == "strip");
    CHECK(env.fileExists("textures/base/wall2.png"));

    CHECK(
      env.loadFile("textures/new/brick.png.import")
      == "[deps]\nsource_file=\"res://textures/new/brick.png\"\n");
    const auto newMaterial = env.loadFile("textures/new/brick.tres");
    CHECK(newMaterial.find("res://textures_anim/new/brick.png") != std::string::npos);
    CHECK(newMaterial.find("base/wall.png") == std::string::npos);
    CHECK(newMaterial.find("uid://abc") != std::string::npos);
  }

  SECTION("moves nothing if a file is in the way")
  {
    env.createDirectory("textures_src/new");
    env.createFile("textures_src/new/brick.ora", "other layers");
    CHECK(moveTextureFiles(path, env.dir() / "textures/new/brick.png", "textures")
            .is_error());

    CHECK(textureFiles(path, "textures").size() == 6);
    CHECK(env.loadFile("textures/base/wall.png.import") == importSettings);
    CHECK(!env.fileExists("textures/new/brick.png"));
    CHECK(env.loadFile("textures_src/new/brick.ora") == "other layers");
  }
}

} // namespace tb::ui
