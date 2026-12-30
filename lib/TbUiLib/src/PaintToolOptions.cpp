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

#include <QButtonGroup>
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
#include "ui/PaintToggleButton.h"
#include "ui/ViewConstants.h"

#include <algorithm>
#include <utility>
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
  return tool == PaintTool::Pencil || tool == PaintTool::Line || tool == PaintTool::Eraser
         || tool == PaintTool::Noise || tool == PaintTool::Shade
         || tool == PaintTool::Blur;
}

bool hasBrushPage(const PaintTool tool)
{
  return hasBrush(tool) || tool == PaintTool::Rectangle || tool == PaintTool::Ellipse;
}

/** What the second slider changes, or an empty text if the tool doesn't have it. */
QString amountName(const PaintTool tool)
{
  return tool == PaintTool::Noise   ? PaintToolOptions::tr("Density")
         : tool == PaintTool::Blur  ? PaintToolOptions::tr("Strength")
         : tool == PaintTool::Shade ? QString{}
                                    : PaintToolOptions::tr("Opacity");
}

QString amountToolTip(const PaintTool tool)
{
  return tool == PaintTool::Noise  ? PaintToolOptions::tr("How many of the pixels change")
         : tool == PaintTool::Blur ? PaintToolOptions::tr("Strength of the blur")
                                   : PaintToolOptions::tr("Opacity of the brush");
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
  updateVisibleControls();
}

void PaintToolOptions::setTool(const PaintTool tool)
{
  if (tool == m_tool)
  {
    return;
  }

  const auto changesBrush =
    hasBrushPage(tool) && hasBrushPage(m_tool)
    && (brush(tool) != brush(m_tool) || hasBrush(tool) != hasBrush(m_tool) || amountName(tool) != amountName(m_tool));
  auto* page = hasBrushPage(tool)          ? m_brushPage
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
  return brushOf(tool);
}

void PaintToolOptions::setBrush(const PaintTool tool, const paint::Brush& brush)
{
  brushOf(tool) = paint::Brush{
    std::clamp(brush.size, 1, paint::Brush::MaxSize), std::clamp(brush.opacity, 1, 100)};
  updateBrushControls();
}

int PaintToolOptions::noiseDensity() const
{
  return m_noiseDensity;
}

void PaintToolOptions::setNoiseDensity(const int density)
{
  m_noiseDensity = std::clamp(density, 1, 100);
  updateBrushControls();
}

bool PaintToolOptions::noiseVaries() const
{
  return m_varyButton->isChecked();
}

void PaintToolOptions::setNoiseVaries(const bool varies)
{
  m_varyButton->setChecked(varies);
}

bool PaintToolOptions::shadesLighter() const
{
  return m_lighterButton->isChecked();
}

void PaintToolOptions::setShadesLighter(const bool lighter)
{
  (lighter ? m_lighterButton : m_darkerButton)->setChecked(true);
}

