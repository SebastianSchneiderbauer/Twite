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
#include <functional>
#include <memory>
#include <optional>
#include <vector>

namespace tb::paint
{
class PaintDocument;

/** A rectangle that can be rotated around its center. */
struct SelectionShape
{
  static constexpr int MaxSize = 4096;

  double centerX = 0.0;
  double centerY = 0.0;
  int width = 0;
  int height = 0;

  /** In degrees, clockwise. */
  double angle = 0.0;

  SelectionShape() = default;
  explicit SelectionShape(const PaintRect& rect);

  bool empty() const;

  /** The smallest rectangle that contains the shape. */
  PaintRect bounds() const;

  /** Whether the center of the given pixel lies within the shape. */
  bool contains(int x, int y) const;

  bool operator==(const SelectionShape& other) const = default;
};

/**
 * A rectangle of pixels that can be moved, stretched, rotated and flipped.
 *
 * Changed pixels float over the layer until they are released, so changing them again
 * brings back what they covered, and always starts from the original pixels. The parts
 * that are moved out of the image aren't lost until then either.
 */
class PaintSelection
{
private:
  struct State
  {
    SelectionShape shape;

    // Before stretching and rotating by the angle of the shape
    std::shared_ptr<const PaintImage> pixels;
  };

  struct Floating
  {
    // The layer without the floating pixels
    PaintImage background;
    bool wrap;

    // The state after each change, and the one that the layer shows
    std::vector<State> states;
    size_t current = 0;

    // Differs from the current state during a stroke
    State shown;
  };

  SelectionShape m_shape;
  std::optional<Floating> m_floating;

public:
  /** The bounds of the selection. Empty if nothing is selected. */
  PaintRect rect() const;
  const SelectionShape& shape() const;

  /** Whether the selection contains the pixel, or a copy of it if the image is repeated.
   */
  bool contains(int x, int y, const PaintRect& bounds, bool wrap) const;

  /** Releases the floating pixels, if any. */
  void select(const PaintRect& rect);

  /** Leaves the floating pixels where they are now. */
  void release();

  /**
   * These functions change the selected pixels. The document must have an active stroke,
   * and every change starts from the state before that stroke.
   */
  PaintRect move(PaintDocument& document, int x, int y, bool wrap);

  /** Moves, stretches and rotates the pixels so that they fill the given shape. */
  PaintRect reshape(PaintDocument& document, const SelectionShape& shape, bool wrap);

  /** Rotates by 90 degrees without losing any pixels. */
  PaintRect turn(PaintDocument& document, bool clockwise, bool wrap);
  PaintRect flip(PaintDocument& document, bool horizontally, bool wrap);

  /** Must be called after the stroke of a change, with the result of ending it. */
  void finishMove(bool isUndoStep);

  /** Must be called after the stroke of a change was cancelled. */
  void cancelMove();

  /**
   * Must be called when a change was undone or redone. Returns false if the last step was
   * something else, and then the floating pixels are released.
   */
  bool undoMove();
  bool redoMove();

  /** Makes the selected pixels transparent, and brings back what they covered. */
  PaintRect erase(PaintDocument& document);

private:
  PaintRect change(
    PaintDocument& document, bool wrap, const std::function<State(const State&)>& change);
  void setCurrentState(size_t index);
};

} // namespace tb::paint
