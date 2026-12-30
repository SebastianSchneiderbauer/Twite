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

#include "paint/PaintRect.h"

#include <functional>
#include <memory>
#include <vector>

namespace tb::paint
{

/** A straight part of the line around the pixels of a mask. */
struct MaskEdge
{
  /** Where it starts, relative to the bounds of the mask. */
  int x;
  int y;
  int length;
  bool horizontal;

  bool operator==(const MaskEdge& other) const = default;
};

/**
 * A set of pixels, which can lie outside of an image. Copying and moving it is cheap,
 * whatever its size is.
 */
class PaintMask
{
private:
  // The smallest rectangle that contains all pixels
  PaintRect m_bounds;

  // One value for each pixel within the bounds, or null if the mask contains them all
  std::shared_ptr<const std::vector<bool>> m_pixels;

public:
  /** Creates an empty mask. */
  PaintMask() = default;

  /** Contains the whole rectangle. */
  explicit PaintMask(const PaintRect& rect);

  /** Contains the pixels of the rectangle for which the function returns true. */
  PaintMask(const PaintRect& rect, const std::function<bool(int, int)>& contains);

  const PaintRect& bounds() const;
  bool empty() const;
  bool isRect() const;
  bool contains(int x, int y) const;

  PaintMask translated(int x, int y) const;

  /** Whether this is certainly the same as the other mask, apart from its position. */
  bool hasSameShape(const PaintMask& other) const;

  /** The line around the pixels, without the lines between them. */
  std::vector<MaskEdge> outline() const;

  bool operator==(const PaintMask& other) const;
};

/** The pixels that are in at least one of the masks. */
PaintMask merge(const PaintMask& lhs, const PaintMask& rhs);

/**
 * The pixels within the bounds of an image, which must start at 0, 0. If the image is
 * repeated, pixels outside of it stand for the ones that they repeat.
 */
PaintMask clampMask(const PaintMask& mask, const PaintRect& bounds, bool wrap);

} // namespace tb::paint
