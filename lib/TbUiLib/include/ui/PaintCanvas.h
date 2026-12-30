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

#include <QColor>
#include <QElapsedTimer>
#include <QImage>
#include <QPoint>
#include <QPointF>
#include <QPolygonF>
#include <QRect>
#include <QRectF>
#include <QWidget>

#include "paint/PaintMask.h"
#include "paint/PaintRect.h"
#include "paint/PaintSelection.h"
#include "ui/PaintTexture.h"
#include "ui/ResizeFrame.h"

#include <optional>
#include <vector>

class QPainter;
class QTimer;

namespace tb::paint
{
class PaintDocument;
}

namespace tb::ui
{

/** What a brush would draw at the pointer. */
struct BrushPreview
{
  int size = 1;

  /** Transparent for the eraser. */
  QColor color = Qt::transparent;

  bool operator==(const BrushPreview& other) const = default;
};

/**
 * Shows a paint document and turns mouse drags into strokes. It doesn't change the
 * document itself, it only reports the pixels that a stroke goes through. These pixels
 * can lie outside of the document.
 *
 * The document is fitted into the canvas until the user zooms or pans.
 *
 * The document can be repeated in all directions, to show what it looks like on a large
 * wall. The user can draw on the copies too, and then the reported pixels are the ones
 * that lie outside of the document.
 *
 * A selection can have handles with which the user can stretch and rotate it. The canvas
 * reports the new shape, and expects to be told the shape that it should show.
 *
 * While the document is being resized, a frame shows what will remain of it, and the user
 * can drag the frame instead of drawing.
 */
class PaintCanvas : public QWidget
{
  Q_OBJECT
public:
  static constexpr double MinZoom = 0.125;
  static constexpr double MaxZoom = 64.0;
  static constexpr double MinGridZoom = 8.0;

  /** The part of the document that is shown, to return to it later. */
  struct ViewState
  {
    double logZoom = 0.0;
    QPointF center;
    bool fitted = true;
  };

private:
  struct View
  {
    // Zooming by the same factor should take the same time at any zoom
    double logZoom = 0.0;

    // The image position in the middle of the canvas
    QPointF center;
  };

  const paint::PaintDocument* m_document = nullptr;
  ShownFrame m_shownFrame;
  QImage m_image;

  // The current view follows the target view on a spring
  View m_view;
  View m_targetView;
  View m_velocity;

  /** Something that fades in and out. */
  struct Fade
  {
    double opacity = 0.0;
    double velocity = 0.0;
    bool visible = false;
  };
  Fade m_tiles;
  Fade m_mirrorX;
  Fade m_mirrorY;

  // The part of the document that a face shows, which remains while it fades out
  QPolygonF m_faceOutline;
  Fade m_faceOutlineFade;

  // The shape remains while the selection fades out
  paint::SelectionShape m_selectionShape;
  Fade m_selection;
  bool m_selectionHandlesVisible = true;

  // The selected pixels and the line around them, unless they fill the whole shape
  std::optional<paint::PaintMask> m_selectionMask;
  std::vector<paint::MaskEdge> m_selectionOutline;

  /** The direction of a handle from the center of the selection, or the rotation. */
  struct Handle
  {
    int x = 0;
    int y = 0;
    bool rotates = false;
  };

  struct HandleDrag
  {
    Handle handle;
    paint::SelectionShape shape;
    paint::SelectionShape newShape;
    QPointF start;
  };
  std::optional<HandleDrag> m_handleDrag;

  // The area that a resized document will have, which remains while it fades out
  paint::PaintRect m_resizeRect;
  Fade m_resizeFade;
  Fade m_resizeLabelFade;
  QSize m_maxDocumentSize;

  struct ResizeDrag
  {
    FrameHandle handle;
    paint::PaintRect rect;
    QPointF start;
  };
  std::optional<ResizeDrag> m_resizeDrag;

  std::optional<BrushPreview> m_brushPreview;

  /** A part of the line around the brush. */
  struct BrushEdge
  {
    QPoint start;
    int length;
    bool horizontal;

    /** Whether the brush is below or to the right of it. */
    bool startsBrush;
  };

  // The covered pixels relative to the pointer, and the line around them
  std::vector<paint::PaintRect> m_brushRows;
  std::vector<BrushEdge> m_brushOutline;

  // Where the mouse is, and the pixel at which the preview is shown now
  std::optional<QPointF> m_pointer;
  std::optional<QPoint> m_brushPixel;

  bool m_fitted = true;
  QTimer* m_animationTimer = nullptr;
  QElapsedTimer m_animationClock;

  std::optional<QPoint> m_strokePixel;
  std::optional<QPointF> m_panPosition;
  bool m_spacePressed = false;
  int m_wheelDelta = 0;

public:
  explicit PaintCanvas(QWidget* parent = nullptr);

  /**
   * The document can be null and must outlive its use by this canvas. Its first frame is
   * shown until another one is chosen.
   */
  void setDocument(const paint::PaintDocument* document);

  /**
   * Chooses what is shown of an animated document. Must be called before
   * documentDidChange if the frame doesn't exist anymore.
   */
  void setShownFrame(const ShownFrame& shownFrame);

  /** Must be called when the given pixels of the document or its size have changed. */
  void documentDidChange(const paint::PaintRect& rect);

