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
#include "paint/PaintImage.h"
#include "paint/PaintRect.h"

#include <optional>
#include <unordered_map>
#include <utility>

namespace tb::paint
{
class PaintDocument;

/**
 * Draws a line that follows the pointer.
 *
 * A pointer that moves diagonally often goes through a corner, which makes the line look
 * thicker there. A pixel-perfect stroke takes out the pixel in such a corner again.
 */
class FreehandStroke
{
private:
  RgbaB m_color;
  StrokeOptions m_options;
  bool m_pixelPerfect;

  // The last two pixels of the line
  std::optional<std::pair<int, int>> m_previous;
  std::optional<std::pair<int, int>> m_last;

  // How often the line went through each pixel, so that crossings keep their pixel
  std::unordered_map<int, int> m_visits;

public:
  FreehandStroke(RgbaB color, StrokeOptions options, bool pixelPerfect);

  /**
   * Continues the line to the given pixel, or starts it there. The document must have an
   * active stroke. Returns the rectangle that changed.
   */
  PaintRect lineTo(PaintDocument& document, int x, int y);

private:
  PaintRect addPixel(PaintDocument& document, int x, int y);
  PaintRect removePixel(PaintDocument& document, int x, int y);
};

} // namespace tb::paint
