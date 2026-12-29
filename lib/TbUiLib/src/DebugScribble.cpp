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

#include "ui/DebugScribble.h"

#include "paint/PaintDocument.h"

#include <algorithm>
#include <array>

namespace tb::ui
{

paint::PaintRect scribble(paint::PaintDocument& document, const size_t stroke)
{
  static const auto colors = std::array{
    RgbaB{255, 0, 255, 255},
    RgbaB{0, 255, 0, 255},
    RgbaB{255, 255, 255, 255},
  };
  constexpr auto positionCount = size_t(8);

  const auto& color = colors[stroke % colors.size()];
  const auto thickness = std::max(1, document.height() / 16);
  const auto y = int(stroke % positionCount) * document.height() / int(positionCount);

  document.beginStroke(0);
  const auto rect = document.draw([&](auto& image) {
    auto changed = paint::PaintRect{};
    for (auto i = 0; i < thickness; ++i)
    {
      changed = paint::merge(
        changed,
        image.drawLine(
          0, y + i, document.width() - 1, document.height() - 1 - y + i, color));
    }
    return changed;
  });
  document.endStroke();
  return rect;
}

} // namespace tb::ui
