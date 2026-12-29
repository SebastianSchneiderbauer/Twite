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

#include "kd/reflection_decl.h"

namespace tb::paint
{

/**
 * A rectangle in pixels. The position is the top left corner. A rectangle without any
 * pixels always has the default value.
 */
struct PaintRect
{
  int x = 0;
  int y = 0;
  int width = 0;
  int height = 0;

  bool empty() const;
  bool contains(int px, int py) const;
  bool contains(const PaintRect& other) const;

  kdl_reflect_decl(PaintRect, x, y, width, height);
};

/** The pixels that are in both rectangles. */
PaintRect intersect(const PaintRect& lhs, const PaintRect& rhs);

/** The smallest rectangle that contains both rectangles. Empty rectangles are ignored. */
PaintRect merge(const PaintRect& lhs, const PaintRect& rhs);

} // namespace tb::paint
