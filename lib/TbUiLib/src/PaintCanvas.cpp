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
#include <QPainterPath>
#include <QStyle>
#include <QTimer>
#include <QWheelEvent>

#include "paint/FreehandStroke.h"
#include "paint/PaintDocument.h"
#include "ui/Spring.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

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

constexpr auto HandleSize = 7;
constexpr auto HandleReach = 7.0;
constexpr auto StemLength = 20.0;

// Handles in the middle of a shorter side would be in the way
constexpr auto MinSideWithHandle = 30.0;

// Leaves space around the image to drag the frame outwards
constexpr auto ResizeMargin = 1.3;

constexpr auto SnapAngle = 15.0;
constexpr auto RightAngleTolerance = 2.0;

QPointF rotate(const QPointF& point, const double degrees)
{
  const auto cos = std::cos(degrees * std::numbers::pi / 180.0);
  const auto sin = std::sin(degrees * std::numbers::pi / 180.0);
  return {point.x() * cos - point.y() * sin, point.x() * sin + point.y() * cos};
}

/** In degrees, clockwise. */
double direction(const QPointF& point)
{
  return std::atan2(point.y(), point.x()) * 180.0 / std::numbers::pi;
}

double normalizeAngle(const double degrees)
{
  const auto remainder = std::fmod(degrees, 360.0);
  const auto result = remainder < 0.0 ? remainder + 360.0 : remainder;
  // Avoids a negative zero, and adding to a tiny negative number can lead to 360
  return result == 0.0 || result >= 360.0 ? 0.0 : result;
}

double snapAngle(const double degrees, const bool coarse)
{
  const auto rightAngle = std::round(degrees / 90.0) * 90.0;
  return normalizeAngle(
    coarse ? std::round(degrees / SnapAngle) * SnapAngle
    : std::abs(degrees - rightAngle) <= RightAngleTolerance ? rightAngle
                                                            : degrees);
}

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

} // namespace

PaintCanvas::PaintCanvas(QWidget* parent)
  : QWidget{parent}
  , m_animationTimer{new QTimer{this}}
{
  setFocusPolicy(Qt::StrongFocus);
  setMouseTracking(true);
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
  m_shownFrame = {};
  m_image = QImage{};
  // It belongs to the old document, so it must not fade out over the new one
  m_faceOutline = {};
  m_faceOutlineFade = {};
  m_resizeDrag = std::nullopt;
  m_resizeFade = {};
  m_resizeLabelFade = {};
  if (m_document)
  {
    documentDidChange(m_document->bounds());
  }
  updateCursor();
  update();
}

