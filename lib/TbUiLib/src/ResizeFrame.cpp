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

#include "ui/ResizeFrame.h"

#include <algorithm>
#include <cmath>

namespace tb::ui
{
namespace
{

// It must be possible to move a smaller frame, too
constexpr auto MinSideWithInnerReach = 30.0;

/** Returns -1 for the start, 1 for the end, or 0 if neither is within reach. */
int sideAt(
  const double start, const double end, const double position, const double reach)
{
  const auto innerReach = end - start < MinSideWithInnerReach ? 0.0 : reach;
  const auto isAtStart = position <= start + innerReach;
  const auto isAtEnd = position >= end - innerReach;
  return isAtStart ? -1 : isAtEnd ? 1 : 0;
}

} // namespace

bool FrameHandle::moves() const
{
  return x == 0 && y == 0;
}

bool FrameHandle::isCorner() const
{
  return x != 0 && y != 0;
}

std::optional<FrameHandle> frameHandleAt(
  const QRectF& frame, const QPointF& position, const double reach)
{
  if (!frame.adjusted(-reach, -reach, reach, reach).contains(position))
  {
    return std::nullopt;
  }
  return FrameHandle{
    sideAt(frame.left(), frame.right(), position.x(), reach),
    sideAt(frame.top(), frame.bottom(), position.y(), reach)};
}

paint::PaintRect dragFrame(
  const paint::PaintRect& frame,
  const FrameHandle& handle,
  const QPoint& offset,
  const bool keepProportions,
  const QSize& imageSize,
  const QSize& maxSize)
{
  auto result = frame;
  if (handle.moves())
  {
    result.x = std::clamp(frame.x + offset.x(), 1 - frame.width, imageSize.width() - 1);
    result.y = std::clamp(frame.y + offset.y(), 1 - frame.height, imageSize.height() - 1);
    return result;
  }

  auto width = double(frame.width + handle.x * offset.x());
  auto height = double(frame.height + handle.y * offset.y());
  if (keepProportions && handle.isCorner())
  {
    const auto factor = std::min(
      {std::max(width / frame.width, height / frame.height),
       double(maxSize.width()) / frame.width,
       double(maxSize.height()) / frame.height});
    width = frame.width * factor;
    height = frame.height * factor;
  }
  result.width = int(std::lround(std::clamp(width, 1.0, double(maxSize.width()))));
  result.height = int(std::lround(std::clamp(height, 1.0, double(maxSize.height()))));

  // The opposite side stays where it is
  if (handle.x < 0)
  {
    result.x = frame.x + frame.width - result.width;
  }
  if (handle.y < 0)
  {
    result.y = frame.y + frame.height - result.height;
  }
  return result;
}

} // namespace tb::ui
