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
#include <QPixmap>
#include <QPointF>
#include <QWidget>

#include <cstddef>
#include <optional>
#include <vector>

class QTimer;

namespace tb::paint
{
class PaintDocument;
class PaintImage;
} // namespace tb::paint

namespace tb::ui
{

/**
 * Shows the frames of a paint document in a row. Like the list of layers, it doesn't
 * change the document itself, it only reports what the user wants to do.
 *
 * Frames glide to their new places when the document changes. They can be dragged.
 */
class PaintFrameList : public QWidget
{
  Q_OBJECT
public:
  static constexpr int CellWidth = 46;
  static constexpr int CellHeight = 58;

private:
  struct Cell
  {
    // One per layer. Frames keep their images when they are moved or when a layer changes
    std::vector<const paint::PaintImage*> images;
    size_t index = 0;
    bool leaving = false;
    QPixmap thumbnail;

    double x = 0.0;
    double xVelocity = 0.0;
    double opacity = 1.0;
    double opacityVelocity = 0.0;
  };

  struct Drag
  {
    size_t frame;
    QPointF startPosition;
    double startX;
    bool moving = false;
  };

  const paint::PaintDocument* m_document = nullptr;
  size_t m_frameCount = 0;
  size_t m_currentFrame = 0;
  std::optional<size_t> m_playingFrame;

  std::vector<Cell> m_cells;
  std::optional<Drag> m_drag;

  double m_highlightX = 0.0;
  double m_highlightVelocity = 0.0;

  QTimer* m_animationTimer = nullptr;
  QElapsedTimer m_animationClock;

public:
  explicit PaintFrameList(QWidget* parent = nullptr);

  /**
   * Shows the current state of the given document. Must be called again after every
   * change to it. The document can be null and must outlive its use by this list.
   */
  void setDocument(const paint::PaintDocument* document, size_t currentFrame);

  /** Marks the frame that is visible while the animation plays. */
  void setPlayingFrame(std::optional<size_t> frame);

  /** The horizontal centre of the given frame. */
  int cellCenter(size_t frame) const;

signals:
  void frameSelected(size_t frame);
  void frameMoved(size_t frame, size_t newIndex);
  void frameDuplicated(size_t frame);
  void frameRemoved(size_t frame);

  /** A frame is dragged, and the given position should stay visible. */
  void dragged(int x);

  /** The user is done with the list and probably wants to draw next. */
  void finished();

protected:
  bool event(QEvent* event) override;
  void paintEvent(QPaintEvent* event) override;
  void focusInEvent(QFocusEvent* event) override;
  void focusOutEvent(QFocusEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void contextMenuEvent(QContextMenuEvent* event) override;

private:
  std::optional<size_t> frameAt(const QPointF& position) const;
  Cell* cellOf(size_t frame);
  const Cell* cellOf(size_t frame) const;
  bool isDragged(const Cell& cell) const;
  double targetX(const Cell& cell) const;
  void paintCell(QPainter& painter, const Cell& cell) const;

  bool animationsEnabled() const;
  void startAnimation();
  void finishAnimation();
  void animate();
};

} // namespace tb::ui
