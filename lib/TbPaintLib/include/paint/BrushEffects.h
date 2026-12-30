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
#include "paint/FreehandStroke.h"
#include "paint/PaintImage.h"

#include <cstdint>
#include <vector>

namespace tb::paint
{

/**
 * Scatters single pixels with the given colours, which must not be empty. The density is
 * the share of pixels that change, in percent. The same seed gives the same pattern.
 */
PixelEffect makeNoise(std::vector<RgbaB> colors, int density, uint32_t seed);

/** Makes the pixels lighter or darker by one step, see shadeColor. */
PixelEffect makeShading(std::vector<RgbaB> ramp, bool lighter);

/**
 * Mixes the pixels with those around them, as they are in the given image. If it's
 * wrapped, the pixels at an edge are also mixed with those at the opposite edge.
 */
PixelEffect makeBlur(PaintImage image, bool wrap);

} // namespace tb::paint
