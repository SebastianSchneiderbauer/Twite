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

#include "ui/PaintToggleButton.h"

#include <QPainter>
#include <QStyle>
#include <QVariantAnimation>

#include "ui/ImageUtils.h"

namespace tb::ui
{

PaintToggleButton::PaintToggleButton(
  const QString& iconName, const QString& toolTip, QWidget* parent)
  : QToolButton{parent}
  , m_animation{new QVariantAnimation{this}}
{
  setIcon(loadSVGIcon(iconName.toStdString()));
  setToolTip(toolTip);
  setAccessibleName(toolTip);
  setCheckable(true);
  setFixedSize(26, 22);
  // Drawing goes on in the canvas, so it must keep the focus
  setFocusPolicy(Qt::NoFocus);

  m_animation->setDuration(150);
  connect(m_animation, &QVariantAnimation::valueChanged, this, [this](const auto& value) {
    m_highlight = value.toDouble();
    update();
  });
  connect(this, &QToolButton::toggled, this, &PaintToggleButton::updateHighlight);
}

void PaintToggleButton::paintEvent(QPaintEvent*)
{
  auto painter = QPainter{this};
  painter.setRenderHint(QPainter::Antialiasing);

  auto color = palette().color(QPalette::WindowText);
  color.setAlphaF(float(isDown() ? 0.3 : 0.19 * m_highlight));
  painter.setPen(Qt::NoPen);
  painter.setBrush(color);
  painter.drawRoundedRect(QRectF{rect()}, 4.0, 4.0);

  const auto iconRect =
    QStyle::alignedRect(layoutDirection(), Qt::AlignCenter, iconSize(), rect());
  icon().paint(
    &painter, iconRect, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);
}

void PaintToggleButton::updateHighlight()
{
  const auto target = isChecked() ? 1.0 : 0.0;
  m_animation->stop();

  const auto animationsEnabled =
    style()->styleHint(QStyle::SH_Widget_Animation_Duration, nullptr, this) > 0;
  if (animationsEnabled && isVisible())
  {
    // Starts from what is shown now, so that a quick second click turns it around
    m_animation->setStartValue(m_highlight);
    m_animation->setEndValue(target);
    m_animation->start();
  }
  else
  {
    m_highlight = target;
    update();
  }
}

} // namespace tb::ui
