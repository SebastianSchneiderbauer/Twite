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

#include "ui/GodotMaterial.h"

#include "base/Macros.h"
#include "fs/DiskIO.h"
#include "fs/PathInfo.h"

#include "kd/string_format.h"
#include "kd/string_utils.h"

#include <fmt/format.h>

#include <algorithm>
#include <cmath>
#include <vector>

namespace tb::ui
{
namespace
{

constexpr auto ShaderPrefix = std::string_view{"twite_"};
constexpr auto ShaderExtension = std::string_view{".gdshader"};
constexpr auto ParameterPrefix = std::string_view{"shader_parameter/"};

/** Godot only reads a number as a float if it looks like one. */
std::string formatFloat(const double value)
{
  auto result = fmt::format("{}", value);
  return result.find_first_of(".e") == std::string::npos ? result + ".0" : result;
}

std::string quote(const std::string_view str)
{
  auto result = std::string{"\""};
  for (const auto c : str)
  {
    if (c == '"' || c == '\\')
    {
      result += '\\';
    }
    result += c;
  }
  return result + "\"";
}

/** The value of an attribute such as path="res://..." in the header of a section. */
std::string attribute(const std::string_view header, const std::string_view name)
{
  const auto start = fmt::format(" {}=\"", name);
  const auto position = header.find(start);
  if (position == std::string_view::npos)
  {
    return "";
  }

  auto result = std::string{};
  for (auto i = position + start.size(); i < header.size() && header[i] != '"'; ++i)
  {
    if (header[i] == '\\' && i + 1 < header.size())
    {
      ++i;
    }
    result += header[i];
  }
  return result;
}

bool isOurShader(const std::string_view path)
{
  const auto name = path.substr(path.find_last_of('/') + 1);
  return name.starts_with(ShaderPrefix) && name.ends_with(ShaderExtension);
}

std::optional<double> readFloat(const std::string_view str)
{
  const auto value = kdl::str_to_double(kdl::str_trim(str));
  return value && std::isfinite(*value) ? value : std::nullopt;
}

std::vector<double> readVector(const std::string_view str)
{
  const auto start = str.find('(');
  const auto end = str.find(')');
  auto result = std::vector<double>{};
  if (str.starts_with("Vector2") && start != std::string_view::npos && end > start)
  {
    for (const auto& component :
         kdl::str_split(str.substr(start + 1, end - start - 1), ","))
    {
      if (const auto value = readFloat(component))
      {
        result.push_back(*value);
      }
    }
  }
  return result;
}

void readParameter(
  GodotMaterialSettings& result,
  const std::string_view name,
  const std::string_view value)
{
  if (name == "scroll")
  {
    if (const auto scroll = readVector(value); scroll.size() == 2)
    {
      result.settings.scrollX = scroll[0];
      result.settings.scrollY = scroll[1];
    }
  }
  else if (const auto number = readFloat(value))
  {
    if (name == "frame_count" && *number >= 1.0 && *number <= 1e6)
    {
      result.frameCount = size_t(*number);
    }
    else if (name == "fps")
    {
      result.settings.framesPerSecond = std::max(0.0, *number);
    }
    else if (name == "glow")
    {
      result.settings.glow = std::max(0.0, *number);
    }
  }
}

std::string makeParameters(const GodotMaterial& material)
{
  const auto& settings = material.settings;
  return fmt::format(
    R"(shader = ExtResource("1")
shader_parameter/frames_tex = ExtResource("2")
shader_parameter/frame_count = {}
shader_parameter/fps = {}
shader_parameter/scroll = Vector2({}, {})
shader_parameter/glow = {}
)",
    material.frameCount,
    formatFloat(settings.framesPerSecond),
    settings.scrollX,
    settings.scrollY,
    formatFloat(settings.glow));
}

} // namespace

std::string writeGodotMaterial(const GodotMaterial& material)
{
  const auto resources = fmt::format(
    R"([ext_resource type="Shader" path={} id="1"]
[ext_resource type="Texture2D" path={} id="2"]
)",
    quote(material.shaderPath),
    quote(material.stripPath));
  const auto uid =
    material.uid.empty() ? "" : fmt::format(" uid={}", quote(material.uid));

  if (!material.seeThrough)
  {
    return fmt::format(
      R"([gd_resource type="ShaderMaterial" load_steps=3 format=3{}]

{}
[resource]
{})",
      uid,
      resources,
      makeParameters(material));
  }

  // Map loaders must see that this doesn't hide what is behind it, and they only
  // recognise that in standard materials. So one that can't be seen comes first. Some
  // versions of Qodot build no mesh if the alpha is exactly 0.
  return fmt::format(
    R"([gd_resource type="StandardMaterial3D" load_steps=4 format=3{}]

{}
[sub_resource type="ShaderMaterial" id="1"]
{}
[resource]
transparency = 1
albedo_color = Color(0, 0, 0, 0.001)
next_pass = SubResource("1")
)",
    uid,
    resources,
    makeParameters(material));
}

