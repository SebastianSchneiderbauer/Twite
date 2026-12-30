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

#include "paint/AnimationSettings.h"
#include "paint/PaintImage.h"
#include "paint/PaintMask.h"
#include "paint/PaintRect.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace tb::paint
{

class PaintLayer
{
private:
  friend class PaintDocument;

  std::string m_name;
  bool m_visible = true;
  uint8_t m_opacity = 255;

  // One per frame, never empty. Shared with the undo history, which keeps the images of
  // removed layers and frames.
  std::vector<std::shared_ptr<PaintImage>> m_images;

public:
  PaintLayer(
    std::string name, PaintImage image, bool visible = true, uint8_t opacity = 255);

  /** There must be at least one frame. */
  PaintLayer(
    std::string name,
    std::vector<PaintImage> frames,
    bool visible = true,
    uint8_t opacity = 255);

  const std::string& name() const;
  bool visible() const;
  uint8_t opacity() const;
  const PaintImage& image(size_t frame = 0) const;
  size_t frameCount() const;
};

/**
 * A stack of layers of the same size with an undo history. Resizing it, or undoing that,
 * changes that size.
 *
 * Every function that changes how the document looks returns the rectangle that must be
 * flattened again. Pixels can only be changed during a stroke, and each stroke is one
 * step in the undo history. Changes to the layers themselves are one step each, and
 * cannot be made during a stroke.
 *
 * An animated document has frames, and each layer has one image per frame. Its frames and
 * settings are changed like the layers.
 */
class PaintDocument
{
private:
  struct PixelStep
  {
    std::shared_ptr<PaintImage> image;
    PaintRect rect;
    std::vector<unsigned char> before;
    std::vector<unsigned char> after;
  };

  struct LayerStep
  {
    std::vector<PaintLayer> before;
    std::vector<PaintLayer> after;
    std::optional<AnimationSettings> animationBefore;
    std::optional<AnimationSettings> animationAfter;
  };

  using Step = std::variant<PixelStep, LayerStep>;

  struct Stroke
  {
    std::shared_ptr<PaintImage> image;
    PaintImage original;
    std::optional<PaintMask> clip;
    PaintRect changed;
  };

  int m_width;
  int m_height;

  // From bottom to top, never empty
  std::vector<PaintLayer> m_layers;

  // Only an animated document can have several frames
  std::optional<AnimationSettings> m_animation;

  // Steps before the position can be undone, the others can be redone
  std::vector<Step> m_steps;
  size_t m_position = 0;

  // The position at which the document was last saved, or nothing if that state is gone
  std::optional<size_t> m_savedPosition = 0;

  std::optional<Stroke> m_stroke;

public:
  static constexpr auto DefaultLayerName = "Background";

  /** Creates a document with one layer. */
  explicit PaintDocument(PaintImage image, std::string layerName = DefaultLayerName);

  /**
   * The layers from bottom to top. There must be at least one, all of the same size and
   * with the same number of frames.
   */
  explicit PaintDocument(
    std::vector<PaintLayer> layers,
    std::optional<AnimationSettings> animation = std::nullopt);

  PaintDocument(const PaintDocument&) = delete;
  PaintDocument& operator=(const PaintDocument&) = delete;
  PaintDocument(PaintDocument&&) = default;
  PaintDocument& operator=(PaintDocument&&) = default;

  int width() const;
  int height() const;
  PaintRect bounds() const;

  /** The layers from bottom to top. */
  const std::vector<PaintLayer>& layers() const;

  /** Inserts a transparent layer so that it has the given index. */
  PaintRect addLayer(size_t index, std::string name);

  /** The last remaining layer cannot be removed. */
  PaintRect removeLayer(size_t index);

  /** Moves a layer so that it has the given new index. */
  PaintRect moveLayer(size_t index, size_t newIndex);

  /**
   * Merges a layer into the one below it, which must exist. The result has the name of
   * the lower layer. Both layers must be visible, so that the document looks the same as
   * before, apart from rounding.
   */
  PaintRect mergeLayerDown(size_t index);

  PaintRect setLayerName(size_t index, std::string name);
  PaintRect setLayerVisible(size_t index, bool visible);
  PaintRect setLayerOpacity(size_t index, uint8_t opacity);

  /**
   * Cuts all layers and frames down to the given area of the document, or extends them
   * with transparent pixels where the area lies outside. The area must not be empty.
   */
  PaintRect resize(const PaintRect& area);

  /** Always 1 unless the document is animated. */
  size_t frameCount() const;

  /** Nothing if the document is not animated. */
  const std::optional<AnimationSettings>& animation() const;

  /** Also turns the document into an animated one with a single frame. */
  PaintRect setAnimation(const AnimationSettings& animation);

  /** Keeps only the first frame. */
  PaintRect removeAnimation();

  /**
   * Inserts a transparent frame so that it has the given index. This also turns the
   * document into an animated one, like duplicating a frame does.
   */
  PaintRect addFrame(size_t index);

  /** Inserts a copy of a frame after it. */
  PaintRect duplicateFrame(size_t index);

  /** The last remaining frame cannot be removed. */
  PaintRect removeFrame(size_t index);

  /** Moves a frame so that it has the given new index. */
  PaintRect moveFrame(size_t index, size_t newIndex);

  bool strokeActive() const;

  /** If there is a clip, the stroke can only change the pixels within it. */
  void beginStroke(
    size_t layerIndex, size_t frame = 0, std::optional<PaintMask> clip = std::nullopt);

  /** Draws on the layer of the current stroke. The function returns what it changed. */
  PaintRect draw(const std::function<PaintRect(PaintImage&)>& draw);

  /**
   * Restores the pixels from before the stroke and draws again, for shapes that change
   * until the stroke ends.
   */
  PaintRect redraw(const std::function<PaintRect(PaintImage&)>& draw);

  /** Restores one pixel from before the stroke. It can lie outside of the document. */
  PaintRect restorePixel(int x, int y);

  /**
   * Adds the stroke to the undo history unless it left all pixels as they were. Returns
   * whether it was added.
   */
  bool endStroke();

  /** Restores the pixels from before the stroke. */
  PaintRect cancelStroke();

  /**
   * Whether the document differs from its saved state. A new document counts as saved,
   * and undoing or redoing back to the saved state makes the document unmodified again.
   */
  bool isModified() const;

  /** Must not be called during a stroke. */
  void markAsSaved();

  bool canUndo() const;
  bool canRedo() const;
  PaintRect undo();
  PaintRect redo();

  /** The frame whose pixels undo or redo would change, if it's a single one. */
  std::optional<size_t> undoFrame() const;
  std::optional<size_t> redoFrame() const;

  /**
   * Merges the given rectangle of all visible layers into RGBA pixels, see PaintImage for
   * the format. The rectangle must lie within the document.
   */
  std::vector<unsigned char> flatten(const PaintRect& rect, size_t frame = 0) const;

private:
  PaintRect changeLayers(std::vector<PaintLayer> layers);
  PaintRect changeLayers(
    std::vector<PaintLayer> layers, std::optional<AnimationSettings> animation);
  PaintRect setLayers(
    std::vector<PaintLayer> layers, std::optional<AnimationSettings> animation);
  PaintRect changeFrames(
    const std::function<void(std::vector<std::shared_ptr<PaintImage>>&)>& change);
  std::optional<size_t> changedFrame(const Step& step) const;
  void addStep(Step step);
  PaintRect restoreClippedPixels(const PaintRect& rect);
};

/**
 * Creates a document of the size of the given area. Its layers show that area of the
 * layers of the given document, which are repeated endlessly in all directions.
 */
PaintDocument cropRepeated(const PaintDocument& document, const PaintRect& area);

} // namespace tb::paint
