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
#include <utility>
#include <vector>

namespace tb::paint
{

/** How to make the shades of a material, from one colour to another. */
struct RampSettings
{
  static constexpr int MinCount = 2;
  static constexpr int MaxCount = 16;
  static constexpr int MaxHueShift = 90;

  RgbaB from = RgbaB{43, 42, 51, 255};
  RgbaB to = RgbaB{217, 212, 199, 255};

  /** Including both ends. */
  int count = 6;

  /** How far the hue of the shades in the middle is turned, in degrees. */
  int hueShift = 0;

  bool operator==(const RampSettings& other) const = default;
};

/**
 * Returns opaque colours whose steps look equally large. Values that are out of range are
 * clamped.
 */
std::vector<RgbaB> makeRamp(const RampSettings& settings);

/**
 * Suggests the ends of a ramp with the given colour in its middle. The dark end is a bit
 * bluer and the light end a bit yellower, like in daylight.
 */
std::pair<RgbaB, RgbaB> suggestRampEnds(const RgbaB& color);

/**
 * Returns the next lighter or darker colour of the ramp. A colour that isn't in the ramp
 * becomes a bit lighter or darker on its own. The opacity stays the same.
 */
RgbaB shadeColor(const RgbaB& color, const std::vector<RgbaB>& ramp, bool lighter);

} // namespace tb::paint
