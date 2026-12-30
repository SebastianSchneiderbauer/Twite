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

#include <QPixmap>

#include <cstddef>

namespace tb::paint
{
class PaintDocument;
class PaintImage;
} // namespace tb::paint

namespace tb::ui
{

/**
 * The image on a checkerboard, scaled without smoothing like in the canvas. The longer
 * side has the given size.
 */
QPixmap makeThumbnail(const paint::PaintImage& image, int size, double pixelRatio);

/** All visible layers of a frame together. */
QPixmap makeThumbnail(
  const paint::PaintDocument& document, size_t frame, int size, double pixelRatio);

} // namespace tb::ui
