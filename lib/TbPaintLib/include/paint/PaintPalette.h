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

#include "base/Color.h"

#include <cstddef>
#include <span>
#include <vector>

namespace tb::paint
{

/**
 * Collects the colours of the given RGBA pixels, see PaintImage for the format. Fully
 * transparent pixels are ignored, and the returned colours are opaque.
 *
 * If there are more colours than the given maximum, similar colours are merged. The
 * greys come first, then the other colours by hue, each from dark to light.
 */
std::vector<RgbaB> makePalette(std::span<const unsigned char> pixels, size_t maxCount);

} // namespace tb::paint
