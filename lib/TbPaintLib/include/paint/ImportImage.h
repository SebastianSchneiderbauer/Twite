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

#include <cstddef>
#include <vector>

namespace tb::paint
{

/** How colours that aren't in the palette are imitated. */
enum class Dithering
{
  /** They are replaced by the most similar colour. */
  None,
  /** Similar colours alternate in a regular pattern. */
  Pattern,
  /** The error of a pixel is passed on to its neighbours, which looks like noise. */
  Diffusion,
};

struct ImportOptions
{
  /** The size of the result, must be positive. */
  int width = 64;
  int height = 64;

  /**
   * Whether to cut off what doesn't fit the proportions of the result. Otherwise, the
   * image is stretched.
   */
  bool crop = true;

  /** The part of the image that is kept when cropping, from 0 to 1. */
  double centerX = 0.5;
  double centerY = 0.5;

  /** Whether to blend pixels when the size changes, or to pick single ones. */
  bool smooth = true;

  /** The colours of the result are taken from this palette unless it's empty. */
  std::vector<RgbaB> palette = {};

  /** Without a palette, the image is reduced to this many of its own colours, if not 0.
   */
  size_t maxColors = 0;

  /** Only matters if the colours are reduced. */
  Dithering dithering = Dithering::None;
};

/** The part of an image of the given size that is used with the given options. */
PaintRect importedRect(int width, int height, const ImportOptions& options);

/**
 * Turns any image into a texture. If the colours are reduced, then translucent pixels
 * become either opaque or fully transparent.
 */
PaintImage importImage(const PaintImage& image, const ImportOptions& options);

} // namespace tb::paint
