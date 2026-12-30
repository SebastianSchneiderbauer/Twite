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

#include "ui/ResizePanel.h"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QToolButton>

#include "ui/ViewConstants.h"

namespace tb::ui
{
namespace
{

// Like the options of the tools, whose place this panel takes
constexpr auto RowHeight = 28;
constexpr auto MinWidthWithCancel = 260;

} // namespace

ResizePanel::ResizePanel(QWidget* parent)
  : QWidget{parent}
{
  createGui();
}

QSize ResizePanel::textureSize() const
{
  return {m_widthBox->value(), m_heightBox->value()};
}

void ResizePanel::setTextureSize(const QSize& size)
{
  const auto widthBlocker = QSignalBlocker{m_widthBox};
  const auto heightBlocker = QSignalBlocker{m_heightBox};
  m_widthBox->setValue(size.width());
  m_heightBox->setValue(size.height());
}

void ResizePanel::setMaxTextureSize(const QSize& size)
{
  const auto widthBlocker = QSignalBlocker{m_widthBox};
  const auto heightBlocker = QSignalBlocker{m_heightBox};
  m_widthBox->setMaximum(size.width());
  m_heightBox->setMaximum(size.height());
}

bool ResizePanel::event(QEvent* event)
{
  if (event->type() == QEvent::ShortcutOverride)
  {
    // Otherwise, the map would react to the keys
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

void ResizePanel::keyPressEvent(QKeyEvent* event)
{
  // The fields pass on the keys that they don't use. The texture editor must not use them
  // as shortcuts.
  event->accept();
  switch (event->key())
  {
  case Qt::Key_Escape:
    emit cancelled();
    break;
  case Qt::Key_Return:
  case Qt::Key_Enter:
    emit accepted();
    break;
  default:
    break;
  }
}

void ResizePanel::resizeEvent(QResizeEvent* event)
{
  QWidget::resizeEvent(event);
  // The Escape key and the button that has opened this panel do the same
  m_cancelButton->setVisible(width() >= MinWidthWithCancel);
}

void ResizePanel::createGui()
{
  // The row must not widen the pane
  setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
  setFixedHeight(RowHeight);

  const auto createSizeBox = [&](const char* objectName, const QString& name) {
    auto* box = new QSpinBox{};
    box->setObjectName(objectName);
    box->setAccessibleName(name);
    box->setToolTip(name);
    box->setMinimum(1);
    box->setFixedWidth(66);
    connect(box, &QSpinBox::valueChanged, this, [&]() {
      emit textureSizeChanged(textureSize());
    });
    return box;
  };
  m_widthBox = createSizeBox("ResizePanel_Width", tr("Width in pixels"));
  m_heightBox = createSizeBox("ResizePanel_Height", tr("Height in pixels"));

  const auto createButton =
    [](const char* objectName, const QString& text, const QString& toolTip) {
      auto* button = new QToolButton{};
      button->setObjectName(objectName);
      button->setText(text);
      button->setToolTip(toolTip);
      button->setAutoRaise(true);
      button->setFocusPolicy(Qt::NoFocus);
      return button;
    };
  m_cancelButton =
    createButton("ResizePanel_Cancel", tr("Cancel"), tr("Keep the old size (Escape)"));
  m_acceptButton = createButton(
    "ResizePanel_Accept",
    tr("Resize"),
    tr("Cut off what is outside of the frame, and make new pixels transparent (Return)"));
  connect(m_cancelButton, &QToolButton::clicked, this, &ResizePanel::cancelled);
  connect(m_acceptButton, &QToolButton::clicked, this, &ResizePanel::accepted);

  auto* layout = new QHBoxLayout{};
  layout->setSizeConstraint(QLayout::SetNoConstraint);
  layout->setContentsMargins(
    LayoutConstants::WideHMargin, 0, LayoutConstants::WideHMargin, 0);
  layout->setSpacing(LayoutConstants::MediumHMargin);
  layout->addWidget(m_widthBox);
  layout->addWidget(new QLabel{QString{QChar{0x00D7}}});
  layout->addWidget(m_heightBox);
  layout->addStretch(1);
  layout->addWidget(m_cancelButton);
  layout->addWidget(m_acceptButton);
  setLayout(layout);
}

} // namespace tb::ui
