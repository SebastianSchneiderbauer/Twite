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

#include <string>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace tb::ui
{
namespace
{

const auto Settings = paint::AnimationSettings{12.5, -16.0, 0.25, 2.0};

GodotMaterial makeMaterial(const bool seeThrough)
{
  return {
    "res://textures_anim/twite_solid.gdshader",
    "res://textures_anim/base/screen.png",
    4,
    Settings,
    seeThrough,
    ""};
}

} // namespace

TEST_CASE("writeGodotMaterial")
{
  SECTION("solid textures use the shader directly")
  {
    CHECK(
      writeGodotMaterial(makeMaterial(false))
      == R"([gd_resource type="ShaderMaterial" load_steps=3 format=3]

[ext_resource type="Shader" path="res://textures_anim/twite_solid.gdshader" id="1"]
[ext_resource type="Texture2D" path="res://textures_anim/base/screen.png" id="2"]

[resource]
shader = ExtResource("1")
shader_parameter/frames_tex = ExtResource("2")
shader_parameter/frame_count = 4
shader_parameter/fps = 12.5
shader_parameter/scroll = Vector2(-16, 0.25)
shader_parameter/glow = 2.0
)");
  }

  SECTION("see-through textures have an invisible standard material in front")
  {
    CHECK(
      writeGodotMaterial(makeMaterial(true))
      == R"([gd_resource type="StandardMaterial3D" load_steps=4 format=3]

[ext_resource type="Shader" path="res://textures_anim/twite_solid.gdshader" id="1"]
[ext_resource type="Texture2D" path="res://textures_anim/base/screen.png" id="2"]

[sub_resource type="ShaderMaterial" id="1"]
shader = ExtResource("1")
shader_parameter/frames_tex = ExtResource("2")
shader_parameter/frame_count = 4
shader_parameter/fps = 12.5
shader_parameter/scroll = Vector2(-16, 0.25)
shader_parameter/glow = 2.0

[resource]
transparency = 1
albedo_color = Color(0, 0, 0, 0.001)
next_pass = SubResource("1")
)");
  }

  SECTION("can be read again")
  {
    auto material = makeMaterial(GENERATE(true, false));
    material.uid = "uid://d0myi32qydsad";
    material.stripPath = R"(res://a "b" \ c.png)";

    const auto result = readGodotMaterial(writeGodotMaterial(material));
    REQUIRE(result);
    CHECK(result->frameCount == 4);
    CHECK(result->settings == Settings);
    CHECK(result->uid == "uid://d0myi32qydsad");
  }
}

TEST_CASE("readGodotMaterial")
{
  SECTION("reads a material that Godot has saved again")
  {
    const auto result =
      readGodotMaterial(R"([gd_resource type="StandardMaterial3D" format=3 uid="uid://b1"]

[ext_resource type="Texture2D" uid="uid://c2" path="res://anim/screen.png" id="1_ab"]
[ext_resource type="Shader" uid="uid://d3" path="res://anim/twite_blend.gdshader" id="2_cd"]

[sub_resource type="ShaderMaterial" id="ShaderMaterial_4eii3"]
render_priority = 0
shader = ExtResource("2_cd")
shader_parameter/glow = 1e-05
shader_parameter/scroll = Vector2(0, -3.5)
shader_parameter/frames_tex = ExtResource("1_ab")
shader_parameter/frame_count = 3

[resource]
next_pass = SubResource("ShaderMaterial_4eii3")
transparency = 1
)");
    REQUIRE(result);
    CHECK(result->uid == "uid://b1");
    CHECK(result->frameCount == 3);
    // Godot leaves out what has the default value
    CHECK(result->settings == paint::AnimationSettings{8.0, 0.0, -3.5, 0.00001});
  }

  SECTION("ignores invalid values")
  {
    const auto result = readGodotMaterial(
      "[ext_resource type=\"Shader\" path=\"res://twite_solid.gdshader\" id=\"1\"]\r\n"
      "shader_parameter/frame_count = -2\r\n"
      "shader_parameter/fps = fast\r\n"
      "shader_parameter/scroll = Vector2(1)\r\n"
      "shader_parameter/glow\r\n");
    REQUIRE(result);
    CHECK(result->frameCount == 1);
    CHECK(result->settings == paint::AnimationSettings{});
  }

  SECTION("refuses the materials of others")
  {
    CHECK(!readGodotMaterial(""));
    CHECK(!readGodotMaterial(R"([gd_resource type="StandardMaterial3D" format=3]

[ext_resource type="Texture2D" path="res://twite_solid.gdshader.png" id="1"]

[resource]
albedo_texture = ExtResource("1")
)"));
    CHECK(!readGodotMaterial(R"([gd_resource type="ShaderMaterial" format=3]

[ext_resource type="Shader" path="res://twite_things/scrollBarrier.gdshader" id="1"]

[resource]
shader = ExtResource("1")
shader_parameter/fps = 0.1
)"));
  }
}

TEST_CASE("godotShader")
{
  using enum img::ImageAlphaDomain;
  const auto contains = [](const auto alphaDomain, const auto& text) {
    return godotShader(alphaDomain).find(text) != std::string::npos;
  };

  CHECK(godotShaderName(Opaque) == "twite_solid.gdshader");
  CHECK(!contains(Opaque, "ALPHA"));
  CHECK(!contains(Opaque, "render_mode"));

  CHECK(godotShaderName(Binary) == "twite_cutout.gdshader");
  CHECK(contains(Binary, "ALPHA = color.a;"));
  CHECK(contains(Binary, "ALPHA_SCISSOR_THRESHOLD = 0.5;"));
  CHECK(!contains(Binary, "render_mode"));

  CHECK(godotShaderName(Graduated) == "twite_blend.gdshader");
  CHECK(contains(Graduated, "ALPHA = color.a;"));
  CHECK(!contains(Graduated, "ALPHA_SCISSOR_THRESHOLD"));
  CHECK(contains(Graduated, "render_mode depth_prepass_alpha;"));
}

TEST_CASE("findGodotProject")
{
  auto env = fs::TestEnvironment{[](auto& e) {
    e.createDirectory("game/textures/base");
    e.createFile("game/project.godot", "");
    e.createDirectory("other/textures");
  }};

  const auto texturePath = env.dir() / "game/textures/base/wall.png";
  CHECK(findGodotProject(texturePath) == env.dir() / "game");
  CHECK(findGodotProject(env.dir() / "other/textures/wall.png") == std::nullopt);

  CHECK(
    godotResourcePath(env.dir() / "game", texturePath) == "res://textures/base/wall.png");
}

} // namespace tb::ui
