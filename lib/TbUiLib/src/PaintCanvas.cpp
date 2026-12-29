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

#include "ui/PaintCanvas.h"

#include <QKeyEvent>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPaintEvent>
#include <QPainter>
#include <QStyle>
#include <QTimer>
#include <QWheelEvent>

#include "paint/PaintDocument.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace tb::ui
{
namespace
{

// Whole numbers keep all pixels the same size
constexpr auto ZoomLevels = std::array{
  0.125, 0.25, 0.5, 1.0, 2.0, 3.0, 4.0, 6.0, 8.0, 12.0, 16.0, 24.0, 32.0, 48.0, 64.0};
static_assert(ZoomLevels.front() == PaintCanvas::MinZoom);
static_assert(ZoomLevels.back() == PaintCanvas::MaxZoom);

constexpr auto FitMargin = 16;
constexpr auto WheelStep = 120;

// A critically damped spring that settles in about 250 ms
constexpr auto SpringFrequency = 25.0;

QBrush makeCheckerboard()
{
  constexpr auto size = 8;
  auto tile = QPixmap{size * 2, size * 2};
  tile.fill(QColor{96, 96, 96});
  auto painter = QPainter{&tile};
  painter.fillRect(0, 0, size, size, QColor{128, 128, 128});
  painter.fillRect(size, size, size, size, QColor{128, 128, 128});
  return QBrush{tile};
}

void moveOnSpring(
  double& value, double& velocity, const double target, const double seconds)
{
  // The exact solution, so it's stable for any duration
  const auto distance = value - target;
  const auto rate = velocity + SpringFrequency * distance;
  const auto decay = std::exp(-SpringFrequency * seconds);
  value = target + (distance + rate * seconds) * decay;
  velocity = (velocity - SpringFrequency * rate * seconds) * decay;
}

} // namespace

PaintCanvas::PaintCanvas(QWidget* parent)
  : QWidget{parent}
  , m_animationTimer{new QTimer{this}}
{
  setFocusPolicy(Qt::StrongFocus);
  setMinimumSize(100, 100);

  m_animationTimer->setInterval(8);
  m_animationTimer->setTimerType(Qt::PreciseTimer);
  connect(m_animationTimer, &QTimer::timeout, this, &PaintCanvas::animate);
  updateCursor();
}

void PaintCanvas::setDocument(const paint::PaintDocument* document)
{
  finishStroke();

  m_document = document;
  m_image = QImage{};
  if (m_document)
  {
    documentDidChange(m_document->bounds());
  }
  updateCursor();
  update();
}

void PaintCanvas::documentDidChange(const paint::PaintRect& rect)
{
  if (!m_document)
  {
    return;
  }

  const auto size = QSize{m_document->width(), m_document->height()};
  const auto sizeChanged = m_image.size() != size;
  if (sizeChanged)
  {
    m_image = QImage{size, QImage::Format_RGBA8888};
  }

  const auto changed = sizeChanged ? m_document->bounds() : rect;
  if (changed.empty())
  {
    return;
  }

  const auto pixels = m_document->flatten(changed);
  const auto rowSize = size_t(changed.width) * 4;
  for (auto y = 0; y < changed.height; ++y)
  {
    std::copy_n(
      pixels.data() + size_t(y) * rowSize,
      rowSize,
      m_image.scanLine(changed.y + y) + size_t(changed.x) * 4);
  }

  if (sizeChanged)
  {
    m_fitted = true;
    setTargetView(fittedView(), false);
  }
  else
  {
    const auto imageRect = QRectF(changed.x, changed.y, changed.width, changed.height);
    update(widgetRect(imageRect).toAlignedRect().adjusted(-1, -1, 1, 1));
  }
}

double PaintCanvas::zoom() const
{
  return std::exp2(m_targetView.logZoom);
}

void PaintCanvas::zoomIn()
{
  zoomBySteps(1, QRectF{rect()}.center());
}

void PaintCanvas::zoomOut()
{
  zoomBySteps(-1, QRectF{rect()}.center());
}

void PaintCanvas::zoomToFit()
{
  m_fitted = true;
  setTargetView(fittedView(), true);
}

QPoint PaintCanvas::pixelAt(const QPointF& position) const
{
  const auto imagePosition = (position - origin()) / std::exp2(m_view.logZoom);
  return {int(std::floor(imagePosition.x())), int(std::floor(imagePosition.y()))};
}

bool PaintCanvas::strokeActive() const
{
  return m_strokePixel.has_value();
}

void PaintCanvas::finishStroke()
{
  if (m_strokePixel)
  {
    m_strokePixel = std::nullopt;
    emit strokeFinished();
  }
}

void PaintCanvas::cancelStroke()
{
  if (m_strokePixel)
  {
    m_strokePixel = std::nullopt;
    emit strokeCancelled();
  }
}

QSize PaintCanvas::sizeHint() const
{
  return {400, 400};
}

bool PaintCanvas::event(QEvent* event)
{
  if (event->type() == QEvent::ShortcutOverride)
  {
    // Otherwise, keys such as Delete would change the map while the canvas has the focus
    const auto* keyEvent = static_cast<QKeyEvent*>(event);
    if (!(keyEvent->modifiers()
          & (Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier)))
    {
      event->accept();
      return true;
    }
  }
  else if (event->type() == QEvent::NativeGesture)
  {
    const auto* gestureEvent = static_cast<QNativeGestureEvent*>(event);
    if (gestureEvent->gestureType() == Qt::ZoomNativeGesture)
    {
      const auto factor = std::max(0.1, 1.0 + gestureEvent->value());
      const auto anchor = gestureEvent->position();
      zoomTo(zoom() * factor, anchor);
      // The view must stay under the fingers
      setTargetView(m_targetView, false);
      return true;
    }
  }
  return QWidget::event(event);
}

void PaintCanvas::paintEvent(QPaintEvent* event)
{
  auto painter = QPainter{this};
  painter.fillRect(event->rect(), palette().color(QPalette::Base));

  if (m_image.isNull())
  {
    return;
  }

  const auto zoom = std::exp2(m_view.logZoom);
  const auto topLeft = pixelAt(event->rect().topLeft());
  const auto bottomRight = pixelAt(event->rect().bottomRight());
  const auto source = QRect{topLeft, bottomRight}.intersected(m_image.rect());
  if (source.isEmpty())
  {
    return;
  }

  static const auto checkerboard = makeCheckerboard();
  const auto target = widgetRect(QRectF{source});
  painter.fillRect(target, checkerboard);

  painter.setRenderHint(QPainter::SmoothPixmapTransform, zoom < 1.0);
  painter.drawImage(target, m_image, QRectF{source});

  if (zoom >= MinGridZoom)
  {
    painter.setPen(QPen{QColor{128, 128, 128, 96}, 0});
    for (auto x = source.left(); x <= source.right() + 1; ++x)
    {
      const auto position = origin().x() + x * zoom;
      painter.drawLine(
        QPointF{position, target.top()}, QPointF{position, target.bottom()});
    }
    for (auto y = source.top(); y <= source.bottom() + 1; ++y)
    {
      const auto position = origin().y() + y * zoom;
      painter.drawLine(
        QPointF{target.left(), position}, QPointF{target.right(), position});
    }
  }
}

void PaintCanvas::resizeEvent(QResizeEvent* event)
{
  if (m_fitted)
  {
    setTargetView(fittedView(), false);
  }
  QWidget::resizeEvent(event);
}

void PaintCanvas::hideEvent(QHideEvent* event)
{
  finishStroke();
  QWidget::hideEvent(event);
}

void PaintCanvas::focusOutEvent(QFocusEvent* event)
{
  // The key release goes to the widget that has the focus now
  m_spacePressed = false;
  updateCursor();
  QWidget::focusOutEvent(event);
}

void PaintCanvas::keyPressEvent(QKeyEvent* event)
{
  switch (event->key())
  {
  case Qt::Key_Escape:
    cancelStroke();
    break;
  case Qt::Key_Plus:
  case Qt::Key_Equal:
    zoomIn();
    break;
  case Qt::Key_Minus:
    zoomOut();
    break;
  case Qt::Key_0:
    zoomToFit();
    break;
  case Qt::Key_Space:
    m_spacePressed = true;
    updateCursor();
    break;
  default:
    QWidget::keyPressEvent(event);
    break;
  }
}

void PaintCanvas::keyReleaseEvent(QKeyEvent* event)
{
  if (event->key() == Qt::Key_Space && !event->isAutoRepeat())
  {
    m_spacePressed = false;
    updateCursor();
  }
  else
  {
    QWidget::keyReleaseEvent(event);
  }
}

void PaintCanvas::mousePressEvent(QMouseEvent* event)
{
  if (!m_document || m_strokePixel || m_panPosition)
  {
    return;
  }

  if (
    event->button() == Qt::MiddleButton
    || (event->button() == Qt::LeftButton && m_spacePressed))
  {
    m_panPosition = event->position();
    updateCursor();
  }
  else if (event->button() == Qt::LeftButton)
  {
    m_strokePixel = pixelAt(event->position());
    emit strokeStarted(*m_strokePixel);
  }
}

void PaintCanvas::mouseMoveEvent(QMouseEvent* event)
{
  if (m_panPosition)
  {
    pan(event->position() - *m_panPosition);
    m_panPosition = event->position();
  }
  else if (m_strokePixel)
  {
    const auto pixel = pixelAt(event->position());
    if (pixel != *m_strokePixel)
    {
      const auto previousPixel = *m_strokePixel;
      m_strokePixel = pixel;
      emit strokeContinued(previousPixel, pixel);
    }
  }
}

void PaintCanvas::mouseReleaseEvent(QMouseEvent* event)
{
  if (m_panPosition && !(event->buttons() & (Qt::LeftButton | Qt::MiddleButton)))
  {
    m_panPosition = std::nullopt;
    updateCursor();
  }
  else if (event->button() == Qt::LeftButton)
  {
    finishStroke();
  }
}

void PaintCanvas::wheelEvent(QWheelEvent* event)
{
  if (!m_document)
  {
    return;
  }

  // Only trackpads report phases. They scroll, and mouse wheels zoom.
  if (event->phase() != Qt::NoScrollPhase && !(event->modifiers() & Qt::ControlModifier))
  {
    pan(event->pixelDelta());
  }
  else
  {
    m_wheelDelta += event->angleDelta().y();
    const auto steps = m_wheelDelta / WheelStep;
    m_wheelDelta -= steps * WheelStep;
    zoomBySteps(steps, event->position());
  }
  event->accept();
}

/** The widget position of the top left corner of the image. */
QPointF PaintCanvas::origin() const
{
  const auto position =
    QRectF{rect()}.center() - m_view.center * std::exp2(m_view.logZoom);
  // Pixels are only drawn with the same size if they start at a whole position
  return {std::round(position.x()), std::round(position.y())};
}

QRectF PaintCanvas::widgetRect(const QRectF& imageRect) const
{
  const auto zoom = std::exp2(m_view.logZoom);
  return {origin() + imageRect.topLeft() * zoom, imageRect.size() * zoom};
}

PaintCanvas::View PaintCanvas::fittedView() const
{
  if (m_image.isNull())
  {
    return {};
  }

  const auto zoom = std::min(
    double(width() - 2 * FitMargin) / m_image.width(),
    double(height() - 2 * FitMargin) / m_image.height());

  // The highest level that fits, or the lowest level if none does
  const auto it = std::ranges::upper_bound(ZoomLevels, zoom);
  const auto level = it == ZoomLevels.begin() ? ZoomLevels.front() : *std::prev(it);
  return {std::log2(level), QRectF{m_image.rect()}.center()};
}

/** Keeps a part of the image in view. */
QPointF PaintCanvas::clampCenter(const QPointF& center) const
{
  return {
    std::clamp(center.x(), 0.0, double(m_image.width())),
    std::clamp(center.y(), 0.0, double(m_image.height()))};
}

/** Changes the zoom while the image position at the given widget position stays there. */
void PaintCanvas::zoomTo(const double zoom, const QPointF& anchor)
{
  if (m_image.isNull())
  {
    return;
  }

  const auto newZoom = std::clamp(zoom, MinZoom, MaxZoom);
  const auto offset = anchor - QRectF{rect()}.center();
  const auto imagePosition =
    m_targetView.center + offset / std::exp2(m_targetView.logZoom);

  m_fitted = false;
  setTargetView({std::log2(newZoom), imagePosition - offset / newZoom}, true);
}

void PaintCanvas::zoomBySteps(const int steps, const QPointF& anchor)
{
  auto newZoom = zoom();
  for (auto i = 0; i < std::abs(steps); ++i)
  {
    // Allow for rounding errors of the logarithm
    if (steps > 0)
    {
      const auto it = std::ranges::upper_bound(ZoomLevels, newZoom * 1.001);
      newZoom = it != ZoomLevels.end() ? *it : MaxZoom;
    }
    else
    {
      const auto it = std::ranges::lower_bound(ZoomLevels, newZoom * 0.999);
      newZoom = it != ZoomLevels.begin() ? *std::prev(it) : MinZoom;
    }
  }

  if (steps != 0)
  {
    zoomTo(newZoom, anchor);
  }
}

void PaintCanvas::pan(const QPointF& delta)
{
  if (!m_image.isNull())
  {
    m_fitted = false;

    // A zoom that is still moving goes on while panning
    const auto offset = delta / std::exp2(m_view.logZoom);
    const auto oldCenter = m_targetView.center;
    m_targetView.center = clampCenter(oldCenter - offset);
    m_view.center += m_targetView.center - oldCenter;
    update();
  }
}

void PaintCanvas::setTargetView(const View& view, const bool animate)
{
  const auto zoomBefore = zoom();

  m_targetView = view;
  if (!m_image.isNull())
  {
    m_targetView.center = clampCenter(view.center);
  }

  const auto animationsEnabled =
    style()->styleHint(QStyle::SH_Widget_Animation_Duration, nullptr, this) > 0;
  if (animate && animationsEnabled && isVisible())
  {
    if (!m_animationTimer->isActive())
    {
      m_animationClock.start();
      m_animationTimer->start();
    }
  }
  else
  {
    m_animationTimer->stop();
    m_view = m_targetView;
    m_velocity = {};
  }

  if (zoom() != zoomBefore)
  {
    emit zoomChanged(zoom());
  }
  update();
}

void PaintCanvas::animate()
{
  const auto seconds = double(m_animationClock.nsecsElapsed()) / 1e9;
  m_animationClock.restart();

  moveOnSpring(m_view.logZoom, m_velocity.logZoom, m_targetView.logZoom, seconds);
  moveOnSpring(
    m_view.center.rx(), m_velocity.center.rx(), m_targetView.center.x(), seconds);
  moveOnSpring(
    m_view.center.ry(), m_velocity.center.ry(), m_targetView.center.y(), seconds);

  const auto distance = (m_view.center - m_targetView.center) * zoom();
  if (
    std::abs(m_view.logZoom - m_targetView.logZoom) < 0.001
    && std::abs(distance.x()) < 0.5 && std::abs(distance.y()) < 0.5)
  {
    m_animationTimer->stop();
    m_view = m_targetView;
    m_velocity = {};
  }
  update();
}

void PaintCanvas::updateCursor()
{
  if (!m_document)
  {
    unsetCursor();
  }
  else if (m_panPosition)
  {
    setCursor(Qt::ClosedHandCursor);
  }
  else if (m_spacePressed)
  {
    setCursor(Qt::OpenHandCursor);
  }
  else
  {
    setCursor(Qt::CrossCursor);
  }
}

} // namespace tb::ui
