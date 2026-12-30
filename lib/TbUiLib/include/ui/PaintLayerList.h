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
#include <QPointF>
#include <QPointer>
#include <QWidget>

#include <cstddef>
#include <memory>
#include <optional>
#include <vector>

class QLabel;
class QLineEdit;
class QTimer;
class QToolButton;

namespace tb::paint
{
class PaintDocument;
class PaintImage;
} // namespace tb::paint

namespace tb::ui
{
class ElidedLabel;

/**
 * Shows the layers of a paint document, the topmost first. It doesn't change the document
 * itself, it only reports what the user wants to do. All indices are those of the
 * document, so the bottom layer has the index 0.
 *
 * Rows glide to their new places when the document changes. They can be dragged.
 */
class PaintLayerList : public QWidget
{
  Q_OBJECT
public:
  static constexpr int RowHeight = 30;

private:
  struct Row
  {
    // One per frame. Layers keep their images when they are moved or changed
    std::vector<const paint::PaintImage*> images;
    size_t index = 0;
    bool leaving = false;

    QWidget* widget = nullptr;
    QToolButton* hiddenButton = nullptr;
    QLabel* thumbnailLabel = nullptr;
    ElidedLabel* nameLabel = nullptr;
    QLabel* opacityLabel = nullptr;

    double y = 0.0;
    double yVelocity = 0.0;
    double opacity = 1.0;
    double opacityVelocity = 0.0;
  };

  struct Drag
  {
    Row* row;
    QPointF startPosition;
    double startY;
    bool moving = false;
  };

  const paint::PaintDocument* m_document = nullptr;
  size_t m_activeLayer = 0;
  size_t m_frame = 0;

  std::vector<std::unique_ptr<Row>> m_rows;
  std::optional<Drag> m_drag;

  QPointer<QLineEdit> m_nameEdit;
  size_t m_renamedLayer = 0;

  double m_highlightY = 0.0;
  double m_highlightVelocity = 0.0;

  std::optional<size_t> m_shakenLayer;
  QElapsedTimer m_shakeClock;

  QTimer* m_animationTimer = nullptr;
  QElapsedTimer m_animationClock;

public:
  explicit PaintLayerList(QWidget* parent = nullptr);
  ~PaintLayerList() override;

  /**
   * Shows the current state of the given document. Must be called again after every
   * change to its layers. The document can be null and must outlive its use by this list.
   * The thumbnails show the given frame.
   */
  void setDocument(
    const paint::PaintDocument* document, size_t activeLayer, size_t frame = 0);

  /** The vertical centre of the row to which the given layer belongs. */
  int rowCenter(size_t layer) const;

  bool canMergeDown(size_t layer) const;

  void startRenaming(size_t layer);

  /** Shows that a hidden layer cannot be used. */
  void shake(size_t layer);

signals:
  void layerSelected(size_t layer);
  void layerHidden(size_t layer, bool hidden);
  void layerRenamed(size_t layer, const QString& name);
  void layerMoved(size_t layer, size_t newIndex);
  void layerRemoved(size_t layer);
  void layerMergedDown(size_t layer);

  /** The user is done with the list and probably wants to draw next. */
  void finished();

protected:
  bool event(QEvent* event) override;
  bool eventFilter(QObject* object, QEvent* event) override;
  void paintEvent(QPaintEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;
  void focusInEvent(QFocusEvent* event) override;
  void focusOutEvent(QFocusEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;
  void mouseDoubleClickEvent(QMouseEvent* event) override;
  void contextMenuEvent(QContextMenuEvent* event) override;

private:
  size_t layerCount() const;
  Row* rowAt(const QPointF& position) const;
  Row* rowOf(size_t layer) const;

  std::unique_ptr<Row> createRow();
  void updateRow(Row& row);
  static void deleteRow(Row& row);

  void finishRenaming(bool accept);
  void endDrag();

  double targetY(const Row& row) const;
  bool animationsEnabled() const;
  void startAnimation();
  void finishAnimation();
  void animate();
  void placeRows();
};

} // namespace tb::ui
