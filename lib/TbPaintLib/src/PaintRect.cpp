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

#include "paint/PaintRect.h"

#include "kd/reflection_impl.h"

#include <algorithm>

namespace tb::paint
{

bool PaintRect::empty() const
{
  return width <= 0 || height <= 0;
}

bool PaintRect::contains(const int px, const int py) const
{
  return px >= x && py >= y && px < x + width && py < y + height;
}

bool PaintRect::contains(const PaintRect& other) const
{
  return other.empty() || intersect(*this, other) == other;
}

kdl_reflect_impl(PaintRect);

PaintRect intersect(const PaintRect& lhs, const PaintRect& rhs)
{
  const auto x = std::max(lhs.x, rhs.x);
  const auto y = std::max(lhs.y, rhs.y);
  const auto result = PaintRect{
    x,
    y,
    std::min(lhs.x + lhs.width, rhs.x + rhs.width) - x,
    std::min(lhs.y + lhs.height, rhs.y + rhs.height) - y};
  return result.empty() ? PaintRect{} : result;
}

PaintRect merge(const PaintRect& lhs, const PaintRect& rhs)
{
  if (lhs.empty())
  {
    return rhs.empty() ? PaintRect{} : rhs;
  }
  if (rhs.empty())
  {
    return lhs;
  }

  const auto x = std::min(lhs.x, rhs.x);
  const auto y = std::min(lhs.y, rhs.y);
  return {
    x,
    y,
    std::max(lhs.x + lhs.width, rhs.x + rhs.width) - x,
    std::max(lhs.y + lhs.height, rhs.y + rhs.height) - y};
}

} // namespace tb::paint