void PaintCanvas::setShownFrame(const ShownFrame& shownFrame)
{
  if (shownFrame != m_shownFrame)
  {
    m_shownFrame = shownFrame;
    if (m_document)
    {
      documentDidChange(m_document->bounds());
    }
  }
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

  const auto changed =
    sizeChanged ? m_document->bounds() : shownRect(*m_document, rect, m_shownFrame);
  if (changed.empty())
  {
    return;
  }

  const auto pixels = flatten(*m_document, changed, m_shownFrame);
  const auto rowSize = size_t(changed.width) * 4;
  for (auto y = 0; y < changed.height; ++y)
  {
    std::copy_n(
      pixels.data() + size_t(y) * rowSize,
      rowSize,
      m_image.scanLine(changed.y + y) + size_t(changed.x) * 4);
  }

  if (sizeChanged && resizing() && size == QSize{m_resizeRect.width, m_resizeRect.height})
  {
    // The remaining pixels must not move on the screen
    const auto offset = QPointF(m_resizeRect.x, m_resizeRect.y);
    m_view.center -= offset;
    m_targetView.center -= offset;
    m_resizeRect = m_document->bounds();
    stopResizing();
  }
  else if (sizeChanged)
  {
    stopResizing();
    m_fitted = true;
    setTargetView(fittedView(), false);
  }
  else
  {
    const auto imageRect = QRectF(changed.x, changed.y, changed.width, changed.height);
    if (m_tiles.opacity > 0.0)
    {
      update();
    }
    else
    {
      update(widgetRect(imageRect).toAlignedRect().adjusted(-1, -1, 1, 1));
    }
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

bool PaintCanvas::tiled() const
{
  return m_tiles.visible;
}

void PaintCanvas::setTiled(const bool tiled)
{
  if (tiled != m_tiles.visible)
  {
    // Without the copies, the view must return to the image itself
    moveToNearestTile();
    setFade(m_tiles, tiled);
    setTargetView(m_fitted ? fittedView() : m_targetView, true);
  }
}

void PaintCanvas::setMirrorLines(const bool mirrorX, const bool mirrorY)
{
  setFade(m_mirrorX, mirrorX);
  setFade(m_mirrorY, mirrorY);
}

void PaintCanvas::setFaceOutline(const QPolygonF& outline)
{
  const auto visible = !outline.isEmpty();
  if (visible == m_faceOutlineFade.visible && (!visible || outline == m_faceOutline))
  {
    return;
  }

  if (visible)
  {
    m_faceOutline = outline;
  }
  setFade(m_faceOutlineFade, visible);
  update();
}

QPolygonF PaintCanvas::faceOutline() const
{
  return m_faceOutlineFade.visible ? m_faceOutline : QPolygonF{};
}

void PaintCanvas::setSelection(
  const paint::SelectionShape& shape, std::optional<paint::PaintMask> mask)
{
  if (!shape.empty())
  {
    if (mask && !(m_selectionMask && m_selectionMask->hasSameShape(*mask)))
    {
      m_selectionOutline = mask->outline();
    }
    m_selectionMask = std::move(mask);
    m_selectionShape = shape;
    if (m_handleDrag && m_tiles.visible && !m_image.isNull())
    {
      // Show the copy that is being dragged
      const auto align = [](const double from, const double to, const int size) {
        return from + std::round((to - from) / size) * size;
      };
      m_selectionShape.centerX =
        align(shape.centerX, m_handleDrag->newShape.centerX, m_image.width());
      m_selectionShape.centerY =
        align(shape.centerY, m_handleDrag->newShape.centerY, m_image.height());
      if (m_selectionMask)
      {
        m_selectionMask = m_selectionMask->translated(
          int(std::lround(m_selectionShape.centerX - shape.centerX)),
          int(std::lround(m_selectionShape.centerY - shape.centerY)));
      }
    }
  }
  if (m_selection.visible == shape.empty())
  {
    setFade(m_selection, !shape.empty());
  }
  updateCursor();
  updateBrushPixel();
  update();
}

void PaintCanvas::setSelectionHandlesVisible(const bool visible)
{
  if (visible != m_selectionHandlesVisible)
  {
    m_selectionHandlesVisible = visible;
    updateCursor();
    updateBrushPixel();
    update();
  }
}

void PaintCanvas::setBrushPreview(std::optional<BrushPreview> preview)
{
  if (preview == m_brushPreview)
  {
    return;
  }

  updateBrushArea();
  const auto sizeChanged =
    preview && (!m_brushPreview || preview->size != m_brushPreview->size);
  m_brushPreview = std::move(preview);
  if (sizeChanged)
  {
    m_brushRows = paint::brushRows(m_brushPreview->size);
    m_brushOutline.clear();

    // The parts of the edge between two rows that belong to the first one only
    const auto addEdges = [&](
                            const auto& row, const auto* other, const bool startsBrush) {
      const auto y = startsBrush ? row.y : row.y + 1;
      const auto end = row.x + row.width;
      const auto otherStart = other ? std::clamp(other->x, row.x, end) : end;
      const auto otherEnd = other ? std::clamp(other->x + other->width, row.x, end) : end;
      if (otherStart > row.x)
      {
        m_brushOutline.push_back({{row.x, y}, otherStart - row.x, true, startsBrush});
      }
      if (end > otherEnd)
      {
        m_brushOutline.push_back({{otherEnd, y}, end - otherEnd, true, startsBrush});
      }
    };

    for (size_t i = 0; i < m_brushRows.size(); ++i)
    {
      const auto& row = m_brushRows[i];
      addEdges(row, i > 0 ? &m_brushRows[i - 1] : nullptr, true);
      addEdges(row, i + 1 < m_brushRows.size() ? &m_brushRows[i + 1] : nullptr, false);
      m_brushOutline.push_back({{row.x, row.y}, 1, false, true});
      m_brushOutline.push_back({{row.x + row.width, row.y}, 1, false, false});
    }
  }
  updateBrushPixel();
  updateBrushArea();
}

void PaintCanvas::startResizing(const QSize& maxSize)
{
  if (m_document && !resizing())
  {
    finishStroke();
    // The copies fade out, so the view must return to the image itself
    moveToNearestTile();
    m_maxDocumentSize = maxSize;
    m_resizeRect = m_document->bounds();
    setFade(m_resizeFade, true);
    setTargetView(m_fitted ? fittedView() : m_targetView, true);
    updateCursor();
  }
}

void PaintCanvas::stopResizing()
{
  if (resizing())
  {
    m_resizeDrag = std::nullopt;
    setFade(m_resizeFade, false);
    setFade(m_resizeLabelFade, false);
    setTargetView(m_fitted ? fittedView() : m_targetView, true);
    updateCursor();
  }
}

bool PaintCanvas::resizing() const
{
  return m_resizeFade.visible;
}

const paint::PaintRect& PaintCanvas::resizeRect() const
{
  return m_resizeRect;
}

void PaintCanvas::setResizeRect(const paint::PaintRect& rect)
{
  if (resizing() && rect != m_resizeRect)
  {
    m_resizeRect = rect;
    setTargetView(m_fitted ? fittedView() : m_targetView, true);
  }
}

PaintCanvas::ViewState PaintCanvas::viewState() const
{
  return {m_targetView.logZoom, m_targetView.center, m_fitted};
}

void PaintCanvas::setViewState(const ViewState& state)
{
  m_fitted = state.fitted;
  setTargetView(state.fitted ? fittedView() : View{state.logZoom, state.center}, false);
}

QPoint PaintCanvas::pixelAt(const QPointF& position) const
{
  const auto point = imagePosition(position);
  return {int(std::floor(point.x())), int(std::floor(point.y()))};
}

bool PaintCanvas::strokeActive() const
{
  return m_strokePixel || m_handleDrag;
}

void PaintCanvas::finishStroke()
{
  if (strokeActive())
  {
    m_strokePixel = std::nullopt;
    m_handleDrag = std::nullopt;
    emit strokeFinished();
    updateCursor();
    updateBrushPixel();
    updateBrushArea();
  }
}

void PaintCanvas::cancelStroke()
{
  if (strokeActive())
  {
    m_strokePixel = std::nullopt;
    m_handleDrag = std::nullopt;
    emit strokeCancelled();
    updateCursor();
    updateBrushPixel();
    updateBrushArea();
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

  // All visible pixels, which can lie outside of the image
  const auto pixels =
    QRect{pixelAt(event->rect().topLeft()), pixelAt(event->rect().bottomRight())};
  const auto source = pixels.intersected(m_image.rect());

  if (editingOpacity(m_tiles) > 0.0)
  {
    paintTiles(painter, pixels, editingOpacity(m_tiles));
  }
  if (m_resizeFade.opacity > 0.0)
  {
    paintAddedArea(painter);
  }
  if (!source.isEmpty())
  {
    paintImage(painter, source);
  }
  if (m_mirrorX.opacity > 0.0 || m_mirrorY.opacity > 0.0)
  {
    paintMirrorLines(painter, pixels);
  }
  if (m_faceOutlineFade.opacity > 0.0)
  {
    paintFaceOutline(painter);
  }
  if (m_selection.opacity > 0.0)
  {
    paintSelection(painter);
  }
  if (m_resizeFade.opacity > 0.0)
  {
    paintResizeFrame(painter);
  }
  if (m_brushPixel)
  {
    paintBrush(painter);
  }
}

void PaintCanvas::paintImage(QPainter& painter, const QRect& source) const
{
  static const auto checkerboard = makeCheckerboard();
  const auto target = widgetRect(QRectF{source});
  painter.fillRect(target, checkerboard);

  painter.setRenderHint(QPainter::SmoothPixmapTransform, std::exp2(m_view.logZoom) < 1.0);
  painter.drawImage(target, m_image, QRectF{source});
  paintGrid(painter, source, 1.0);
}

/** Paints the copies around the image. */
void PaintCanvas::paintTiles(
  QPainter& painter, const QRect& pixels, const double opacity) const
{
  static const auto checkerboard = makeCheckerboard();
  const auto zoom = std::exp2(m_view.logZoom);
  const auto target = widgetRect(QRectF{pixels});

  painter.save();
  painter.setOpacity(std::clamp(opacity, 0.0, 1.0));
  painter.fillRect(target, checkerboard);

  // One brush is much faster than many copies if the image is small
  auto brush = QBrush{m_image};
  brush.setTransform(
    QTransform::fromTranslate(origin().x(), origin().y()).scale(zoom, zoom));
  painter.setRenderHint(QPainter::SmoothPixmapTransform, zoom < 1.0);
  painter.fillRect(target, brush);
  paintGrid(painter, pixels, painter.opacity());
  painter.restore();
}

void PaintCanvas::paintGrid(
  QPainter& painter, const QRect& pixels, const double opacity) const
{
  const auto zoom = std::exp2(m_view.logZoom);
  if (zoom < MinGridZoom)
  {
    return;
  }

  const auto target = widgetRect(QRectF{pixels});
  painter.setOpacity(opacity);
  painter.setPen(QPen{QColor{128, 128, 128, 96}, 0});
  for (auto x = pixels.left(); x <= pixels.right() + 1; ++x)
  {
    const auto position = origin().x() + x * zoom;
    painter.drawLine(QPointF{position, target.top()}, QPointF{position, target.bottom()});
  }
  for (auto y = pixels.top(); y <= pixels.bottom() + 1; ++y)
  {
    const auto position = origin().y() + y * zoom;
    painter.drawLine(QPointF{target.left(), position}, QPointF{target.right(), position});
  }
}

void PaintCanvas::paintFaceOutline(QPainter& painter) const
{
  auto outline = QPolygonF{};
  for (const auto& point : m_faceOutline)
  {
    outline << origin() + point * std::exp2(m_view.logZoom);
  }

  // Dark and light, so that it can be seen on any texture, and solid, because the
  // selection is dashed
  painter.save();
  painter.setOpacity(std::clamp(m_faceOutlineFade.opacity, 0.0, 1.0));
  painter.setRenderHint(QPainter::Antialiasing);
  painter.setBrush(Qt::NoBrush);
  painter.setPen(
    QPen{QColor{0, 0, 0, 180}, 4.0, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin});
  painter.drawPolygon(outline);
  painter.setPen(QPen{Qt::white, 2.0, Qt::SolidLine, Qt::FlatCap, Qt::RoundJoin});
  painter.drawPolygon(outline);
  painter.restore();
}

void PaintCanvas::paintSelection(QPainter& painter) const
{
  painter.setOpacity(editingOpacity(m_selection));
  painter.setBrush(Qt::NoBrush);

  const auto copies = m_tiles.visible ? 1 : 0;
  for (auto y = -copies; y <= copies; ++y)
  {
    for (auto x = -copies; x <= copies; ++x)
    {
      paintSelectionFrame(painter, {x * m_image.width(), y * m_image.height()});
    }
  }

  if (!m_selectionHandlesVisible)
  {
    return;
  }

  painter.setRenderHint(QPainter::Antialiasing);
  for (const auto& handle : selectionHandles())
  {
    const auto position = handlePosition(handle);
    // Lines are sharp in the middle of a pixel
    const auto center =
      QPointF{std::floor(position.x()) + 0.5, std::floor(position.y()) + 0.5};
    if (handle.rotates)
    {
      const auto edge = selectionPoint(0.0, handle.y > 0 ? 0.5 : -0.5);
      painter.setPen(QPen{QColor{0, 0, 0, 160}, 3.0});
      painter.drawLine(edge, center);
      painter.setPen(QPen{Qt::white, 1.0});
      painter.drawLine(edge, center);
    }

    painter.setPen(QPen{Qt::black, 1.0});
    painter.setBrush(Qt::white);
    if (handle.rotates)
    {
      painter.drawEllipse(center, 4.0, 4.0);
    }
    else
    {
      const auto offset = (HandleSize - 1) / 2.0;
      painter.drawRect(
        QRectF{center - QPointF{offset, offset}, QSizeF(HandleSize - 1, HandleSize - 1)});
    }
  }
  painter.setRenderHint(QPainter::Antialiasing, false);
}

void PaintCanvas::paintSelectionFrame(QPainter& painter, const QPoint& imageOffset) const
{
  // Dark and light, so that the frame can be seen on any texture
  const auto light = QPen{Qt::white, 0};
  auto dark = QPen{Qt::black, 0, Qt::CustomDashLine};
  dark.setDashPattern({4.0, 4.0});

  if (!m_selectionMask)
  {
    const auto frame = selectionFrame(imageOffset);
    painter.setRenderHint(QPainter::Antialiasing, m_selectionShape.angle != 0.0);
    painter.setPen(light);
    painter.drawPolygon(frame);
    painter.setPen(dark);
    painter.drawPolygon(frame);
    return;
  }

  const auto zoom = std::exp2(m_view.logZoom);
  const auto& bounds = m_selectionMask->bounds();
  auto lines = std::vector<QLineF>{};
  for (const auto& edge : m_selectionOutline)
  {
    const auto start =
      QPointF{imageOffset + QPoint{bounds.x + edge.x, bounds.y + edge.y}};
    const auto length =
      edge.horizontal ? QPointF(edge.length, 0) : QPointF(0, edge.length);
    lines.emplace_back(origin() + start * zoom, origin() + (start + length) * zoom);
  }
  painter.setRenderHint(QPainter::Antialiasing, false);
  painter.setPen(light);
  painter.drawLines(lines.data(), int(lines.size()));
  painter.setPen(dark);
  painter.drawLines(lines.data(), int(lines.size()));
}

/** What only matters while drawing gives way to the frame. */
double PaintCanvas::editingOpacity(const Fade& fade) const
{
  return std::clamp(fade.opacity, 0.0, 1.0)
         * (1.0 - std::clamp(m_resizeFade.opacity, 0.0, 1.0));
}

/** Paints the transparent pixels that the document would get. */
void PaintCanvas::paintAddedArea(QPainter& painter) const
{
  static const auto checkerboard = makeCheckerboard();
  const auto pixels =
    QRect{m_resizeRect.x, m_resizeRect.y, m_resizeRect.width, m_resizeRect.height};
  const auto visible = QRect{pixelAt(rect().topLeft()), pixelAt(rect().bottomRight())};
  const auto area = pixels.intersected(visible);
  if (!area.isEmpty())
  {
    painter.save();
    painter.setOpacity(std::clamp(m_resizeFade.opacity, 0.0, 1.0));
    painter.fillRect(widgetRect(QRectF{area}), checkerboard);
    paintGrid(painter, area, painter.opacity());
    painter.restore();
  }
}

void PaintCanvas::paintResizeFrame(QPainter& painter) const
{
  const auto frame = widgetRect(
    QRectF(m_resizeRect.x, m_resizeRect.y, m_resizeRect.width, m_resizeRect.height));

  painter.save();
  painter.setOpacity(std::clamp(m_resizeFade.opacity, 0.0, 1.0));

  // The part that will be cut off
  auto outside = QPainterPath{};
  outside.addRect(widgetRect(QRectF{m_image.rect()}));
  auto inside = QPainterPath{};
  inside.addRect(frame);
  auto shade = palette().color(QPalette::Base);
  shade.setAlpha(200);
  painter.fillPath(outside.subtracted(inside), shade);

  // Dark and light, so that the frame can be seen on any texture. It goes around the
  // pixels.
  const auto line = frame.adjusted(-0.5, -0.5, 0.5, 0.5);
  painter.setBrush(Qt::NoBrush);
  painter.setPen(
    QPen{QColor{0, 0, 0, 160}, 3.0, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin});
  painter.drawRect(line);
  painter.setPen(QPen{Qt::white, 1.0, Qt::SolidLine, Qt::FlatCap, Qt::MiterJoin});
  painter.drawRect(line);

  painter.setRenderHint(QPainter::Antialiasing);
  painter.setPen(QPen{Qt::black, 1.0});
  painter.setBrush(Qt::white);
  for (auto y = -1; y <= 1; ++y)
  {
    for (auto x = -1; x <= 1; ++x)
    {
      const auto side = x == 0 ? frame.width() : frame.height();
      const auto isCorner = x != 0 && y != 0;
      if (isCorner || ((x != 0 || y != 0) && side >= MinSideWithHandle))
      {
        const auto position = QPointF{
          line.center().x() + x * line.width() / 2.0,
          line.center().y() + y * line.height() / 2.0};
        // Lines are sharp in the middle of a pixel
        const auto center =
          QPointF{std::floor(position.x()) + 0.5, std::floor(position.y()) + 0.5};
        const auto offset = (HandleSize - 1) / 2.0;
        painter.drawRect(
          QRectF{
            center - QPointF{offset, offset}, QSizeF(HandleSize - 1, HandleSize - 1)});
      }
    }
  }

  if (m_resizeLabelFade.opacity > 0.0)
  {
    paintResizeLabel(painter, frame);
  }
  painter.restore();
}

/** Shows the size below the frame, so that the user can look there while dragging. */
void PaintCanvas::paintResizeLabel(QPainter& painter, const QRectF& frame) const
{
  constexpr auto Distance = 10.0;
  const auto text = tr("%1 \u00d7 %2").arg(m_resizeRect.width).arg(m_resizeRect.height);
  const auto textSize = painter.fontMetrics().size(Qt::TextSingleLine, text);
  auto label = QRectF{QPointF{}, QSizeF(textSize.width() + 16, textSize.height() + 6)};
  label.moveCenter(frame.center());
  label.moveTop(frame.bottom() + Distance);
  label.moveLeft(
    std::clamp(label.left(), 4.0, std::max(4.0, width() - label.width() - 4)));
  label.moveTop(
    std::clamp(label.top(), 4.0, std::max(4.0, height() - label.height() - 4)));

  painter.setOpacity(painter.opacity() * std::clamp(m_resizeLabelFade.opacity, 0.0, 1.0));
  painter.setPen(Qt::NoPen);
  painter.setBrush(QColor{0, 0, 0, 200});
  painter.drawRoundedRect(label, 6.0, 6.0);
  painter.setPen(Qt::white);
  painter.drawText(label, Qt::AlignCenter, text);
}

void PaintCanvas::paintBrush(QPainter& painter) const
{
  painter.setOpacity(1.0);
  if (!strokeActive() && m_brushPreview->color.alpha() > 0)
  {
    const auto fill = [&](const int x, const int y, const int width) {
      painter.fillRect(
        widgetRect(QRectF(m_brushPixel->x() + x, m_brushPixel->y() + y, width, 1)),
        m_brushPreview->color);
    };
    for (const auto& row : m_brushRows)
    {
      if (!m_selection.visible)
      {
        fill(row.x, row.y, row.width);
        continue;
      }

      // Only what would really be drawn
      auto start = row.x;
      for (auto x = row.x; x <= row.x + row.width; ++x)
      {
        if (
          x == row.x + row.width || !selectionContains(*m_brushPixel + QPoint{x, row.y}))
        {
          if (x > start)
          {
            fill(start, row.y, x - start);
          }
          start = x + 1;
        }
      }
    }
  }

  // Dark around the brush and light within it, so that it can be seen on any texture
  const auto zoom = std::exp2(m_view.logZoom);
  const auto drawEdges = [&](const bool outside) {
    for (const auto& edge : m_brushOutline)
    {
      const auto start =
        widgetRect(QRectF{*m_brushPixel + edge.start, QSizeF{}}).topLeft();
      const auto x = std::round(start.x());
      const auto y = std::round(start.y());
      const auto length = std::max(1.0, std::round(edge.length * zoom));
      const auto across = edge.startsBrush == outside ? -1.0 : 0.0;
      const auto extra = outside ? 1.0 : 0.0;
      const auto rect = edge.horizontal
                          ? QRectF{x - extra, y + across, length + 2.0 * extra, 1.0}
                          : QRectF{x + across, y - extra, 1.0, length + 2.0 * extra};
      painter.fillRect(rect, outside ? QColor{0, 0, 0, 200} : QColor{255, 255, 255, 220});
    }
  };
  drawEdges(true);
  drawEdges(false);
}

void PaintCanvas::paintMirrorLines(QPainter& painter, const QRect& pixels) const
{
  const auto target = widgetRect(QRectF{pixels});
  const auto image = widgetRect(QRectF{m_image.rect()});

  // Dark and light, so that the lines can be seen on any texture
  const auto drawLine = [&](const QPointF& start, const QPointF& end) {
    painter.setPen(QPen{QColor{0, 0, 0, 160}, 3.0, Qt::SolidLine, Qt::FlatCap});
    painter.drawLine(start, end);
    painter.setPen(QPen{QColor{255, 255, 255, 220}, 1.0, Qt::SolidLine, Qt::FlatCap});
    painter.drawLine(start, end);
  };

  painter.setOpacity(editingOpacity(m_mirrorX));
  if (m_mirrorX.opacity > 0.0)
  {
    const auto x = image.center().x();
    drawLine(
      {x, std::max(image.top(), target.top())},
      {x, std::min(image.bottom(), target.bottom())});
  }
  painter.setOpacity(editingOpacity(m_mirrorY));
  if (m_mirrorY.opacity > 0.0)
  {
    const auto y = image.center().y();
    drawLine(
      {std::max(image.left(), target.left()), y},
      {std::min(image.right(), target.right()), y});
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
  finishResizeDrag();
  m_pointer = std::nullopt;
  updateBrushPixel();
  QWidget::hideEvent(event);
}

void PaintCanvas::leaveEvent(QEvent* event)
{
  m_pointer = std::nullopt;
  updateBrushPixel();
  QWidget::leaveEvent(event);
}

void PaintCanvas::focusOutEvent(QFocusEvent* event)
{
  // The key release goes to the widget that has the focus now
  m_spacePressed = false;
  updateCursor();
  updateBrushPixel();
  QWidget::focusOutEvent(event);
}

void PaintCanvas::keyPressEvent(QKeyEvent* event)
{
  switch (event->key())
  {
  case Qt::Key_Escape:
    if (strokeActive())
    {
      cancelStroke();
    }
    else if (m_resizeDrag)
    {
      changeResizeRect(m_resizeDrag->rect);
      finishResizeDrag();
    }
    else
    {
      QWidget::keyPressEvent(event);
    }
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
    updateBrushPixel();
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
    updateBrushPixel();
  }
  else
  {
    QWidget::keyReleaseEvent(event);
  }
}

void PaintCanvas::mousePressEvent(QMouseEvent* event)
{
  m_pointer = event->position();
  if (!m_document || strokeActive() || m_resizeDrag || m_panPosition)
  {
    return;
  }

  if (
    event->button() == Qt::MiddleButton
    || (event->button() == Qt::LeftButton && m_spacePressed))
  {
    m_panPosition = event->position();
    updateCursor();
    updateBrushPixel();
  }
  else if (event->button() == Qt::LeftButton && resizing())
  {
    if (const auto handle = resizeHandleAt(event->position()))
    {
      m_resizeDrag = ResizeDrag{*handle, m_resizeRect, imagePosition(event->position())};
      setFade(m_resizeLabelFade, !handle->moves());
      updateCursor();
    }
  }
  else if (event->button() == Qt::LeftButton)
  {
    if (const auto handle = handleAt(event->position()))
    {
      m_handleDrag = HandleDrag{
        *handle, m_selectionShape, m_selectionShape, imagePosition(event->position())};
      updateCursor();
      emit reshapeStarted();
    }
    else
    {
      m_strokePixel = pixelAt(event->position());
      emit strokeStarted(*m_strokePixel);
    }
    updateBrushPixel();
    updateBrushArea();
  }
}

void PaintCanvas::mouseMoveEvent(QMouseEvent* event)
{
  m_pointer = event->position();
  if (m_panPosition)
  {
    pan(event->position() - *m_panPosition);
    m_panPosition = event->position();
  }
  else if (m_resizeDrag)
  {
    dragResizeFrame(event->position(), event->modifiers());
  }
  else if (m_handleDrag)
  {
    dragHandle(event->position(), event->modifiers());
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
  else
  {
    updateCursor();
  }
  updateBrushPixel();
}

void PaintCanvas::mouseReleaseEvent(QMouseEvent* event)
{
  if (m_panPosition && !(event->buttons() & (Qt::LeftButton | Qt::MiddleButton)))
  {
    m_panPosition = std::nullopt;
    updateCursor();
    updateBrushPixel();
  }
  else if (event->button() == Qt::LeftButton)
  {
    finishResizeDrag();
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

  // Tiles need half a copy on each side to show how they fit together
  const auto count = resizing() ? ResizeMargin : m_tiles.visible ? 2.0 : 1.0;
  const auto content = contentRect();
  const auto zoom = std::min(
    double(width() - 2 * FitMargin) / (content.width() * count),
    double(height() - 2 * FitMargin) / (content.height() * count));

  // The highest level that fits, or the lowest level if none does
  const auto it = std::ranges::upper_bound(ZoomLevels, zoom);
  const auto level = it == ZoomLevels.begin() ? ZoomLevels.front() : *std::prev(it);
  return {std::log2(level), content.center()};
}

/** The image and the area that it will have, in pixels of the image. */
QRectF PaintCanvas::contentRect() const
{
  const auto image = QRectF{m_image.rect()};
  return resizing()
           ? image.united(QRectF(
               m_resizeRect.x, m_resizeRect.y, m_resizeRect.width, m_resizeRect.height))
           : image;
}

/** Keeps a part of the image in view. Tiles go on forever. */
QPointF PaintCanvas::clampCenter(const QPointF& center) const
{
  if (m_tiles.visible && !resizing())
  {
    return center;
  }

  const auto content = contentRect();
  return {
    std::clamp(center.x(), content.left(), content.right()),
    std::clamp(center.y(), content.top(), content.bottom())};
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
    if (!strokeActive())
    {
      // The pixels of a stroke must stay comparable
      moveToNearestTile();
    }
    updateBrushPixel();
    update();
  }
}

/** Moves the view by whole tiles, which cannot be seen, to the image itself. */
void PaintCanvas::moveToNearestTile()
{
  if (m_tiles.visible && !resizing() && !m_image.isNull())
  {
    const auto offset = QPointF{
      std::floor(m_targetView.center.x() / m_image.width()) * m_image.width(),
      std::floor(m_targetView.center.y() / m_image.height()) * m_image.height()};
    m_targetView.center -= offset;
    m_view.center -= offset;
  }
}

void PaintCanvas::setFade(Fade& fade, const bool visible)
{
  fade.visible = visible;
  if (animationsEnabled() && isVisible())
  {
    startAnimation();
  }
  else
  {
    fade.opacity = visible ? 1.0 : 0.0;
    fade.velocity = 0.0;
    update();
  }
}

bool PaintCanvas::animationsEnabled() const
{
  return style()->styleHint(QStyle::SH_Widget_Animation_Duration, nullptr, this) > 0;
}

void PaintCanvas::startAnimation()
{
  if (!m_animationTimer->isActive())
  {
    m_animationClock.start();
    m_animationTimer->start();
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

  if (animate && animationsEnabled() && isVisible())
  {
    startAnimation();
  }
  else
  {
    // The timer stops by itself, because something can still be fading
    m_view = m_targetView;
    m_velocity = {};
  }

  if (zoom() != zoomBefore)
  {
    emit zoomChanged(zoom());
  }
  updateBrushPixel();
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

  auto fading = false;
  for (auto* fade :
       {&m_tiles,
        &m_mirrorX,
        &m_mirrorY,
        &m_selection,
        &m_faceOutlineFade,
        &m_resizeFade,
        &m_resizeLabelFade})
  {
    const auto target = fade->visible ? 1.0 : 0.0;
    moveOnSpring(fade->opacity, fade->velocity, target, seconds);
    if (std::abs(fade->opacity - target) < 0.01)
    {
      fade->opacity = target;
      fade->velocity = 0.0;
    }
    else
    {
      fading = true;
    }
  }

  const auto distance = (m_view.center - m_targetView.center) * zoom();
  if (
    !fading && std::abs(m_view.logZoom - m_targetView.logZoom) < 0.001
    && std::abs(distance.x()) < 0.5 && std::abs(distance.y()) < 0.5)
  {
    m_animationTimer->stop();
    m_view = m_targetView;
    m_velocity = {};
  }
  updateBrushPixel();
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
  else if (resizing())
  {
    const auto position = m_pointer.value_or(QPointF{mapFromGlobal(QCursor::pos())});
    const auto handle =
      m_resizeDrag ? std::optional{m_resizeDrag->handle} : resizeHandleAt(position);
    setCursor(
      !handle                    ? Qt::ArrowCursor
      : handle->moves()          ? Qt::SizeAllCursor
      : handle->y == 0           ? Qt::SizeHorCursor
      : handle->x == 0           ? Qt::SizeVerCursor
      : (handle->x == handle->y) ? Qt::SizeFDiagCursor
                                 : Qt::SizeBDiagCursor);
  }
  else
  {
    const auto position = m_pointer.value_or(QPointF{mapFromGlobal(QCursor::pos())});
    const auto handle =
      m_handleDrag ? std::optional{m_handleDrag->handle} : handleAt(position);
    setCursor(
      handle ? handleCursor(*handle)
      : m_selection.visible && m_selectionHandlesVisible
          && selectionContains(pixelAt(position))
        ? Qt::SizeAllCursor
        : Qt::CrossCursor);
  }
}

/** The position in the image, in which a pixel has the size 1. */
QPointF PaintCanvas::imagePosition(const QPointF& position) const
{
  return (position - origin()) / std::exp2(m_view.logZoom);
}

/** The widget position of a point of the selection, whose sides are at -0.5 and 0.5. */
QPointF PaintCanvas::selectionPoint(const double x, const double y) const
{
  const auto& shape = m_selectionShape;
  const auto offset = rotate({x * shape.width, y * shape.height}, shape.angle);
  const auto center = QPointF{shape.centerX, shape.centerY};
  return origin() + (center + offset) * std::exp2(m_view.logZoom);
}

QPolygonF PaintCanvas::selectionFrame(const QPointF& imageOffset) const
{
  const auto offset = imageOffset * std::exp2(m_view.logZoom);
  if (m_selectionShape.angle == 0.0)
  {
    // The line goes around the pixels
    const auto frame = QRectF{selectionPoint(-0.5, -0.5), selectionPoint(0.5, 0.5)}
                         .translated(offset)
                         .adjusted(-1, -1, 0, 0);
    return {frame.topLeft(), frame.topRight(), frame.bottomRight(), frame.bottomLeft()};
  }
  return QPolygonF{
    selectionPoint(-0.5, -0.5),
    selectionPoint(0.5, -0.5),
    selectionPoint(0.5, 0.5),
    selectionPoint(-0.5, 0.5)}
    .translated(offset);
}

std::vector<PaintCanvas::Handle> PaintCanvas::selectionHandles() const
{
  const auto zoom = std::exp2(m_view.logZoom);
  auto result = std::vector<Handle>{};

  if (m_handleDrag && m_handleDrag->handle.rotates)
  {
    // It must not change sides while it's dragged
    result.push_back(m_handleDrag->handle);
  }
  else
  {
    // Above the selection, below it, or else within it
    const auto visibleRect = QRectF{rect()}.adjusted(6.0, 6.0, -6.0, -6.0);
    const auto above = Handle{0, -1, true};
    const auto below = Handle{0, 1, true};
    result.push_back(
      visibleRect.contains(handlePosition(above))   ? above
      : visibleRect.contains(handlePosition(below)) ? below
                                                    : Handle{0, 0, true});
  }

  for (auto y = -1; y <= 1; ++y)
  {
    for (auto x = -1; x <= 1; ++x)
    {
      const auto isCorner = x != 0 && y != 0;
      const auto side = x == 0 ? m_selectionShape.width : m_selectionShape.height;
      if (isCorner || ((x != 0 || y != 0) && side * zoom >= MinSideWithHandle))
      {
        result.push_back({x, y, false});
      }
    }
  }
  return result;
}

QPointF PaintCanvas::handlePosition(const Handle& handle) const
{
  if (handle.rotates)
  {
    const auto stem = handle.y < 0 ? -StemLength : StemLength;
    return selectionPoint(0.0, handle.y > 0 ? 0.5 : -0.5)
           + rotate({0.0, stem}, m_selectionShape.angle);
  }
  return selectionPoint(handle.x / 2.0, handle.y / 2.0);
}

std::optional<PaintCanvas::Handle> PaintCanvas::handleAt(const QPointF& position) const
{
  if (!m_selection.visible || !m_selectionHandlesVisible || m_image.isNull())
  {
    return std::nullopt;
  }

  // A small selection must still be possible to move
  const auto side =
    std::min(m_selectionShape.width, m_selectionShape.height) * std::exp2(m_view.logZoom);
  const auto pixel = pixelAt(position);
  if (side < MinSideWithHandle && m_selectionShape.contains(pixel.x(), pixel.y()))
  {
    return std::nullopt;
  }

  auto result = std::optional<Handle>{};
  auto closest = HandleReach;
  for (const auto& handle : selectionHandles())
  {
    const auto offset = position - handlePosition(handle);
    const auto distance = std::hypot(offset.x(), offset.y());
    if (distance <= closest)
    {
      closest = distance;
      result = handle;
    }
  }
  return result;
}

Qt::CursorShape PaintCanvas::handleCursor(const Handle& handle) const
{
  if (handle.rotates)
  {
    return m_handleDrag ? Qt::ClosedHandCursor : Qt::PointingHandCursor;
  }

  // Opposite directions have the same cursor
  const auto angle = direction(QPointF(handle.x, handle.y)) + m_selectionShape.angle;
  switch (int(std::lround(normalizeAngle(angle) / 45.0)) % 4)
  {
  case 0:
    return Qt::SizeHorCursor;
  case 1:
    return Qt::SizeFDiagCursor;
  case 2:
    return Qt::SizeVerCursor;
  default:
    return Qt::SizeBDiagCursor;
  }
}

bool PaintCanvas::selectionContains(const QPoint& pixel) const
{
  const auto contains = [&](const int x, const int y) {
    return m_selectionMask ? m_selectionMask->contains(x, y)
                           : m_selectionShape.contains(x, y);
  };
  if (!m_tiles.visible || m_image.isNull())
  {
    return contains(pixel.x(), pixel.y());
  }

  // A large selection can cover several copies of the pixel
  const auto bounds = m_selectionShape.bounds();
  const auto startX =
    bounds.x + paint::wrapPosition(pixel.x() - bounds.x, m_image.width());
  const auto startY =
    bounds.y + paint::wrapPosition(pixel.y() - bounds.y, m_image.height());
  for (auto y = startY; y < bounds.y + bounds.height; y += m_image.height())
  {
    for (auto x = startX; x < bounds.x + bounds.width; x += m_image.width())
    {
      if (contains(x, y))
      {
        return true;
      }
    }
  }
  return false;
}

void PaintCanvas::dragHandle(
  const QPointF& position, const Qt::KeyboardModifiers modifiers)
{
  const auto& [handle, oldShape, lastShape, start] = *m_handleDrag;
  const auto shiftPressed = bool(modifiers & Qt::ShiftModifier);
  const auto center = QPointF{oldShape.centerX, oldShape.centerY};
  const auto end = imagePosition(position);

  auto shape = oldShape;
  if (handle.rotates)
  {
    shape.angle = snapAngle(
      oldShape.angle + direction(end - center) - direction(start - center), shiftPressed);
  }
  else
  {
    const auto offset = rotate(end - start, -oldShape.angle);
    auto width = oldShape.width + handle.x * offset.x();
    auto height = oldShape.height + handle.y * offset.y();
    if (shiftPressed && handle.x != 0 && handle.y != 0)
    {
      const auto maxFactor = double(paint::SelectionShape::MaxSize)
                             / std::max(oldShape.width, oldShape.height);
      const auto factor = std::clamp(
        std::max(width / oldShape.width, height / oldShape.height), 0.0, maxFactor);
      width = oldShape.width * factor;
      height = oldShape.height * factor;
    }

    const auto toSize = [](const double size) {
      return int(
        std::lround(std::clamp(size, 1.0, double(paint::SelectionShape::MaxSize))));
    };
    shape.width = toSize(width);
    shape.height = toSize(height);

    // The opposite side stays where it is
    const auto centerOffset = rotate(
      {handle.x * (shape.width - oldShape.width) / 2.0,
       handle.y * (shape.height - oldShape.height) / 2.0},
      oldShape.angle);
    shape.centerX += centerOffset.x();
    shape.centerY += centerOffset.y();
  }

  if (shape != lastShape)
  {
    m_handleDrag->newShape = shape;
    emit reshaped(shape);
  }
}

std::optional<FrameHandle> PaintCanvas::resizeHandleAt(const QPointF& position) const
{
  return frameHandleAt(
    widgetRect(
      QRectF(m_resizeRect.x, m_resizeRect.y, m_resizeRect.width, m_resizeRect.height)),
    position,
    HandleReach);
}

void PaintCanvas::changeResizeRect(const paint::PaintRect& rect)
{
  if (rect != m_resizeRect)
  {
    // The view stays where it is until the end of the drag
    m_resizeRect = rect;
    update();
    emit resizeRectChanged(rect);
  }
}

void PaintCanvas::dragResizeFrame(
  const QPointF& position, const Qt::KeyboardModifiers modifiers)
{
  const auto offset = imagePosition(position) - m_resizeDrag->start;
  changeResizeRect(dragFrame(
    m_resizeDrag->rect,
    m_resizeDrag->handle,
    offset.toPoint(),
    bool(modifiers & Qt::ShiftModifier),
    m_image.size(),
    m_maxDocumentSize));
}

/** Keeps the frame where it was dragged. */
void PaintCanvas::finishResizeDrag()
{
  if (m_resizeDrag)
  {
    m_resizeDrag = std::nullopt;
    setFade(m_resizeLabelFade, false);
    if (m_fitted)
    {
      setTargetView(fittedView(), true);
    }
    updateCursor();
  }
}

/** Moves the preview of the brush to the pointer, or hides it. */
void PaintCanvas::updateBrushPixel()
{
  const auto isVisible = m_brushPreview && m_pointer && m_document && !m_panPosition
                         && !m_spacePressed && !m_handleDrag && !resizing()
                         && (m_strokePixel || !handleAt(*m_pointer));
  const auto pixel = isVisible ? std::optional{pixelAt(*m_pointer)} : std::nullopt;
  if (pixel != m_brushPixel)
  {
    updateBrushArea();
    m_brushPixel = pixel;
    updateBrushArea();
  }
}

void PaintCanvas::updateBrushArea()
{
  if (m_brushPixel && m_brushPreview)
  {
    const auto size = m_brushPreview->size;
    const auto offset = QPoint{size / 2, size / 2};
    update(widgetRect(QRectF{*m_brushPixel - offset, QSizeF(size, size)})
             .toAlignedRect()
             .adjusted(-2, -2, 2, 2));
  }
}

} // namespace tb::ui
