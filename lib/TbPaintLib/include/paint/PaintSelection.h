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

#include "paint/PaintImage.h"
#include "paint/PaintRect.h"

#include <cstddef>
#include <optional>
#include <vector>

namespace tb::paint
{
class PaintDocument;

/**
 * A rectangle of pixels that can be moved.
 *
 * Moved pixels float over the layer until they are released, so moving them again brings
 * back what they covered. The parts that are moved out of the image aren't lost until
 * then either.
 */
class PaintSelection
{
private:
  struct Floating
  {
    // The layer without the moved pixels
    PaintImage background;
    PaintImage pixels;
    bool wrap;

    // Where the pixels were after each move, and the one that the layer shows now
    std::vector<PaintRect> positions;
    size_t current = 0;
  };

  PaintRect m_rect;
  std::optional<Floating> m_floating;

public:
  /** Empty if nothing is selected. */
  const PaintRect& rect() const;

  /** Whether the selection contains the pixel, or a copy of it if the image is repeated.
   */
  bool contains(int x, int y, const PaintRect& bounds, bool wrap) const;

  /** Releases the moved pixels, if any. */
  void select(const PaintRect& rect);

  /** Leaves the moved pixels where they are now. */
  void release();

  /**
   * Moves the selected pixels. The document must have an active stroke, and the distance
   * counts from the start of that stroke.
   */
  PaintRect move(PaintDocument& document, int x, int y, bool wrap);

  /** Must be called after the stroke of a move, with the result of ending it. */
  void finishMove(bool isUndoStep);

  /** Must be called after the stroke of a move was cancelled. */
  void cancelMove();

  /**
   * Must be called when a move was undone or redone. Returns false if the last step was
   * something else, and then the moved pixels are released.
   */
  bool undoMove();
  bool redoMove();

  /** Makes the selected pixels transparent, and brings back what moved pixels covered. */
  PaintRect erase(PaintDocument& document);
};

} // namespace tb::paint