  /** The zoom that is shown or that is being moved to. */
  double zoom() const;

  void zoomIn();
  void zoomOut();
  void zoomToFit();

  /** Whether the document is repeated in all directions. */
  bool tiled() const;
  void setTiled(bool tiled);

  /** Shows the lines at which strokes are mirrored. */
  void setMirrorLines(bool mirrorX, bool mirrorY);

  /**
   * Shows which part of the document is visible on a face, or nothing if the outline is
   * empty.
   */
  void setFaceOutline(const QPolygonF& outline);

  /** The outline that is shown, or an empty one. */
  QPolygonF faceOutline() const;

  /**
   * Shows a frame around the given shape, or none if it's empty. If only some of the
   * pixels within the shape are selected, there must be a mask, and the frame goes around
   * these pixels.
   */
  void setSelection(
    const paint::SelectionShape& shape,
    std::optional<paint::PaintMask> mask = std::nullopt);

  /**
   * Whether the selection can be changed, and not just limits where the user can draw.
   */
  void setSelectionHandlesVisible(bool visible);

  /** Shows what the brush would draw at the pointer. */
  void setBrushPreview(std::optional<BrushPreview> preview);

  /**
   * Shows a frame around the document with which the user can choose a new size. Strokes
   * aren't possible until resizing ends. This happens by itself once the document has
   * another size.
   */
  void startResizing(const QSize& maxSize);
  void stopResizing();
  bool resizing() const;

  /** The area that the resized document will have, relative to the current one. */
  const paint::PaintRect& resizeRect() const;
  void setResizeRect(const paint::PaintRect& rect);

  ViewState viewState() const;

  /** Shows the given part at once, without moving there. */
  void setViewState(const ViewState& state);

  /** The pixel at the given widget position. */
  QPoint pixelAt(const QPointF& position) const;

  bool strokeActive() const;

  /** Ends the current stroke, if any, and keeps what was drawn. */
  void finishStroke();

  /** Ends the current stroke, if any, and discards what was drawn. */
  void cancelStroke();

  QSize sizeHint() const override;

signals:
  void strokeStarted(const QPoint& pixel);
  void strokeContinued(const QPoint& from, const QPoint& to);

  /**
   * The user has started to drag a handle of the selection. This counts as a stroke, and
   * ends like one.
   */
  void reshapeStarted();
  void reshaped(const tb::paint::SelectionShape& shape);

  /** The user has dragged the frame. */
  void resizeRectChanged(const tb::paint::PaintRect& rect);

  void strokeFinished();
  void strokeCancelled();
  void zoomChanged(double zoom);

protected:
  bool event(QEvent* event) override;
  void paintEvent(QPaintEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;
  void hideEvent(QHideEvent* event) override;
  void leaveEvent(QEvent* event) override;
  void focusOutEvent(QFocusEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;
  void keyReleaseEvent(QKeyEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void wheelEvent(QWheelEvent* event) override;

private:
  QPointF origin() const;
  QRectF widgetRect(const QRectF& imageRect) const;
  View fittedView() const;
  QPointF clampCenter(const QPointF& center) const;

  void zoomTo(double zoom, const QPointF& anchor);
  void zoomBySteps(int steps, const QPointF& anchor);
  void pan(const QPointF& delta);
  void moveToNearestTile();
  void setTargetView(const View& view, bool animate);
  void setFade(Fade& fade, bool visible);
  bool animationsEnabled() const;
  void startAnimation();
  void animate();
  void updateCursor();

  QPointF selectionPoint(double x, double y) const;
  QPolygonF selectionFrame(const QPointF& imageOffset) const;
  std::vector<Handle> selectionHandles() const;
  QPointF handlePosition(const Handle& handle) const;
  std::optional<Handle> handleAt(const QPointF& position) const;
  Qt::CursorShape handleCursor(const Handle& handle) const;
  bool selectionContains(const QPoint& pixel) const;
  void paintSelectionFrame(QPainter& painter, const QPoint& imageOffset) const;
  QPointF imagePosition(const QPointF& position) const;
  void dragHandle(const QPointF& position, Qt::KeyboardModifiers modifiers);

  void changeResizeRect(const paint::PaintRect& rect);
  void dragResizeFrame(const QPointF& position, Qt::KeyboardModifiers modifiers);
  void finishResizeDrag();
  std::optional<FrameHandle> resizeHandleAt(const QPointF& position) const;
  QRectF contentRect() const;
  double editingOpacity(const Fade& fade) const;

  void updateBrushPixel();
  void updateBrushArea();

  void paintImage(QPainter& painter, const QRect& source) const;
  void paintTiles(QPainter& painter, const QRect& pixels, double opacity) const;
  void paintFaceOutline(QPainter& painter) const;
  void paintGrid(QPainter& painter, const QRect& pixels, double opacity) const;
  void paintSelection(QPainter& painter) const;
  void paintAddedArea(QPainter& painter) const;
  void paintResizeFrame(QPainter& painter) const;
  void paintResizeLabel(QPainter& painter, const QRectF& frame) const;
  void paintBrush(QPainter& painter) const;
  void paintMirrorLines(QPainter& painter, const QRect& pixels) const;
};

} // namespace tb::ui
