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

  // Lines use the brush of the pencil, and shapes use its opacity
  paint::Brush m_pencil;
  paint::Brush m_eraser;
  paint::Brush m_noise = {12, 100};
  paint::Brush m_shade = {4, 100};
  paint::Brush m_blur = {8, 100};

  // The share of pixels that the noise changes, in percent
  int m_noiseDensity = 20;

  QStackedLayout* m_pages = nullptr;
  QWidget* m_brushPage = nullptr;
  QWidget* m_selectionPage = nullptr;
  QWidget* m_emptyPage = nullptr;

  QSlider* m_sizeSlider = nullptr;
  QLabel* m_sizeLabel = nullptr;
  QSlider* m_opacitySlider = nullptr;
  QLabel* m_opacityLabel = nullptr;
  QToolButton* m_varyButton = nullptr;
  QToolButton* m_lighterButton = nullptr;
  QToolButton* m_darkerButton = nullptr;

  // Rotate and flip the selection
  QWidget* m_selectionButtons = nullptr;

  // Hidden if there isn't enough space
  QWidget* m_sizeText = nullptr;
  QLabel* m_opacityText = nullptr;
  QWidget* m_selectionHint = nullptr;

public:
  explicit PaintToolOptions(QWidget* parent = nullptr);

  void setTool(PaintTool tool);

  /** The brush of the given tool. Tools without a brush have the pencil's. */
  paint::Brush brush(PaintTool tool) const;

  /** Values that are out of range are clamped. Doesn't emit brushChanged. */
  void setBrush(PaintTool tool, const paint::Brush& brush);

  /** In percent. Values that are out of range are clamped. */
  int noiseDensity() const;
  void setNoiseDensity(int density);

  /** Whether the noise also uses the next lighter and darker shade. */
  bool noiseVaries() const;
  void setNoiseVaries(bool varies);

  /** Whether shading makes pixels lighter, and not darker. */
  bool shadesLighter() const;
  void setShadesLighter(bool lighter);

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
  const paint::Brush& brushOf(PaintTool tool) const;
  paint::Brush& brushOf(PaintTool tool);

  /** What the second slider changes. */
  int& currentAmount();
  void updateBrushControls();
  void updateVisibleControls();
};

} // namespace tb::ui
