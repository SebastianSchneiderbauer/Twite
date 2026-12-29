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

#include <cstddef>

namespace tb::gl
{
class Texture;
}

namespace tb::ui
{

/**
 * Queues a diagonal row of coloured squares as pixel patches on the given texture and its
 * mip levels. Different stroke numbers give different positions and colours.
 *
 * Returns false if the texture cannot be painted because it is compressed.
 */
bool scribbleOnTexture(gl::Texture& texture, size_t stroke);

} // namespace tb::ui
