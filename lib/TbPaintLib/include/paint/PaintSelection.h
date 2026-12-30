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
#include "paint/PaintMask.h"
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

/** Pixels that were copied, and where they were. */
struct CopiedPixels
{
  /** Transparent where the mask has no pixels. */
  PaintImage image;

  /** Starts at 0, 0 and has the size of the image. */
  PaintMask mask;

  int x = 0;
  int y = 0;
};

/**
 * Pixels that can be moved, stretched, rotated and flipped. They can have any shape, and
 * the shape of the selection is the box around them.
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
    PaintMask mask;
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

  // The pixels as they are now, that is, after stretching and rotating them
  PaintMask m_mask;
  std::optional<Floating> m_floating;

public:
  /** The bounds of the selection. Empty if nothing is selected. */
  PaintRect rect() const;
  const SelectionShape& shape() const;
  const PaintMask& mask() const;

  /** Whether all pixels within the shape are selected. */
  bool isBox() const;

  /** Whether the selection contains the pixel, or a copy of it if the image is repeated.
   */
  bool contains(int x, int y, const PaintRect& bounds, bool wrap) const;

  /** Releases the floating pixels, if any. */
  void select(const PaintRect& rect);
  void select(const PaintMask& mask);

  /** Leaves the floating pixels where they are now. They stay selected. */
  void release();

  /** The selected pixels of the given layer, or nothing if they are outside of it. */
  std::optional<CopiedPixels> copy(const PaintImage& image, bool wrap) const;

  /**
   * Adds the pixels to the layer, and selects them so that they can be moved on. The
   * document must have an active stroke. This isn't a move, so finishMove must not be
   * called.
   */
  PaintRect paste(PaintDocument& document, const CopiedPixels& pixels, bool wrap);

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
  PaintRect erase(PaintDocument& document, bool wrap = false);

private:
  PaintRect change(
    PaintDocument& document, bool wrap, const std::function<State(const State&)>& change);
  void setCurrentState(size_t index);
  std::optional<CopiedPixels> selectedPixels(const PaintImage& image, bool wrap) const;
};

} // namespace tb::paint
