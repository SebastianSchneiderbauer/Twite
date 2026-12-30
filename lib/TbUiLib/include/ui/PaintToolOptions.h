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

#include "paint/FreehandStroke.h"
#include "ui/PaintToolBar.h"

#include <vector>

class QLabel;
class QSlider;
class QStackedLayout;
class QToolButton;

namespace tb::ui
{

/** A row with the options of the current paint tool. It keeps its height. */
class PaintToolOptions : public QWidget
{
  Q_OBJECT
private:
  PaintTool m_tool = PaintTool::Pencil;

  // Lines use the brush of the pencil, and rectangles use its opacity
  paint::Brush m_pencil;
  paint::Brush m_eraser;

  QStackedLayout* m_pages = nullptr;
  QWidget* m_brushPage = nullptr;
  QWidget* m_selectionPage = nullptr;
  QWidget* m_emptyPage = nullptr;

  QSlider* m_sizeSlider = nullptr;
  QLabel* m_sizeLabel = nullptr;
  QSlider* m_opacitySlider = nullptr;
  QLabel* m_opacityLabel = nullptr;

  // Rotate and flip the selection
  QWidget* m_selectionButtons = nullptr;

  // Hidden if there isn't enough space
  QWidget* m_sizeText = nullptr;
  QWidget* m_opacityText = nullptr;
  QWidget* m_selectionHint = nullptr;

public:
  explicit PaintToolOptions(QWidget* parent = nullptr);

  void setTool(PaintTool tool);

  /** The brush of the given tool. Tools without a brush have the pencil's. */
  paint::Brush brush(PaintTool tool) const;

  /** Values that are out of range are clamped. Doesn't emit brushChanged. */
  void setBrush(PaintTool tool, const paint::Brush& brush);

  /** Makes the current tool's brush larger or smaller, faster if it's large already. */
  void changeSize(int steps);

  void setHasSelection(bool hasSelection);

signals:
  /** The user has changed the brush of the current tool. */
  void brushChanged();
  void turnClicked(bool clockwise);
  void flipClicked(bool horizontally);

  /** A slider was released or a button was clicked, so drawing can go on. */
  void finished();

protected:
  bool event(QEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;

private:
  void createGui();
  paint::Brush& currentBrush();
  void updateBrushControls();
  void updateVisibleControls();
};

} // namespace tb::ui
