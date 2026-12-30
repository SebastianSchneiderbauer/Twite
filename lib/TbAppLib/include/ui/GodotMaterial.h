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

#pragma once

#include "img/ImageAlphaDomain.h"
#include "paint/AnimationSettings.h"

#include <cstddef>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace tb::ui
{

/** Many graphics cards cannot show larger images. */
constexpr auto MaxStripWidth = 16384;

/** What a Godot material needs to play an animated texture. */
struct GodotMaterial
{
  /** The paths of the shader and the strip, which start with res:// */
  std::string shaderPath;
  std::string stripPath;

  size_t frameCount = 1;
  paint::AnimationSettings settings;

  /** Whether something can be seen behind the texture. */
  bool seeThrough = false;

  /** Godot identifies the material by this once it has saved it, otherwise empty. */
  std::string uid;
};

/** The settings of a material that was written by us and maybe saved again by Godot. */
struct GodotMaterialSettings
{
  size_t frameCount = 1;
  paint::AnimationSettings settings;
  std::string uid;
};

std::string writeGodotMaterial(const GodotMaterial& material);

/**
 * Returns nothing if the material doesn't use one of our shaders. Such a material belongs
 * to someone else and must not be changed.
 */
std::optional<GodotMaterialSettings> readGodotMaterial(std::string_view contents);

/** The name of the shader file for an animation whose frames have the given alpha. */
std::string godotShaderName(img::ImageAlphaDomain alphaDomain);
std::string godotShader(img::ImageAlphaDomain alphaDomain);

/**
 * The settings with which Godot imports a strip. Godot adds everything else. Without
 * them, the Godot editor compresses the strip once it's used in 3D, and that blurs it.
 */
std::string godotStripImportSettings();

/** The folder of the Godot project that contains the given file, if any. */
std::optional<std::filesystem::path> findGodotProject(const std::filesystem::path& path);

/** The path of a file within a Godot project as Godot writes it. */
std::string godotResourcePath(
  const std::filesystem::path& projectPath, const std::filesystem::path& path);

} // namespace tb::ui
