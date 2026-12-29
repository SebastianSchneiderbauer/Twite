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

#include "kd/contracts.h"

#include <cmath>
#include <limits>

namespace tb::paint
{
namespace
{

/** Goes from the first colour to the second. A transparent colour has no hue to add. */
RgbaB mix(const RgbaB& from, const RgbaB& to, const double amount)
{
  const auto fromAlpha = from.get<ColorChannel::a>() * (1.0 - amount);
  const auto toAlpha = to.get<ColorChannel::a>() * amount;
  const auto alpha = fromAlpha + toAlpha;
  if (alpha <= 0.0)
  {
    return RgbaB{0, 0, 0, 0};
  }

  const auto channel = [&](const auto fromValue, const auto toValue) {
    return uint8_t(std::lround((fromValue * fromAlpha + toValue * toAlpha) / alpha));
  };
  return RgbaB{
    channel(from.get<ColorChannel::r>(), to.get<ColorChannel::r>()),
    channel(from.get<ColorChannel::g>(), to.get<ColorChannel::g>()),
    channel(from.get<ColorChannel::b>(), to.get<ColorChannel::b>()),
    uint8_t(std::lround(alpha))};
}

} // namespace

std::vector<PaintRect> brushRows(const int size)
{
  contract_pre(size > 0);

  auto result = std::vector<PaintRect>{};
  const auto offset = size / 2;
  const auto radius = double(size) / 2.0;
  for (auto y = 0; y < size; ++y)
  {
    const auto isInside = [&](const int x) {
      return std::hypot(x + 0.5 - radius, y + 0.5 - radius) <= radius;
    };

    auto start = 0;
    while (!isInside(start))
    {
      ++start;
    }
    result.push_back({start - offset, y - offset, size - 2 * start, 1});
  }
  return result;
}

FreehandStroke::FreehandStroke(
  const RgbaB color,
  const StrokeOptions options,
  const bool pixelPerfect,
  const Brush brush)
  : m_color{color}
  , m_options{options}
  , m_pixelPerfect{pixelPerfect && brush.size == 1}
  , m_brush{brush}
  , m_brushRows{brushRows(brush.size)}
{
}

PaintRect FreehandStroke::lineTo(PaintDocument& document, const int x, const int y)
{
  m_visits.resize(size_t(document.width()) * size_t(document.height()));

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

  changed = merge(changed, document.draw([&](auto& image) {
    auto drawn = PaintRect{};
    const auto drawPixel = [&](const int targetX, const int targetY) {
      if (image.bounds().contains(targetX, targetY))
      {
        auto& visits =
          m_visits[size_t(targetY) * size_t(image.width()) + size_t(targetX)];
        if (visits == 0)
        {
          const auto color =
            m_brush.opacity >= 100
              ? m_color
              : mix(image.pixel(targetX, targetY), m_color, m_brush.opacity / 100.0);
          drawn = merge(drawn, image.setPixel(targetX, targetY, color));
        }
        if (visits < std::numeric_limits<uint16_t>::max())
        {
          ++visits;
        }
      }
    };

    for (const auto& row : m_brushRows)
    {
      for (auto i = 0; i < row.width; ++i)
      {
        forEachStrokePosition(
          x + row.x + i, y + row.y, image.width(), image.height(), m_options, drawPixel);
      }
    }
    return drawn;
  }));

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
        && --m_visits[size_t(targetY) * size_t(document.width()) + size_t(targetX)] == 0)
      {
        changed = merge(changed, document.restorePixel(targetX, targetY));
      }
    });
  return changed;
}

} // namespace tb::paint
