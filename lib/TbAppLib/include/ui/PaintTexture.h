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

#include "base/Result.h"
#include "gl/MiniGl.h"
#include "gl/Texture.h"
#include "img/ImageAlphaDomain.h"
#include "paint/PaintImage.h"
#include "paint/PaintRect.h"

#include <cstddef>
#include <vector>

namespace tb::paint
{
class PaintDocument;
}

namespace tb::ui
{

/**
 * Copies the pixels of a texture that was loaded, but not uploaded yet. Compressed
 * textures are refused.
 */
Result<paint::PaintImage> makePaintImage(const gl::Texture& texture);

/** What an animated texture looks like at some point in time. */
struct ShownFrame
{
  size_t frame = 0;

  // How many pixels the texture has moved to the right and down
  int scrollX = 0;
  int scrollY = 0;

  bool operator==(const ShownFrame& other) const = default;
};

/**
 * Like PaintDocument::flatten, but the pixels have moved, and those that leave the
 * document on one side come back on the other.
 */
std::vector<unsigned char> flatten(
  const paint::PaintDocument& document,
  const paint::PaintRect& rect,
  const ShownFrame& shownFrame);

/** The part of the shown document that changes if the given rectangle changes. */
paint::PaintRect shownRect(
  const paint::PaintDocument& document,
  const paint::PaintRect& rect,
  const ShownFrame& shownFrame);

/**
 * Creates one patch per mip level from the given rectangle of a paint document, for a
 * texture of the same size with the given format and number of mip levels.
 *
 * The smaller mip levels are averaged from the first one. The rectangle is extended so
 * that every pixel of a smaller mip level is averaged from all of its source pixels.
 */
std::vector<gl::TexturePatch> makeTexturePatches(
  const paint::PaintDocument& document,
  const paint::PaintRect& rect,
  GLenum format,
  size_t mipLevelCount,
  const ShownFrame& shownFrame = {});

/** Classifies the transparency of a rectangle that lies within the paint document. */
img::ImageAlphaDomain alphaDomain(
  const paint::PaintDocument& document, const paint::PaintRect& rect, size_t frame = 0);

/** Classifies the transparency of all frames together. */
img::ImageAlphaDomain alphaDomain(const paint::PaintDocument& document);

} // namespace tb::ui
