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

#include "ui/PaintLayerPanel.h"

#include <QFontMetrics>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSlider>
#include <QToolButton>
#include <QVBoxLayout>

#include "paint/PaintDocument.h"
#include "ui/BitmapButton.h"
#include "ui/PaintLayerList.h"
#include "ui/ViewConstants.h"

#include <algorithm>

namespace tb::ui
{
namespace
{

constexpr auto MaxVisibleRows = size_t(5);

} // namespace

PaintLayerPanel::PaintLayerPanel(QWidget* parent)
  : QWidget{parent}
{
  createGui();
}

PaintLayerList& PaintLayerPanel::list()
{
  return *m_list;
}

void PaintLayerPanel::setDocument(
  const paint::PaintDocument* document, const size_t activeLayer, const size_t frame)
{
  const auto activeLayerChanged = document != m_document || activeLayer != m_activeLayer;
  m_document = document;
  m_activeLayer = activeLayer;
  m_list->setDocument(document, activeLayer, frame);

  if (m_document)
  {
    const auto layerCount = m_document->layers().size();
    m_scrollArea->setFixedHeight(
      int(std::min(layerCount, MaxVisibleRows)) * PaintLayerList::RowHeight);
    if (activeLayerChanged)
    {
      m_scrollArea->ensureVisible(
        0, m_list->rowCenter(activeLayer), 0, PaintLayerList::RowHeight / 2);
    }
    updateControls();
  }
}

bool PaintLayerPanel::event(QEvent* event)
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

bool PaintLayerPanel::eventFilter(QObject* object, QEvent* event)
{
  // The slider can change its value when it's pressed, before it says that it's dragged
  if (
    object == m_opacitySlider
    && (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::MouseButtonRelease))
  {
    m_sliderPressed = event->type() == QEvent::MouseButtonPress;
    m_opacityDragged = false;
  }
  return QWidget::eventFilter(object, event);
}

void PaintLayerPanel::createGui()
{
  m_list = new PaintLayerList{};

  m_scrollArea = new QScrollArea{};
  m_scrollArea->setWidget(m_list);
  m_scrollArea->setWidgetResizable(true);
  m_scrollArea->setFrameShape(QFrame::NoFrame);
  m_scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  m_scrollArea->setFocusPolicy(Qt::NoFocus);

  auto* addButton = createBitmapButton("Add.svg", tr("Add a layer above this one"));
  addButton->setObjectName("PaintLayerPanel_Add");
  addButton->setFocusPolicy(Qt::TabFocus);

  m_removeButton = createBitmapButton("Remove.svg", tr("Remove this layer"));
  m_removeButton->setObjectName("PaintLayerPanel_Remove");
  m_removeButton->setFocusPolicy(Qt::TabFocus);

  m_mergeButton = new QToolButton{};
  m_mergeButton->setObjectName("PaintLayerPanel_Merge");
  m_mergeButton->setText(tr("Merge down"));
  m_mergeButton->setToolTip(tr("Merge this layer into the one below it"));
  m_mergeButton->setAutoRaise(true);
  m_mergeButton->setFocusPolicy(Qt::TabFocus);

  m_opacitySlider = new QSlider{Qt::Horizontal};
  m_opacitySlider->setObjectName("PaintLayerPanel_Opacity");
  m_opacitySlider->setAccessibleName(tr("Opacity"));
  m_opacitySlider->setToolTip(tr("Opacity of this layer"));
  m_opacitySlider->setRange(0, 100);
  m_opacitySlider->setPageStep(10);
  m_opacitySlider->setFocusPolicy(Qt::TabFocus);
  m_opacitySlider->setMinimumWidth(50);
  m_opacitySlider->setMaximumWidth(120);

  // The slider must not move when the number gets shorter
  m_opacityLabel = new QLabel{};
  m_opacityLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  m_opacityLabel->setFixedWidth(QFontMetrics{font()}.horizontalAdvance(tr("100%")) + 4);

  auto* controlLayout = new QHBoxLayout{};
  controlLayout->setContentsMargins(
    LayoutConstants::WideHMargin,
    LayoutConstants::MediumVMargin,
    LayoutConstants::WideHMargin,
    LayoutConstants::MediumVMargin);
  controlLayout->setSpacing(LayoutConstants::WideHMargin);
  controlLayout->addWidget(addButton);
  controlLayout->addWidget(m_removeButton);
  controlLayout->addWidget(m_mergeButton);
  controlLayout->addStretch(1);
  controlLayout->addWidget(m_opacitySlider, 2);
  controlLayout->addWidget(m_opacityLabel);

  auto* layout = new QVBoxLayout{};
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);
  layout->addWidget(m_scrollArea);
  layout->addLayout(controlLayout);
  setLayout(layout);

  connect(addButton, &QToolButton::clicked, this, &PaintLayerPanel::layerAdded);
  connect(m_removeButton, &QToolButton::clicked, this, [&]() {
    emit m_list->layerRemoved(m_activeLayer);
  });
  connect(m_mergeButton, &QToolButton::clicked, this, [&]() {
    emit m_list->layerMergedDown(m_activeLayer);
  });
  m_opacitySlider->installEventFilter(this);
  connect(
    m_opacitySlider, &QSlider::sliderReleased, this, [&]() { emit m_list->finished(); });
  connect(m_opacitySlider, &QSlider::valueChanged, this, [&](const int value) {
    const auto isDrag = m_sliderPressed;
    const auto replacesPrevious = isDrag && m_opacityDragged;
    m_opacityDragged = isDrag;
    emit opacityChanged(uint8_t(qRound(value * 255.0 / 100.0)), replacesPrevious);
  });
}

void PaintLayerPanel::updateControls()
{
  const auto& layer = m_document->layers()[m_activeLayer];
  m_removeButton->setEnabled(m_document->layers().size() > 1);
  m_mergeButton->setEnabled(m_list->canMergeDown(m_activeLayer));

  const auto percent = qRound(layer.opacity() * 100.0 / 255.0);
  m_opacityLabel->setText(tr("%1%").arg(percent));
  const auto blocker = QSignalBlocker{m_opacitySlider};
  m_opacitySlider->setValue(percent);
}

} // namespace tb::ui
