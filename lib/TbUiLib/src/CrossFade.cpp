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

#include "ui/CrossFade.h"

#include <QGraphicsOpacityEffect>
#include <QLabel>
#include <QPropertyAnimation>
#include <QStyle>
#include <QWidget>

namespace tb::ui
{
namespace
{

constexpr auto OverlayName = "CrossFade_Overlay";
constexpr auto Milliseconds = 150;

} // namespace

void crossFade(QWidget& widget, const QRect& rect)
{
  if (
    !widget.isVisible() || rect.isEmpty()
    || widget.style()->styleHint(QStyle::SH_Widget_Animation_Duration, nullptr, &widget)
         <= 0)
  {
    return;
  }

  // If the last change is still fading, its picture is part of the new one
  const auto picture = widget.grab(rect);
  delete widget.findChild<QWidget*>(OverlayName, Qt::FindDirectChildrenOnly);

  auto* overlay = new QLabel{&widget};
  overlay->setObjectName(OverlayName);
  overlay->setAttribute(Qt::WA_TransparentForMouseEvents);
  overlay->setPixmap(picture);
  overlay->setGeometry(rect);

  auto* effect = new QGraphicsOpacityEffect{overlay};
  effect->setOpacity(1.0);
  overlay->setGraphicsEffect(effect);
  overlay->show();
  overlay->raise();

  auto* animation = new QPropertyAnimation{effect, "opacity", overlay};
  animation->setDuration(Milliseconds);
  animation->setEndValue(0.0);
  QObject::connect(
    animation, &QPropertyAnimation::finished, overlay, &QWidget::deleteLater);
  animation->start();
}

} // namespace tb::ui
