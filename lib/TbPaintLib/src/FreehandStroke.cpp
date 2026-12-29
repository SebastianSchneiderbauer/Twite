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

#include "paint/FreehandStroke.h"

#include "doc/algo.h"
#include "paint/PaintDocument.h"

namespace tb::paint
{

FreehandStroke::FreehandStroke(
  const RgbaB color, const StrokeOptions options, const bool pixelPerfect)
  : m_color{color}
  , m_options{options}
  , m_pixelPerfect{pixelPerfect}
{
}

PaintRect FreehandStroke::lineTo(PaintDocument& document, const int x, const int y)
{
  auto changed = PaintRect{};
  const auto [startX, startY] = m_last.value_or(std::pair{x, y});
  doc::algo_line(startX, startY, x, y, [&](const int lineX, const int lineY) {
    // The line starts where the last one ended
    if (m_last != std::pair{lineX, lineY})
    {
      changed = merge(changed, addPixel(document, lineX, lineY));
    }
  });
  return changed;
}

PaintRect FreehandStroke::addPixel(PaintDocument& document, const int x, const int y)
{
  auto changed = PaintRect{};
  if (m_pixelPerfect && m_previous && m_last)
  {
    const auto [previousX, previousY] = *m_previous;
    const auto [lastX, lastY] = *m_last;
    const auto isCorner =
      (previousX == lastX && lastY == y && previousY != y && lastX != x)
      || (previousY == lastY && lastX == x && previousX != x && lastY != y);
    if (isCorner)
    {
      changed = removePixel(document, lastX, lastY);
      m_last = m_previous;
    }
  }

  forEachStrokePosition(
    x,
    y,
    document.width(),
    document.height(),
    m_options,
    [&](const int targetX, const int targetY) {
      if (document.bounds().contains(targetX, targetY))
      {
        ++m_visits[targetY * document.width() + targetX];
        changed = merge(changed, document.draw([&](auto& image) {
          return image.setPixel(targetX, targetY, m_color);
        }));
      }
    });

  m_previous = m_last;
  m_last = {x, y};
  return changed;
}

PaintRect FreehandStroke::removePixel(PaintDocument& document, const int x, const int y)
{
  auto changed = PaintRect{};
  forEachStrokePosition(
    x,
    y,
    document.width(),
    document.height(),
    m_options,
    [&](const int targetX, const int targetY) {
      if (
        document.bounds().contains(targetX, targetY)
        && --m_visits[targetY * document.width() + targetX] == 0)
      {
        changed = merge(changed, document.restorePixel(targetX, targetY));
      }
    });
  return changed;
}

} // namespace tb::paint
