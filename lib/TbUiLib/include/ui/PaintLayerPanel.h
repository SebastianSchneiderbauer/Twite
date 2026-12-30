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

#include <QWidget>

#include <cstddef>
#include <cstdint>

class QLabel;
class QScrollArea;
class QSlider;
class QToolButton;

namespace tb::paint
{
class PaintDocument;
}

namespace tb::ui
{
class PaintLayerList;

/**
 * The list of layers with the controls for the active layer. Like the list, it only
 * reports what the user wants to do.
 */
class PaintLayerPanel : public QWidget
{
  Q_OBJECT
private:
  const paint::PaintDocument* m_document = nullptr;
  size_t m_activeLayer = 0;
  bool m_sliderPressed = false;
  bool m_opacityDragged = false;

  PaintLayerList* m_list = nullptr;
  QScrollArea* m_scrollArea = nullptr;
  QToolButton* m_removeButton = nullptr;
  QToolButton* m_mergeButton = nullptr;
  QSlider* m_opacitySlider = nullptr;
  QLabel* m_opacityLabel = nullptr;

public:
  explicit PaintLayerPanel(QWidget* parent = nullptr);

  PaintLayerList& list();

  /** See PaintLayerList::setDocument. */
  void setDocument(
    const paint::PaintDocument* document, size_t activeLayer, size_t frame = 0);

signals:
  void layerAdded();

  /** The change replaces the previous one if both belong to one drag of the slider. */
  void opacityChanged(uint8_t opacity, bool replacesPrevious);

protected:
  bool event(QEvent* event) override;
  bool eventFilter(QObject* object, QEvent* event) override;

private:
  void createGui();
  void updateControls();
};

} // namespace tb::ui
