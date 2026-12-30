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
#include "paint/PaintRect.h"

#include <functional>
#include <memory>
#include <span>
#include <vector>

namespace doc
{
class Image;
}

namespace tb::paint
{
class PaintMask;

/** Ways to draw in several places at once. */
struct StrokeOptions
{
  /** What leaves the image on one side comes back on the other. */
  bool wrap = false;

  /** Whether everything is also drawn on the other half, from left to right. */
  bool mirrorX = false;

  /** Whether everything is also drawn on the other half, from top to bottom. */
  bool mirrorY = false;
};

/**
 * An RGBA image that can be drawn on.
 *
 * Drawing replaces pixels, it does not blend with them, so drawing with a transparent
 * colour erases. Anything outside of the image is ignored. Every drawing function returns
 * the rectangle that it drew on.
 *
 * Pixel data that is passed in or returned has four bytes per pixel in the order red,
 * green, blue, alpha, with tightly packed rows from top to bottom.
 */
class PaintImage
{
private:
  std::unique_ptr<doc::Image> m_image;

public:
  /** Creates a fully transparent image. */
  PaintImage(int width, int height);
  PaintImage(int width, int height, std::span<const unsigned char> pixels);

  PaintImage(const PaintImage& other);
  PaintImage(PaintImage&& other) noexcept;
  PaintImage& operator=(const PaintImage& other);
  PaintImage& operator=(PaintImage&& other) noexcept;
  ~PaintImage();

  int width() const;
  int height() const;
  PaintRect bounds() const;

  RgbaB pixel(int x, int y) const;

  /** The rectangle must lie within the image. */
  std::vector<unsigned char> pixels(const PaintRect& rect) const;

  /** The rectangle must lie within the image. */
  void setPixels(const PaintRect& rect, std::span<const unsigned char> pixels);

  PaintRect setPixel(int x, int y, const RgbaB& color);
  PaintRect drawLine(
    int x1,
    int y1,
    int x2,
    int y2,
    const RgbaB& color,
    const StrokeOptions& options = {});
  PaintRect fillRect(
    const PaintRect& rect, const RgbaB& color, const StrokeOptions& options = {});

  /** Draws the outer pixels of the given rectangle. */
  PaintRect drawRect(
    const PaintRect& rect, const RgbaB& color, const StrokeOptions& options = {});

  /** Fills the largest ellipse that fits into the given rectangle. */
  PaintRect fillEllipse(
    const PaintRect& rect, const RgbaB& color, const StrokeOptions& options = {});

  /** Draws the outer pixels of the same ellipse. */
  PaintRect drawEllipse(
    const PaintRect& rect, const RgbaB& color, const StrokeOptions& options = {});

  /** Replaces the given rectangle with the same pixels of an image of the same size. */
  PaintRect copyFrom(const PaintImage& other, const PaintRect& rect, bool wrap = false);

  /**
   * Blends an image over this one. The position is the one of its top left corner, and
   * can lie outside of this image.
   */
  PaintRect drawImage(const PaintImage& image, int x, int y, bool wrap = false);

  /**
   * Fills the connected area around the given position whose colour matches the colour at
   * that position. The tolerance is the highest accepted difference per channel. If there
   * is a clip, the area ends at its edge.
   */
  PaintRect floodFill(
    int x,
    int y,
    const RgbaB& color,
    int tolerance = 0,
    const StrokeOptions& options = {},
    const PaintMask* clip = nullptr);

  /** Blends the given rectangle of this image over RGBA pixels of the same size. */
  void blendOver(
    std::span<unsigned char> backdrop, const PaintRect& rect, uint8_t opacity) const;

private:
  PaintRect fillArea(int x, int y, const RgbaB& color, int tolerance);
  PaintRect fillArea(
    int x, int y, const RgbaB& color, int tolerance, bool wrap, const PaintMask* clip);
};

/** Goes from the first colour to the second. A transparent colour has no hue to add. */
RgbaB mixColors(const RgbaB& from, const RgbaB& to, double amount);

/**
 * Draws with the given opacity in percent. The function draws on the image that it's
 * given, with the colour that it's given, and returns what it drew on. No pixel is mixed
 * twice, even if the function draws on it several times.
 */
PaintRect drawTranslucent(
  PaintImage& image,
  const RgbaB& color,
  int opacity,
  const std::function<PaintRect(PaintImage&, const RgbaB&)>& draw);

/**
 * Calls the function with every position at which a stroke draws when it's at the given
 * position. A position can lie outside of the image, or come up more than once.
 */
void forEachStrokePosition(
  int x,
  int y,
  int width,
  int height,
  const StrokeOptions& options,
  const std::function<void(int, int)>& function);

/** The position within the size at which a repeated image shows the given position. */
int wrapPosition(int position, int size);

} // namespace tb::paint
