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

#include <cmath>

namespace tb::ui
{

/**
 * Moves a value towards its target on a critically damped spring that settles in about
 * 250 ms. The target can change at any time without a jump.
 */
inline void moveOnSpring(
  double& value, double& velocity, const double target, const double seconds)
{
  constexpr auto frequency = 25.0;

  // The exact solution, so it's stable for any duration
  const auto distance = value - target;
  const auto rate = velocity + frequency * distance;
  const auto decay = std::exp(-frequency * seconds);
  value = target + (distance + rate * seconds) * decay;
  velocity = (velocity - frequency * rate * seconds) * decay;
}

} // namespace tb::ui
