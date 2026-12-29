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

#include <QElapsedTimer>
#include <QImage>
#include <QPoint>
#include <QPointF>
#include <QRect>
#include <QRectF>
#include <QWidget>

#include "paint/PaintRect.h"

#include <optional>

class QPainter;
class QTimer;

namespace tb::paint
{
class PaintDocument;
}

namespace tb::ui
{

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
 */
class PaintCanvas : public QWidget
{
  Q_OBJECT
public:
  static constexpr double MinZoom = 0.125;
  static constexpr double MaxZoom = 64.0;
  static constexpr double MinGridZoom = 8.0;

private:
  struct View
  {
    // Zooming by the same factor should take the same time at any zoom
    double logZoom = 0.0;

    // The image position in the middle of the canvas
    QPointF center;
  };

  const paint::PaintDocument* m_document = nullptr;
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

  // The rectangle remains while the selection fades out
  QRect m_selectionRect;
  Fade m_selection;
  bool m_fitted = true;
  QTimer* m_animationTimer = nullptr;
  QElapsedTimer m_animationClock;

  std::optional<QPoint> m_strokePixel;
  std::optional<QPointF> m_panPosition;
  bool m_spacePressed = false;
  int m_wheelDelta = 0;

public:
  explicit PaintCanvas(QWidget* parent = nullptr);

  /** The document can be null and must outlive its use by this canvas. */
  void setDocument(const paint::PaintDocument* document);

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

  /** Shows a frame around the given pixels, or none if there aren't any. */
  void setSelection(const QRect& selection);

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
  void strokeFinished();
  void strokeCancelled();
  void zoomChanged(double zoom);

protected:
  bool event(QEvent* event) override;
  void paintEvent(QPaintEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;
  void hideEvent(QHideEvent* event) override;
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

  void paintImage(QPainter& painter, const QRect& source) const;
  void paintTiles(QPainter& painter, const QRect& pixels) const;
  void paintGrid(QPainter& painter, const QRect& pixels, double opacity) const;
  void paintSelection(QPainter& painter) const;
  void paintMirrorLines(QPainter& painter, const QRect& pixels) const;
};

} // namespace tb::ui
