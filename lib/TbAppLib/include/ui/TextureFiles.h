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

#include "base/Result.h"

#include <filesystem>
#include <vector>

namespace tb::ui
{

/**
 * Returns the file of a texture and all files that only exist because of it: its layers,
 * the frames of its animation, and the settings with which Godot imports it. The texture
 * itself comes first, and its backup is included. The texture folder is the one that contains all textures.
 *
 * A Godot material that was made by someone else isn't part of the result.
 */
std::vector<std::filesystem::path> textureFiles(
  const std::filesystem::path& texturePath, const std::filesystem::path& textureFolder);

/**
 * Moves the file of a texture together with the files that belong to it, and changes the
 * paths within the Godot files. A Godot material with the name of the texture moves too,
 * whoever made it, because it's only found by its name.
 *
 * If a file can't be moved, everything stays where it was.
 */
Result<void> moveTextureFiles(
  const std::filesystem::path& texturePath,
  const std::filesystem::path& newTexturePath,
  const std::filesystem::path& textureFolder);

} // namespace tb::ui
