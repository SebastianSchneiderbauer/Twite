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
#include "img/Image.h"

#include <filesystem>
#include <string>

namespace tb::img
{

/** Whether images can be encoded in the format that belongs to the given extension. */
bool canEncodeImage(const std::filesystem::path& extension);

/**
 * Encodes an image in the format that belongs to the given file extension. Only formats
 * that keep all pixels as they are can be encoded, that is, PNG and TGA.
 *
 * The encoded image only has an alpha channel if any of its pixels isn't opaque. The
 * alpha domain of the image is ignored.
 */
Result<std::string> encodeImage(
  const Image& image, const std::filesystem::path& extension);

} // namespace tb::img