void PaintToolOptions::changeSize(const int steps)
{
  if (hasBrush(m_tool) && steps != 0)
  {
    const auto& sizes = brushSizes();
    const auto size = brushOf(m_tool).size;
    auto index = sizeIndex(size) + steps;
    if (steps < 0 && sizes[size_t(sizeIndex(size))] < size)
    {
      // The size lies between two of the list
      ++index;
    }

    const auto newSize = sizes[size_t(std::clamp(index, 0, int(sizes.size()) - 1))];
    if (newSize != size)
    {
      brushOf(m_tool).size = newSize;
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
  m_opacitySlider->setRange(1, 100);
  m_opacitySlider->setPageStep(10);
  m_opacityLabel = createValueLabel(tr("%1%").arg(100));

  m_sizeText = new QLabel{tr("Size")};
  m_opacityText = new QLabel{};
  m_sizeText->hide();
  m_opacityText->hide();

  const auto createToggle =
    [&](const char* objectName, const char* iconName, const QString& toolTip) {
      auto* button = new PaintToggleButton{iconName, toolTip};
      button->setObjectName(objectName);
      connect(button, &QToolButton::clicked, this, &PaintToolOptions::finished);
      return button;
    };
  m_varyButton = createToggle(
    "PaintToolOptions_Vary",
    "PaintVary.svg",
    tr("Also use the next lighter and darker shade"));
  m_lighterButton = createToggle(
    "PaintToolOptions_Lighter",
    "PaintLighter.svg",
    tr("Make pixels lighter (H to switch)"));
  m_darkerButton = createToggle(
    "PaintToolOptions_Darker", "PaintDarker.svg", tr("Make pixels darker (H to switch)"));

  auto* directions = new QButtonGroup{this};
  directions->addButton(m_lighterButton);
  directions->addButton(m_darkerButton);
  m_darkerButton->setChecked(true);

  auto* directionLayout = new QHBoxLayout{};
  directionLayout->setSpacing(0);
  directionLayout->addWidget(m_lighterButton);
  directionLayout->addWidget(m_darkerButton);

  auto* brushLayout = createRowLayout();
  brushLayout->addWidget(m_sizeText);
  brushLayout->addWidget(m_sizeSlider, 1);
  brushLayout->addWidget(m_sizeLabel);
  brushLayout->addWidget(m_opacityText);
  brushLayout->addWidget(m_opacitySlider, 1);
  brushLayout->addWidget(m_opacityLabel);
  brushLayout->addWidget(m_varyButton);
  brushLayout->addLayout(directionLayout);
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
    brushOf(m_tool).size = brushSizes()[size_t(value)];
    updateBrushControls();
    emit brushChanged();
  });
  connect(m_opacitySlider, &QSlider::valueChanged, this, [this](const int value) {
    currentAmount() = value;
    updateBrushControls();
    emit brushChanged();
  });
  for (auto* slider : {m_sizeSlider, m_opacitySlider})
  {
    connect(slider, &QSlider::sliderReleased, this, &PaintToolOptions::finished);
  }
}

const paint::Brush& PaintToolOptions::brushOf(const PaintTool tool) const
{
  switch (tool)
  {
  case PaintTool::Eraser:
    return m_eraser;
  case PaintTool::Noise:
    return m_noise;
  case PaintTool::Shade:
    return m_shade;
  case PaintTool::Blur:
    return m_blur;
  default:
    return m_pencil;
  }
}

paint::Brush& PaintToolOptions::brushOf(const PaintTool tool)
{
  return const_cast<paint::Brush&>(std::as_const(*this).brushOf(tool));
}

int& PaintToolOptions::currentAmount()
{
  return m_tool == PaintTool::Noise ? m_noiseDensity : brushOf(m_tool).opacity;
}

void PaintToolOptions::updateVisibleControls()
{
  const auto showTexts = width() >= MinWidthWithBrushTexts;
  const auto showSize = hasBrush(m_tool) || !hasBrushPage(m_tool);
  const auto showAmount = !amountName(m_tool).isEmpty();
  m_sizeText->setVisible(showTexts && showSize);
  m_sizeSlider->setVisible(showSize);
  m_sizeLabel->setVisible(showSize);
  m_opacityText->setVisible(showTexts && showAmount);
  m_opacitySlider->setVisible(showAmount);
  m_opacityLabel->setVisible(showAmount);
  m_varyButton->setVisible(m_tool == PaintTool::Noise);
  m_lighterButton->setVisible(m_tool == PaintTool::Shade);
  m_darkerButton->setVisible(m_tool == PaintTool::Shade);
}

void PaintToolOptions::updateBrushControls()
{
  const auto size = brushOf(m_tool).size;
  const auto amount = currentAmount();
  const auto sizeBlocker = QSignalBlocker{m_sizeSlider};
  const auto opacityBlocker = QSignalBlocker{m_opacitySlider};
  m_sizeSlider->setValue(sizeIndex(size));
  m_sizeLabel->setText(tr("%1 px").arg(size));
  m_opacitySlider->setValue(amount);
  m_opacitySlider->setAccessibleName(amountName(m_tool));
  m_opacitySlider->setToolTip(amountToolTip(m_tool));
  m_opacityText->setText(amountName(m_tool));
  m_opacityLabel->setText(tr("%1%").arg(amount));
}

} // namespace tb::ui
