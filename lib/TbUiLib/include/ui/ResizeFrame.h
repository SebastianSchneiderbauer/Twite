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

#include <QPoint>
#include <QPointF>
#include <QRectF>
#include <QSize>

#include "paint/PaintRect.h"

#include <optional>

namespace tb::ui
{

/**
 * The part of a frame that is dragged, as the direction from its center to a side or a
 * corner. Without a direction, the whole frame is moved.
 */
struct FrameHandle
{
  int x = 0;
  int y = 0;

  bool moves() const;
  bool isCorner() const;

  bool operator==(const FrameHandle& other) const = default;
};

/**
 * Finds the part of a frame at the given position. The sides can be dragged anywhere, and
 * the reach is how far away from them that is possible.
 */
std::optional<FrameHandle> frameHandleAt(
  const QRectF& frame, const QPointF& position, double reach);

/**
 * Moves the given part of a frame, whose size stays between one pixel and the maximum. A
 * frame that is moved as a whole always keeps a part of the image.
 */
paint::PaintRect dragFrame(
  const paint::PaintRect& frame,
  const FrameHandle& handle,
  const QPoint& offset,
  bool keepProportions,
  const QSize& imageSize,
  const QSize& maxSize);

} // namespace tb::ui
