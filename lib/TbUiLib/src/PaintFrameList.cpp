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

#include "ui/PaintFrameList.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QStyle>
#include <QTimer>

#include "paint/PaintDocument.h"
#include "ui/PaintThumbnail.h"
#include "ui/Spring.h"

#include <algorithm>
#include <cmath>

namespace tb::ui
{
namespace
{

constexpr auto ThumbnailSize = 36;
constexpr auto ThumbnailTop = 5;
constexpr auto NumberHeight = 14;
constexpr auto HighlightAlpha = 48;

bool hasReachedTarget(
  const double value, const double velocity, const double target, const double tolerance)
{
  return std::abs(value - target) < tolerance && std::abs(velocity) < tolerance * 20.0;
}

} // namespace

PaintFrameList::PaintFrameList(QWidget* parent)
  : QWidget{parent}
  , m_animationTimer{new QTimer{this}}
{
  // Clicking must not take the focus from the canvas, but the keyboard can reach the list
  setFocusPolicy(Qt::TabFocus);
  setAccessibleName(tr("Frames"));
  setFixedHeight(CellHeight);

  m_animationTimer->setInterval(8);
  m_animationTimer->setTimerType(Qt::PreciseTimer);
  connect(m_animationTimer, &QTimer::timeout, this, &PaintFrameList::animate);
}

void PaintFrameList::setDocument(
  const paint::PaintDocument* document, const size_t currentFrame)
{
  const auto animate =
    document && document == m_document && isVisible() && animationsEnabled();
  const auto oldFrameCount = m_frameCount;
  m_document = document;
  m_frameCount = document ? document->frameCount() : 0;
  m_currentFrame = currentFrame;
  auto structureChanged = m_frameCount != oldFrameCount;

  for (auto& cell : m_cells)
  {
    cell.leaving = true;
  }
  for (size_t i = 0; i < m_frameCount; ++i)
  {
    auto images = std::vector<const paint::PaintImage*>{};
    for (const auto& layer : m_document->layers())
    {
      images.push_back(&layer.image(i));
    }

    // A frame that is still leaving turns around if it's back
    auto it = std::ranges::find_if(m_cells, [&](const auto& cell) {
      return std::ranges::find_first_of(cell.images, images) != cell.images.end();
    });
    structureChanged = structureChanged || it == m_cells.end() || it->index != i;
    if (it == m_cells.end())
    {
      auto cell = Cell{};
      cell.index = i;
      cell.x = double(i * CellWidth) - CellWidth / 2.0;
      cell.opacity = 0.0;
      it = m_cells.insert(m_cells.end(), std::move(cell));
    }
    it->images = std::move(images);
    it->index = i;
    it->leaving = false;
    it->thumbnail = makeThumbnail(*m_document, i, ThumbnailSize, devicePixelRatioF());
  }

  if (structureChanged)
  {
    m_drag = std::nullopt;
    setMinimumWidth(int(m_frameCount) * CellWidth);
  }

  if (animate)
  {
    startAnimation();
  }
  else
  {
    finishAnimation();
  }
  update();
}

void PaintFrameList::setPlayingFrame(const std::optional<size_t> frame)
{
  if (frame != m_playingFrame)
  {
    m_playingFrame = frame;
    update();
  }
}

int PaintFrameList::cellCenter(const size_t frame) const
{
  return int(frame) * CellWidth + CellWidth / 2;
}

bool PaintFrameList::event(QEvent* event)
{
  if (event->type() == QEvent::ShortcutOverride)
  {
    // Otherwise, keys such as Delete would change the map while the list has the focus
    const auto* keyEvent = static_cast<QKeyEvent*>(event);
    if (!(keyEvent->modifiers() & (Qt::ControlModifier | Qt::MetaModifier)))
    {
      event->accept();
      return true;
    }
  }
  return QWidget::event(event);
}

void PaintFrameList::paintEvent(QPaintEvent*)
{
  if (m_frameCount == 0)
  {
    return;
  }

  auto painter = QPainter{this};
  painter.setRenderHint(QPainter::Antialiasing);

  auto color = palette().color(hasFocus() ? QPalette::Highlight : QPalette::WindowText);
  color.setAlpha(hasFocus() ? 2 * HighlightAlpha : HighlightAlpha);
  painter.setPen(Qt::NoPen);
  painter.setBrush(color);
  painter.drawRoundedRect(
    QRectF{m_highlightX + 1.0, 1.0, CellWidth - 2.0, CellHeight - 2.0}, 4.0, 4.0);

  for (const auto& cell : m_cells)
  {
    if (!isDragged(cell))
    {
      paintCell(painter, cell);
    }
  }
  // Above those that it passes
  for (const auto& cell : m_cells)
  {
    if (isDragged(cell))
    {
      paintCell(painter, cell);
    }
  }
}

void PaintFrameList::paintCell(QPainter& painter, const Cell& cell) const
{
  painter.setOpacity(std::clamp(cell.opacity, 0.0, 1.0));

  // Whole pixels keep the thumbnail sharp
  const auto x = std::round(cell.x);
  const auto size = cell.thumbnail.deviceIndependentSize();
  painter.drawPixmap(
    QPointF{
      x + std::floor((CellWidth - size.width()) / 2.0),
      ThumbnailTop + std::floor((ThumbnailSize - size.height()) / 2.0)},
    cell.thumbnail);

  const auto isPlaying = !cell.leaving && m_playingFrame == cell.index;
  auto numberFont = font();
  numberFont.setPointSizeF(numberFont.pointSizeF() * 0.8);
  numberFont.setBold(isPlaying);
  painter.setFont(numberFont);
  auto color = palette().color(QPalette::WindowText);
  if (!isPlaying && cell.index != m_currentFrame)
  {
    color.setAlpha(140);
  }
  painter.setPen(color);
  painter.drawText(
    QRectF{x, double(ThumbnailTop + ThumbnailSize), CellWidth, NumberHeight},
    Qt::AlignCenter,
    QString::number(cell.index + 1));
  if (isPlaying)
  {
    painter.fillRect(
      QRectF{x + CellWidth / 2.0 - 8.0, CellHeight - 4.0, 16.0, 2.0}, color);
  }
  painter.setOpacity(1.0);
}

void PaintFrameList::focusInEvent(QFocusEvent* event)
{
  QWidget::focusInEvent(event);
  update();
}

void PaintFrameList::focusOutEvent(QFocusEvent* event)
{
  QWidget::focusOutEvent(event);
  update();
}

void PaintFrameList::keyPressEvent(QKeyEvent* event)
{
  if (m_frameCount == 0)
  {
    QWidget::keyPressEvent(event);
    return;
  }

  switch (event->key())
  {
  case Qt::Key_Left:
  case Qt::Key_Right: {
    const auto right = event->key() == Qt::Key_Right;
    if (right ? m_currentFrame + 1 < m_frameCount : m_currentFrame > 0)
    {
      const auto newIndex = right ? m_currentFrame + 1 : m_currentFrame - 1;
      if (event->modifiers() & Qt::AltModifier)
      {
        emit frameMoved(m_currentFrame, newIndex);
      }
      else
      {
        emit frameSelected(newIndex);
      }
    }
    break;
  }
  case Qt::Key_Delete:
  case Qt::Key_Backspace:
    if (m_frameCount > 1)
    {
      emit frameRemoved(m_currentFrame);
    }
    break;
  case Qt::Key_Escape:
    emit finished();
    break;
  default:
    QWidget::keyPressEvent(event);
    break;
  }
}

void PaintFrameList::mousePressEvent(QMouseEvent* event)
{
  if (const auto frame = frameAt(event->position());
      frame && event->button() == Qt::LeftButton)
  {
    emit frameSelected(*frame);
    if (const auto* cell = cellOf(*frame))
    {
      m_drag = Drag{*frame, event->position(), targetX(*cell)};
    }
  }
}

void PaintFrameList::mouseMoveEvent(QMouseEvent* event)
{
  if (!m_drag || m_frameCount < 2)
  {
    return;
  }

  const auto distance = event->position().x() - m_drag->startPosition.x();
  m_drag->moving =
    m_drag->moving || std::abs(distance) >= QApplication::startDragDistance();
  if (m_drag->moving)
  {
    auto& cell = *cellOf(m_drag->frame);
    cell.x = std::clamp(
      m_drag->startX + distance, 0.0, double((m_frameCount - 1) * size_t(CellWidth)));
    cell.xVelocity = 0.0;
    m_highlightX = cell.x;
    m_highlightVelocity = 0.0;
    update();
    startAnimation();
    emit dragged(int(cell.x) + CellWidth / 2);
  }
}

void PaintFrameList::mouseReleaseEvent(QMouseEvent* event)
{
  if (m_drag && event->button() == Qt::LeftButton)
  {
    const auto frame = m_drag->frame;
    const auto newIndex =
      m_drag->moving ? size_t(std::lround(cellOf(frame)->x / CellWidth)) : frame;
    m_drag = std::nullopt;
    startAnimation();
    if (newIndex != frame)
    {
      emit frameMoved(frame, newIndex);
    }
    emit finished();
  }
}

void PaintFrameList::contextMenuEvent(QContextMenuEvent* event)
{
  const auto clicked = event->reason() == QContextMenuEvent::Mouse
                         ? frameAt(event->pos())
                         : std::optional{m_currentFrame};
  if (!clicked || m_frameCount == 0)
  {
    return;
  }

  m_drag = std::nullopt;
  const auto frame = *clicked;
  emit frameSelected(frame);

  auto menu = QMenu{this};
  const auto addAction = [&](const QString& text, const bool enabled, auto callback) {
    menu.addAction(text, this, callback)->setEnabled(enabled);
  };
  addAction(tr("Duplicate"), true, [&]() { emit frameDuplicated(frame); });
  menu.addSeparator();
  addAction(tr("Move left"), frame > 0, [&]() { emit frameMoved(frame, frame - 1); });
  addAction(tr("Move right"), frame + 1 < m_frameCount, [&]() {
    emit frameMoved(frame, frame + 1);
  });
  menu.addSeparator();
  addAction(tr("Remove"), m_frameCount > 1, [&]() { emit frameRemoved(frame); });
  menu.exec(event->globalPos());
}

std::optional<size_t> PaintFrameList::frameAt(const QPointF& position) const
{
  const auto slot = int(std::floor(position.x() / CellWidth));
  return slot >= 0 && size_t(slot) < m_frameCount ? std::optional{size_t(slot)}
                                                  : std::nullopt;
}

PaintFrameList::Cell* PaintFrameList::cellOf(const size_t frame)
{
  const auto it = std::ranges::find_if(
    m_cells, [&](const auto& cell) { return !cell.leaving && cell.index == frame; });
  return it != m_cells.end() ? &*it : nullptr;
}

const PaintFrameList::Cell* PaintFrameList::cellOf(const size_t frame) const
{
  return const_cast<PaintFrameList*>(this)->cellOf(frame);
}

bool PaintFrameList::isDragged(const Cell& cell) const
{
  return m_drag && m_drag->moving && !cell.leaving && cell.index == m_drag->frame;
}

double PaintFrameList::targetX(const Cell& cell) const
{
  auto slot = int(cell.index);
  if (m_drag && m_drag->moving && !isDragged(cell))
  {
    // Make room for the frame that is being dragged
    const auto oldSlot = int(m_drag->frame);
    const auto newSlot = int(std::lround(cellOf(m_drag->frame)->x / CellWidth));
    if (slot > oldSlot && slot <= newSlot)
    {
      --slot;
    }
    else if (slot < oldSlot && slot >= newSlot)
    {
      ++slot;
    }
  }
  return double(slot * CellWidth);
}

bool PaintFrameList::animationsEnabled() const
{
  return style()->styleHint(QStyle::SH_Widget_Animation_Duration, nullptr, this) > 0;
}

void PaintFrameList::startAnimation()
{
  if (!animationsEnabled())
  {
    finishAnimation();
  }
  else if (!m_animationTimer->isActive())
  {
    m_animationClock.start();
    m_animationTimer->start();
  }
}

void PaintFrameList::finishAnimation()
{
  m_animationTimer->stop();

  std::erase_if(m_cells, [](const auto& cell) { return cell.leaving; });
  for (auto& cell : m_cells)
  {
    cell.opacity = 1.0;
    cell.opacityVelocity = 0.0;
    if (!isDragged(cell))
    {
      cell.x = targetX(cell);
      cell.xVelocity = 0.0;
    }
    if (cell.index == m_currentFrame)
    {
      m_highlightX = cell.x;
      m_highlightVelocity = 0.0;
    }
  }
  update();
}

void PaintFrameList::animate()
{
  const auto seconds = double(m_animationClock.nsecsElapsed()) / 1e9;
  m_animationClock.restart();

  auto done = true;
  for (auto& cell : m_cells)
  {
    const auto targetOpacity = cell.leaving ? 0.0 : 1.0;
    moveOnSpring(cell.opacity, cell.opacityVelocity, targetOpacity, seconds);
    done =
      done && hasReachedTarget(cell.opacity, cell.opacityVelocity, targetOpacity, 0.02);

    if (!cell.leaving && !isDragged(cell))
    {
      const auto target = targetX(cell);
      moveOnSpring(cell.x, cell.xVelocity, target, seconds);
      done = done && hasReachedTarget(cell.x, cell.xVelocity, target, 0.25);
    }
    if (!cell.leaving && cell.index == m_currentFrame)
    {
      const auto target = isDragged(cell) ? cell.x : targetX(cell);
      moveOnSpring(m_highlightX, m_highlightVelocity, target, seconds);
      done = done && hasReachedTarget(m_highlightX, m_highlightVelocity, target, 0.25);
    }
  }

  if (done)
  {
    finishAnimation();
  }
  update();
}

} // namespace tb::ui
