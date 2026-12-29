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

#include "ui/SlidePanel.h"

#include <QEvent>
#include <QResizeEvent>
#include <QTimer>

#include "ui/Spring.h"

#include <cmath>

namespace tb::ui
{

SlidePanel::SlidePanel(QWidget* content, QWidget* parent)
  : QWidget{parent}
  , m_content{content}
  , m_animationTimer{new QTimer{this}}
{
  m_content->setParent(this);
  m_content->installEventFilter(this);

  m_animationTimer->setInterval(8);
  m_animationTimer->setTimerType(Qt::PreciseTimer);
  connect(m_animationTimer, &QTimer::timeout, this, &SlidePanel::animate);

  setFixedHeight(0);
  hide();
}

bool SlidePanel::isOpen() const
{
  return m_open;
}

void SlidePanel::setOpen(const bool open)
{
  if (m_open != open)
  {
    m_open = open;
    if (m_open)
    {
      show();
      m_content->show();
    }
    // So that it cannot be used while it slides away
    m_content->setEnabled(m_open);
    startAnimation();
  }
}

void SlidePanel::resizeEvent(QResizeEvent* event)
{
  QWidget::resizeEvent(event);
  updateContentGeometry();
  if (event->size().width() != event->oldSize().width())
  {
    startAnimation();
  }
}

bool SlidePanel::eventFilter(QObject* object, QEvent* event)
{
  if (object == m_content && event->type() == QEvent::LayoutRequest)
  {
    startAnimation();
  }
  return QWidget::eventFilter(object, event);
}

int SlidePanel::contentHeight() const
{
  return m_content->hasHeightForWidth() ? m_content->heightForWidth(width())
                                        : m_content->sizeHint().height();
}

int SlidePanel::targetHeight() const
{
  return m_open ? contentHeight() : 0;
}

void SlidePanel::updateContentGeometry()
{
  const auto fullHeight = contentHeight();
  m_content->setGeometry(0, height() - fullHeight, width(), fullHeight);
}

void SlidePanel::startAnimation()
{
  if (!m_animationTimer->isActive() && std::lround(m_height) != targetHeight())
  {
    m_animationClock.start();
    m_animationTimer->start();
  }
}

void SlidePanel::animate()
{
  const auto seconds = double(m_animationClock.nsecsElapsed()) / 1e9;
  m_animationClock.restart();

  const auto target = double(targetHeight());
  moveOnSpring(m_height, m_velocity, target, seconds);
  if (std::abs(m_height - target) < 0.5 && std::abs(m_velocity) < 5.0)
  {
    m_height = target;
    m_velocity = 0.0;
    m_animationTimer->stop();
  }

  setFixedHeight(int(std::lround(std::max(m_height, 0.0))));
  updateContentGeometry();
  if (!m_open && !m_animationTimer->isActive())
  {
    hide();
  }
}

} // namespace tb::ui
