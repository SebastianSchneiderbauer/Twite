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
#include <QWidget>

#include <vector>

class QTimer;
class QToolButton;

namespace tb::ui
{

enum class PaintTool
{
  Pencil,
  Eraser,
  Noise,
  Shade,
  Blur,
  Line,
  Rectangle,
  Ellipse,
  Fill,
  Select,
  Eyedropper,
};

/** Shows the paint tools and marks the current one. */
class PaintToolBar : public QWidget
{
  Q_OBJECT
private:
  PaintTool m_tool = PaintTool::Pencil;

  bool m_rectangleFilled = false;
  bool m_ellipseFilled = false;

  // In the order of the tools
  std::vector<QToolButton*> m_buttons;

  // The left edge of the highlight, which follows the current tool's button on a spring
  double m_highlightPosition = 0.0;
  double m_highlightVelocity = 0.0;
  QTimer* m_animationTimer = nullptr;
  QElapsedTimer m_animationClock;

public:
  explicit PaintToolBar(QWidget* parent = nullptr);

  PaintTool tool() const;
  void setTool(PaintTool tool);

  /** Whether the given tool, a rectangle or an ellipse, fills its shape. */
  bool shapeFilled(PaintTool tool) const;
  void setShapeFilled(PaintTool tool, bool filled);

signals:
  /** Emitted if the user chooses a tool, but not by setTool. */
  void toolClicked();

protected:
  void paintEvent(QPaintEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;

private:
  void addTool(PaintTool tool, const char* imageName, const QString& tooltip);
  QToolButton* currentButton() const;
  void stopAnimation();
  void animate();
};

} // namespace tb::ui
