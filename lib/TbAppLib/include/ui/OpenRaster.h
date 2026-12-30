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
#include <optional>
#include <string>
#include <string_view>

namespace tb::paint
{
class PaintDocument;
}

namespace tb::ui
{

/**
 * Returns the contents of an OpenRaster file (.ora) with all layers of the given
 * document. Krita and GIMP can open such files, see https://www.openraster.org.
 *
 * If the document has several frames, there is one group of layers per frame. The file
 * doesn't contain the settings of the animation.
 */
Result<std::string> encodeOpenRaster(const paint::PaintDocument& document);

/**
 * Reads an OpenRaster file. Groups are resolved into their layers, and layers are cut off
 * at the edges of the image. Fails if the file needs something that paint documents don't
 * have, such as blend modes, because saving the document would lose it.
 *
 * A document with frames has the default settings for its animation.
 */
Result<paint::PaintDocument> decodeOpenRaster(std::string_view contents);

/**
 * Where the layers of the given texture file are kept. For a texture in the given texture
 * folder, this is a folder beside it: textures/base/wall.png has its layers in
 * textures_src/base/wall.ora. For other textures, it's the same folder.
 */
std::filesystem::path layerSourcePath(
  const std::filesystem::path& texturePath, const std::filesystem::path& textureFolder);

struct AnimationPaths
{
  /** The folder for everything that all animated textures share. */
  std::filesystem::path folder;

  /** The image with all frames side by side. */
  std::filesystem::path strip;
};

/**
 * Where the frames of the given animated texture are kept, in a folder beside the texture
 * folder so that they aren't textures themselves: textures/base/wall.png has its frames
 * in textures_anim/base/wall.png. Returns nothing if the texture isn't in the given
 * texture folder.
 */
std::optional<AnimationPaths> animationPaths(
  const std::filesystem::path& texturePath, const std::filesystem::path& textureFolder);

} // namespace tb::ui
