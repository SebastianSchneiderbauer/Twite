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

#include "ui/PaintToolOptions.h"

#include <QFontMetrics>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QResizeEvent>
#include <QSignalBlocker>
#include <QSlider>
#include <QStackedLayout>
#include <QToolButton>

#include "ui/BitmapButton.h"
#include "ui/CrossFade.h"
#include "ui/ViewConstants.h"

#include <algorithm>
#include <vector>

namespace tb::ui
{
namespace
{

constexpr auto RowHeight = 28;
constexpr auto MinWidthWithBrushTexts = 330;

/** The sizes that the slider offers, with larger steps between the larger ones. */
const std::vector<int>& brushSizes()
{
  static const auto sizes = []() {
    auto result = std::vector<int>{};
    for (auto size = 1; size <= paint::Brush::MaxSize; size += size < 16   ? 1
                                                               : size < 32 ? 2
                                                                           : 4)
    {
      result.push_back(size);
    }
    return result;
  }();
  return sizes;
}

int sizeIndex(const int size)
{
  const auto& sizes = brushSizes();
  const auto it = std::ranges::upper_bound(sizes, size);
  return std::max(0, int(it - sizes.begin()) - 1);
}

bool hasBrush(const PaintTool tool)
{
  return tool == PaintTool::Pencil || tool == PaintTool::Line
         || tool == PaintTool::Eraser;
}

bool hasOpacity(const PaintTool tool)
{
  return hasBrush(tool) || tool == PaintTool::Rectangle;
}

QHBoxLayout* createRowLayout()
{
  auto* result = new QHBoxLayout{};
  result->setContentsMargins(
    LayoutConstants::WideHMargin, 0, LayoutConstants::WideHMargin, 0);
  result->setSpacing(LayoutConstants::MediumHMargin);
  return result;
}

QSlider* createSlider(const QString& objectName, const QString& name)
{
  auto* result = new QSlider{Qt::Horizontal};
  result->setObjectName(objectName);
  result->setAccessibleName(name);
  result->setFocusPolicy(Qt::TabFocus);
  result->setMinimumWidth(40);
  result->setMaximumWidth(140);
  return result;
}

/** The sliders must not move when the number gets shorter. */
QLabel* createValueLabel(const QString& longestText)
{
  auto* result = new QLabel{};
  result->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  result->setFixedWidth(QFontMetrics{result->font()}.horizontalAdvance(longestText) + 4);
  return result;
}

} // namespace

PaintToolOptions::PaintToolOptions(QWidget* parent)
  : QWidget{parent}
{
  createGui();
  updateBrushControls();
}

void PaintToolOptions::setTool(const PaintTool tool)
{
  if (tool == m_tool)
  {
    return;
  }

  const auto changesBrush =
    hasOpacity(tool) && hasOpacity(m_tool)
    && (brush(tool) != brush(m_tool) || hasBrush(tool) != hasBrush(m_tool));
  auto* page = hasOpacity(tool)            ? m_brushPage
               : tool == PaintTool::Select ? m_selectionPage
                                           : m_emptyPage;
  if (page != m_pages->currentWidget() || changesBrush)
  {
    crossFade(*this, rect());
  }

  m_tool = tool;
  updateBrushControls();
  updateVisibleControls();
  m_pages->setCurrentWidget(page);
}

paint::Brush PaintToolOptions::brush(const PaintTool tool) const
{
  return tool == PaintTool::Eraser ? m_eraser : m_pencil;
}

void PaintToolOptions::setBrush(const PaintTool tool, const paint::Brush& brush)
{
  (tool == PaintTool::Eraser ? m_eraser : m_pencil) = paint::Brush{
    std::clamp(brush.size, 1, paint::Brush::MaxSize), std::clamp(brush.opacity, 1, 100)};
  updateBrushControls();
}

void PaintToolOptions::changeSize(const int steps)
{
  if (hasBrush(m_tool) && steps != 0)
  {
    const auto& sizes = brushSizes();
    const auto size = currentBrush().size;
    auto index = sizeIndex(size) + steps;
    if (steps < 0 && sizes[size_t(sizeIndex(size))] < size)
    {
      // The size lies between two of the list
      ++index;
    }

    const auto newSize = sizes[size_t(std::clamp(index, 0, int(sizes.size()) - 1))];
    if (newSize != size)
    {
      currentBrush().size = newSize;
      updateBrushControls();
      emit brushChanged();
    }
  }
}

void PaintToolOptions::setHasSelection(const bool hasSelection)
{
  m_selectionButtons->setEnabled(hasSelection);
}

bool PaintToolOptions::event(QEvent* event)
{
  if (event->type() == QEvent::ShortcutOverride)
  {
    // Otherwise, the arrow keys would move objects in the map instead of the slider
    const auto* keyEvent = static_cast<QKeyEvent*>(event);
    if (!(keyEvent->modifiers()
          & (Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier)))
    {
      event->accept();
      return true;
    }
  }
  return QWidget::event(event);
}

void PaintToolOptions::resizeEvent(QResizeEvent* event)
{
  QWidget::resizeEvent(event);
  updateVisibleControls();
  m_selectionHint->setVisible(
    width() >= m_selectionButtons->sizeHint().width()
                 + m_selectionHint->sizeHint().width()
                 + 3 * LayoutConstants::WideHMargin);
}

void PaintToolOptions::createGui()
{
  // The row must not widen the pane
  setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
  setFixedHeight(RowHeight);

  m_sizeSlider = createSlider("PaintToolOptions_Size", tr("Size"));
  m_sizeSlider->setToolTip(tr("Size of the brush ([ and ])"));
  m_sizeSlider->setRange(0, int(brushSizes().size()) - 1);
  m_sizeSlider->setPageStep(4);
  m_sizeLabel = createValueLabel(tr("%1 px").arg(paint::Brush::MaxSize));

  m_opacitySlider = createSlider("PaintToolOptions_Opacity", tr("Opacity"));
  m_opacitySlider->setToolTip(tr("Opacity of the brush"));
  m_opacitySlider->setRange(1, 100);
  m_opacitySlider->setPageStep(10);
  m_opacityLabel = createValueLabel(tr("%1%").arg(100));

  m_sizeText = new QLabel{tr("Size")};
  m_opacityText = new QLabel{tr("Opacity")};
  m_sizeText->hide();
  m_opacityText->hide();

  auto* brushLayout = createRowLayout();
  brushLayout->addWidget(m_sizeText);
  brushLayout->addWidget(m_sizeSlider, 1);
  brushLayout->addWidget(m_sizeLabel);
  brushLayout->addWidget(m_opacityText);
  brushLayout->addWidget(m_opacitySlider, 1);
  brushLayout->addWidget(m_opacityLabel);
  // Takes what is left once the sliders have their full width
  brushLayout->addStretch(0);

  m_brushPage = new QWidget{};
  m_brushPage->setLayout(brushLayout);

  auto* buttonLayout = new QHBoxLayout{};
  buttonLayout->setContentsMargins(0, 0, 0, 0);
  buttonLayout->setSpacing(0);
  const auto addButton = [&](
                           const char* objectName,
                           const char* iconName,
                           const QString& toolTip,
                           const auto& onClick) {
    auto* button = createBitmapButton(iconName, toolTip);
    button->setObjectName(objectName);
    button->setAccessibleName(toolTip);
    button->setFixedSize(26, 22);
    button->setFocusPolicy(Qt::NoFocus);
    connect(button, &QToolButton::clicked, this, [this, onClick]() {
      onClick();
      emit finished();
    });
    buttonLayout->addWidget(button);
  };
  addButton(
    "PaintToolOptions_TurnLeft",
    "PaintTurnLeft.svg",
    tr("Rotate the selection to the left"),
    [this]() { emit turnClicked(false); });
  addButton(
    "PaintToolOptions_TurnRight",
    "PaintTurnRight.svg",
    tr("Rotate the selection to the right"),
    [this]() { emit turnClicked(true); });
  addButton(
    "PaintToolOptions_FlipX",
    "PaintFlipX.svg",
    tr("Flip the selection from left to right"),
    [this]() { emit flipClicked(true); });
  addButton(
    "PaintToolOptions_FlipY",
    "PaintFlipY.svg",
    tr("Flip the selection from top to bottom"),
    [this]() { emit flipClicked(false); });

  m_selectionButtons = new QWidget{};
  m_selectionButtons->setLayout(buttonLayout);
  m_selectionButtons->setEnabled(false);

  m_selectionHint = new QLabel{tr("Drag a handle to stretch or rotate")};
  // Quieter than the controls
  auto hintPalette = m_selectionHint->palette();
  auto hintColor = hintPalette.color(QPalette::WindowText);
  hintColor.setAlpha(140);
  hintPalette.setColor(QPalette::WindowText, hintColor);
  m_selectionHint->setPalette(hintPalette);

  auto* selectionLayout = createRowLayout();
  selectionLayout->setContentsMargins(
    LayoutConstants::MediumHMargin, 0, LayoutConstants::WideHMargin, 0);
  selectionLayout->addWidget(m_selectionButtons);
  selectionLayout->addStretch(1);
  selectionLayout->addWidget(m_selectionHint);

  m_selectionPage = new QWidget{};
  m_selectionPage->setLayout(selectionLayout);

  m_emptyPage = new QWidget{};

  m_pages = new QStackedLayout{};
  m_pages->setSizeConstraint(QLayout::SetNoConstraint);
  m_pages->addWidget(m_brushPage);
  m_pages->addWidget(m_selectionPage);
  m_pages->addWidget(m_emptyPage);
  setLayout(m_pages);

  connect(m_sizeSlider, &QSlider::valueChanged, this, [this](const int value) {
    currentBrush().size = brushSizes()[size_t(value)];
    updateBrushControls();
    emit brushChanged();
  });
  connect(m_opacitySlider, &QSlider::valueChanged, this, [this](const int value) {
    currentBrush().opacity = value;
    updateBrushControls();
    emit brushChanged();
  });
  for (auto* slider : {m_sizeSlider, m_opacitySlider})
  {
    connect(slider, &QSlider::sliderReleased, this, &PaintToolOptions::finished);
  }
}

paint::Brush& PaintToolOptions::currentBrush()
{
  return m_tool == PaintTool::Eraser ? m_eraser : m_pencil;
}

void PaintToolOptions::updateVisibleControls()
{
  const auto showTexts = width() >= MinWidthWithBrushTexts;
  const auto showSize = hasBrush(m_tool) || !hasOpacity(m_tool);
  m_sizeText->setVisible(showTexts && showSize);
  m_sizeSlider->setVisible(showSize);
  m_sizeLabel->setVisible(showSize);
  m_opacityText->setVisible(showTexts);
}

void PaintToolOptions::updateBrushControls()
{
  const auto& brush = currentBrush();
  const auto sizeBlocker = QSignalBlocker{m_sizeSlider};
  const auto opacityBlocker = QSignalBlocker{m_opacitySlider};
  m_sizeSlider->setValue(sizeIndex(brush.size));
  m_sizeLabel->setText(tr("%1 px").arg(brush.size));
  m_opacitySlider->setValue(brush.opacity);
  m_opacityLabel->setText(tr("%1%").arg(brush.opacity));
}

} // namespace tb::ui
