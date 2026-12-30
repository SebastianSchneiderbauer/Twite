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

#include "paint/PaintMask.h"

#include "paint/PaintImage.h"

#include <algorithm>

namespace tb::paint
{

PaintMask::PaintMask(const PaintRect& rect)
  : m_bounds{rect.empty() ? PaintRect{} : rect}
{
}

PaintMask::PaintMask(const PaintRect& rect, const std::function<bool(int, int)>& contains)
{
  if (rect.empty())
  {
    return;
  }

  auto pixels = std::vector<bool>(size_t(rect.width) * size_t(rect.height));
  auto left = rect.width;
  auto top = rect.height;
  auto right = -1;
  auto bottom = -1;
  auto count = size_t(0);
  for (auto y = 0; y < rect.height; ++y)
  {
    for (auto x = 0; x < rect.width; ++x)
    {
      if (contains(rect.x + x, rect.y + y))
      {
        pixels[size_t(y) * size_t(rect.width) + size_t(x)] = true;
        left = std::min(left, x);
        top = std::min(top, y);
        right = std::max(right, x);
        bottom = std::max(bottom, y);
        ++count;
      }
    }
  }
  if (count == 0)
  {
    return;
  }

  m_bounds = {rect.x + left, rect.y + top, right - left + 1, bottom - top + 1};
  if (count == size_t(m_bounds.width) * size_t(m_bounds.height))
  {
    return;
  }

  if (m_bounds != rect)
  {
    auto cropped = std::vector<bool>{};
    cropped.reserve(size_t(m_bounds.width) * size_t(m_bounds.height));
    for (auto y = top; y <= bottom; ++y)
    {
      for (auto x = left; x <= right; ++x)
      {
        cropped.push_back(pixels[size_t(y) * size_t(rect.width) + size_t(x)]);
      }
    }
    pixels = std::move(cropped);
  }
  m_pixels = std::make_shared<const std::vector<bool>>(std::move(pixels));
}

const PaintRect& PaintMask::bounds() const
{
  return m_bounds;
}

bool PaintMask::empty() const
{
  return m_bounds.empty();
}

bool PaintMask::isRect() const
{
  return !m_pixels;
}

bool PaintMask::contains(const int x, const int y) const
{
  return m_bounds.contains(x, y)
         && (!m_pixels || (*m_pixels)[size_t(y - m_bounds.y) * size_t(m_bounds.width) + size_t(x - m_bounds.x)]);
}

PaintMask PaintMask::translated(const int x, const int y) const
{
  auto result = *this;
  if (!empty())
  {
    result.m_bounds.x += x;
    result.m_bounds.y += y;
  }
  return result;
}

bool PaintMask::hasSameShape(const PaintMask& other) const
{
  return m_bounds.width == other.m_bounds.width
         && m_bounds.height == other.m_bounds.height && m_pixels == other.m_pixels;
}

std::vector<MaskEdge> PaintMask::outline() const
{
  const auto width = m_bounds.width;
  const auto height = m_bounds.height;
  if (empty())
  {
    return {};
  }
  if (isRect())
  {
    return {
      {0, 0, width, true},
      {0, height, width, true},
      {0, 0, height, false},
      {width, 0, height, false}};
  }

  const auto isInside = [&](const int x, const int y) {
    return contains(m_bounds.x + x, m_bounds.y + y);
  };

  auto result = std::vector<MaskEdge>{};
  // Pixels with an edge next to each other share it if they are on the same side of it
  const auto addEdges = [&](const int lines, const int length, const bool horizontal) {
    for (auto line = 0; line <= lines; ++line)
    {
      auto previousSide = 0;
      for (auto i = 0; i < length; ++i)
      {
        const auto before = horizontal ? isInside(i, line - 1) : isInside(line - 1, i);
        const auto after = horizontal ? isInside(i, line) : isInside(line, i);
        const auto side = int(after) - int(before);
        if (side != 0 && side == previousSide)
        {
          ++result.back().length;
        }
        else if (side != 0)
        {
          result.push_back({horizontal ? i : line, horizontal ? line : i, 1, horizontal});
        }
        previousSide = side;
      }
    }
  };
  addEdges(height, width, true);
  addEdges(width, height, false);
  return result;
}

bool PaintMask::operator==(const PaintMask& other) const
{
  return m_bounds == other.m_bounds
         && (m_pixels == other.m_pixels || (m_pixels && other.m_pixels && *m_pixels == *other.m_pixels));
}

PaintMask merge(const PaintMask& lhs, const PaintMask& rhs)
{
  if (lhs.empty())
  {
    return rhs;
  }
  if (rhs.empty())
  {
    return lhs;
  }
  return PaintMask{merge(lhs.bounds(), rhs.bounds()), [&](const int x, const int y) {
                     return lhs.contains(x, y) || rhs.contains(x, y);
                   }};
}

PaintMask clampMask(const PaintMask& mask, const PaintRect& bounds, const bool wrap)
{
  const auto& maskBounds = mask.bounds();
  if (bounds.contains(maskBounds))
  {
    return mask;
  }
  if (!wrap)
  {
    const auto rect = intersect(maskBounds, bounds);
    return mask.isRect() ? PaintMask{rect}
                         : PaintMask{rect, [&](const int x, const int y) {
                                       return mask.contains(x, y);
                                     }};
  }

  return PaintMask{
    bounds, [&](const int x, const int y) {
      // A large mask can cover several copies of the pixel
      const auto startX = maskBounds.x + wrapPosition(x - maskBounds.x, bounds.width);
      const auto startY = maskBounds.y + wrapPosition(y - maskBounds.y, bounds.height);
      for (auto copyY = startY; copyY < maskBounds.y + maskBounds.height;
           copyY += bounds.height)
      {
        for (auto copyX = startX; copyX < maskBounds.x + maskBounds.width;
             copyX += bounds.width)
        {
          if (mask.contains(copyX, copyY))
          {
            return true;
          }
        }
      }
      return false;
    }};
}

} // namespace tb::paint
