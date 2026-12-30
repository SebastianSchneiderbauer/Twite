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

namespace tb::paint
{

/** How an animated texture moves. The speed of scrolling is in pixels per second. */
struct AnimationSettings
{
  double framesPerSecond = 8.0;

  // To the right and down
  double scrollX = 0.0;
  double scrollY = 0.0;

  /** How much light the texture gives off, or 0 for none. */
  double glow = 0.0;

  bool operator==(const AnimationSettings& other) const = default;
};

} // namespace tb::paint
