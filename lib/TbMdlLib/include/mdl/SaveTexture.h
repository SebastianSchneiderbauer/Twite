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
#include <string>

namespace tb::img
{
struct Image;
}

namespace tb::mdl
{

/** Where saveFile keeps the original of the file at the given path. */
std::filesystem::path textureBackupPath(const std::filesystem::path& path);

/**
 * Writes a file to the disk. The folder must exist.
 *
 * If there is a file at the path already, it is copied to its backup path first, unless
 * there is a backup already. So the backup is the file as it was before it was first
 * saved. The new file takes the place of the old one only once it's complete, so that no
 * error can leave a damaged file behind.
 */
Result<void> saveFile(const std::filesystem::path& path, const std::string& contents);

/**
 * Writes an image to a texture file on the disk, in the format given by the extension of
 * the path, see saveFile.
 */
Result<void> saveTexture(const std::filesystem::path& path, const img::Image& image);

} // namespace tb::mdl
