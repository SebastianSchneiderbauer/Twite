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

#include "ui/PaintToolBar.h"

#include <QHBoxLayout>
#include <QPainter>
#include <QStyle>
#include <QTimer>
#include <QToolButton>

#include "ui/BitmapButton.h"
#include "ui/ImageUtils.h"
#include "ui/Spring.h"

#include "kd/contracts.h"

#include <cmath>

namespace tb::ui
{

PaintToolBar::PaintToolBar(QWidget* parent)
  : QWidget{parent}
  , m_animationTimer{new QTimer{this}}
{
  auto* layout = new QHBoxLayout{};
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);
  setLayout(layout);
  setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);

  addTool(PaintTool::Pencil, "PaintPencil.svg", tr("Pencil (B)"));
  addTool(PaintTool::Eraser, "PaintEraser.svg", tr("Eraser (E)"));
  addTool(
    PaintTool::Line, "PaintLine.svg", tr("Line (N), hold Shift for a straight one"));
  addTool(
    PaintTool::Rectangle,
    "PaintRectangle.svg",
    tr("Rectangle (R), choose it again to fill it, hold Shift for a square"));
  addTool(PaintTool::Fill, "PaintFill.svg", tr("Fill (G)"));
  addTool(PaintTool::Select, "PaintSelect.svg", tr("Select and move (S)\nHold Shift before you drag to add to the selection"));
  addTool(
    PaintTool::Eyedropper,
    "PaintEyedropper.svg",
    tr("Eyedropper (I), or hold %1 with any tool")
      .arg(QKeySequence{Qt::ALT}.toString(QKeySequence::NativeText).remove('+')));
  currentButton()->setChecked(true);

  m_animationTimer->setInterval(8);
  m_animationTimer->setTimerType(Qt::PreciseTimer);
  connect(m_animationTimer, &QTimer::timeout, this, &PaintToolBar::animate);
}

PaintTool PaintToolBar::tool() const
{
  return m_tool;
}

void PaintToolBar::setTool(const PaintTool tool)
{
  if (tool == m_tool)
  {
    return;
  }

  m_tool = tool;
  currentButton()->setChecked(true);

  const auto animationsEnabled =
    style()->styleHint(QStyle::SH_Widget_Animation_Duration, nullptr, this) > 0;
  if (!animationsEnabled || !isVisible())
  {
    stopAnimation();
  }
  else if (!m_animationTimer->isActive())
  {
    m_animationClock.start();
    m_animationTimer->start();
  }
}

bool PaintToolBar::rectangleFilled() const
{
  return m_rectangleFilled;
}

void PaintToolBar::setRectangleFilled(const bool filled)
{
  m_rectangleFilled = filled;
  m_buttons[size_t(PaintTool::Rectangle)]->setIcon(
    loadSVGIcon(filled ? "PaintRectangleFilled.svg" : "PaintRectangle.svg"));
}

void PaintToolBar::paintEvent(QPaintEvent*)
{
  auto color = palette().color(QPalette::WindowText);
  color.setAlpha(48);

  auto painter = QPainter{this};
  painter.setRenderHint(QPainter::Antialiasing);
  painter.setPen(Qt::NoPen);
  painter.setBrush(color);

  const auto button = QRectF{currentButton()->geometry()};
  painter.drawRoundedRect(
    QRectF{QPointF{m_highlightPosition, button.top()}, button.size()}, 4.0, 4.0);
}

void PaintToolBar::resizeEvent(QResizeEvent* event)
{
  QWidget::resizeEvent(event);
  layout()->activate();
  stopAnimation();
}

void PaintToolBar::addTool(
  const PaintTool tool, const char* imageName, const QString& tooltip)
{
  contract_pre(size_t(tool) == m_buttons.size());

  auto* button = createBitmapToggleButton(imageName, tooltip);
  button->setFixedSize(26, 22);
  button->setAutoExclusive(true);
  // Drawing goes on in the canvas, so it must keep the focus
  button->setFocusPolicy(Qt::NoFocus);
  if (tool == PaintTool::Rectangle)
  {
    // It's chosen before the click ends, so remember what it was before
    connect(button, &QToolButton::pressed, this, [this, button]() {
      button->setProperty("wasChecked", m_tool == PaintTool::Rectangle);
    });
    connect(button, &QToolButton::clicked, this, [this, button]() {
      if (button->property("wasChecked").toBool())
      {
        setRectangleFilled(!m_rectangleFilled);
      }
    });
  }
  connect(button, &QToolButton::clicked, this, &PaintToolBar::toolClicked);
  // Assistive technology checks the button without clicking on it
  connect(button, &QToolButton::toggled, this, [this, tool](const auto checked) {
    if (checked && tool != m_tool)
    {
      setTool(tool);
      emit toolClicked();
    }
  });

  layout()->addWidget(button);
  m_buttons.push_back(button);
}

QToolButton* PaintToolBar::currentButton() const
{
  return m_buttons[size_t(m_tool)];
}

void PaintToolBar::stopAnimation()
{
  m_animationTimer->stop();
  m_highlightPosition = currentButton()->x();
  m_highlightVelocity = 0.0;
  update();
}

void PaintToolBar::animate()
{
  const auto seconds = double(m_animationClock.nsecsElapsed()) / 1e9;
  m_animationClock.restart();

  const auto target = double(currentButton()->x());
  moveOnSpring(m_highlightPosition, m_highlightVelocity, target, seconds);
  if (
    std::abs(m_highlightPosition - target) < 0.25 && std::abs(m_highlightVelocity) < 5.0)
  {
    stopAnimation();
  }
  update();
}

} // namespace tb::ui
