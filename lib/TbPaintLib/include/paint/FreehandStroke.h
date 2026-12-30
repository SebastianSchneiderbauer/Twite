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

#include <cstdint>
#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace tb::paint
{
class PaintDocument;

/** The tip with which lines are drawn. */
struct Brush
{
  static constexpr int MaxSize = 64;

  /** The diameter of the round tip in pixels. */
  int size = 1;

  /** In percent. Going over the same pixel again in one stroke doesn't add to it. */
  int opacity = 100;

  bool operator==(const Brush& other) const = default;
};

/**
 * The rows of pixels that a brush of the given size covers when the pointer is at pixel
 * 0, 0.
 */
std::vector<PaintRect> brushRows(int size);

/**
 * Returns what a stroke draws at the given position of the image, or nothing to leave the
 * pixel alone. The colour is the one from before the stroke.
 */
using PixelEffect =
  std::function<std::optional<RgbaB>(int x, int y, const RgbaB& before)>;

/**
 * Draws a line that follows the pointer.
 *
 * A pointer that moves diagonally often goes through a corner, which makes the line look
 * thicker there. A pixel-perfect stroke takes out the pixel in such a corner again. This
 * only makes a difference if the brush is one pixel large.
 */
class FreehandStroke
{
private:
  PixelEffect m_effect;
  StrokeOptions m_options;
  bool m_pixelPerfect;
  Brush m_brush;
  std::vector<PaintRect> m_brushRows;

  // The last two pixels of the line
  std::optional<std::pair<int, int>> m_previous;
  std::optional<std::pair<int, int>> m_last;

  // How often the line went through each pixel, so that crossings keep their pixel, and
  // no pixel is blended twice
  std::vector<uint16_t> m_visits;

public:
  FreehandStroke(RgbaB color, StrokeOptions options, bool pixelPerfect, Brush brush = {});
  FreehandStroke(
    PixelEffect effect, StrokeOptions options, bool pixelPerfect, Brush brush = {});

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