std::optional<GodotMaterialSettings> readGodotMaterial(const std::string_view contents)
{
  auto result = GodotMaterialSettings{};
  auto isOurs = false;
  for (const auto& line : kdl::str_split(contents, "\r\n"))
  {
    if (line.starts_with("[gd_resource "))
    {
      result.uid = attribute(line, "uid");
    }
    else if (line.starts_with("[ext_resource "))
    {
      isOurs =
        isOurs
        || (attribute(line, "type") == "Shader" && isOurShader(attribute(line, "path")));
    }
    else if (line.starts_with(ParameterPrefix))
    {
      if (const auto equals = line.find('='); equals != std::string::npos)
      {
        const auto name = std::string_view{line}.substr(
          ParameterPrefix.size(), equals - ParameterPrefix.size());
        readParameter(
          result,
          kdl::str_trim(name),
          kdl::str_trim(std::string_view{line}.substr(equals + 1)));
      }
    }
  }
  return isOurs ? std::optional{std::move(result)} : std::nullopt;
}

std::string godotShaderName(const img::ImageAlphaDomain alphaDomain)
{
  const auto kind = [&]() -> std::string_view {
    switch (alphaDomain)
    {
    case img::ImageAlphaDomain::Opaque:
      return "solid";
    case img::ImageAlphaDomain::Binary:
      return "cutout";
    case img::ImageAlphaDomain::Graduated:
      return "blend";
      switchDefault();
    }
  }();
  return fmt::format("{}{}{}", ShaderPrefix, kind, ShaderExtension);
}

std::string godotShader(const img::ImageAlphaDomain alphaDomain)
{
  const auto isBlended = alphaDomain == img::ImageAlphaDomain::Graduated;
  const auto isCutout = alphaDomain == img::ImageAlphaDomain::Binary;
  return fmt::format(
    R"(// Written by Twite. Plays the frames of an animated texture, which are side by side.
shader_type spatial;
{}
uniform sampler2D frames_tex : source_color, filter_nearest, repeat_disable;
uniform int frame_count = 1;
uniform float fps = 8.0;
uniform vec2 scroll = vec2(0.0); // pixels per second: right, down
uniform float glow = 0.0;

void fragment() {{
	vec2 strip = vec2(textureSize(frames_tex, 0));
	vec2 size = vec2(strip.x / float(frame_count), strip.y);
	float frame = floor(mod(TIME * fps, float(frame_count)));

	// Picks the middle of one pixel, so that frames never bleed into each other
	vec2 pixel = min(floor(fract(UV - scroll * TIME / size) * size), size - 1.0);
	pixel.x += frame * size.x;
	vec4 color = texture(frames_tex, (pixel + 0.5) / strip);

	ALBEDO = color.rgb;
	EMISSION = color.rgb * glow;
{}{}}}
)",
    isBlended ? "render_mode depth_prepass_alpha;\n" : "",
    isBlended || isCutout ? "\tALPHA = color.a;\n" : "",
    isCutout ? "\tALPHA_SCISSOR_THRESHOLD = 0.5;\n" : "");
}

std::string godotStripImportSettings()
{
  return R"([remap]

importer="texture"
type="CompressedTexture2D"

[params]

compress/mode=0
mipmaps/generate=false
detect_3d/compress_to=0
)";
}

std::optional<std::filesystem::path> findGodotProject(const std::filesystem::path& path)
{
  auto folder = path.parent_path();
  while (!folder.empty())
  {
    if (fs::Disk::pathInfo(folder / "project.godot") == fs::PathInfo::File)
    {
      return folder;
    }
    const auto parent = folder.parent_path();
    if (parent == folder)
    {
      break;
    }
    folder = parent;
  }
  return std::nullopt;
}

std::string godotResourcePath(
  const std::filesystem::path& projectPath, const std::filesystem::path& path)
{
  const auto relativePath = path.lexically_relative(projectPath).generic_u8string();
  return "res://" + std::string{relativePath.begin(), relativePath.end()};
}

} // namespace tb::ui
