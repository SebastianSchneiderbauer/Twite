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

#include "ui/PaintLayerList.h"

#include <QApplication>
#include <QContextMenuEvent>
#include <QGraphicsOpacityEffect>
#include <QHBoxLayout>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPixmap>
#include <QSignalBlocker>
#include <QStyle>
#include <QTimer>
#include <QToolButton>

#include "paint/PaintDocument.h"
#include "paint/PaintImage.h"
#include "ui/BitmapButton.h"
#include "ui/ElidedLabel.h"
#include "ui/Spring.h"
#include "ui/ViewConstants.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace tb::ui
{
namespace
{

constexpr auto ThumbnailSize = 22;
constexpr auto ShakeSeconds = 0.4;
constexpr auto HighlightAlpha = 48;

/** The image on a checkerboard, scaled without smoothing like in the canvas. */
QPixmap makeThumbnail(const paint::PaintImage& image, const double pixelRatio)
{
  const auto maxSize = ThumbnailSize * pixelRatio;
  const auto scale = maxSize / double(std::max(image.width(), image.height()));
  const auto width = std::max(1, int(image.width() * scale));
  const auto height = std::max(1, int(image.height() * scale));
  const auto cellSize = std::max(1, int(4 * pixelRatio));

  auto result = QImage{width, height, QImage::Format_RGB32};
  for (auto y = 0; y < height; ++y)
  {
    for (auto x = 0; x < width; ++x)
    {
      const auto color =
        image.pixel(x * image.width() / width, y * image.height() / height);
      const auto background = (x / cellSize + y / cellSize) % 2 == 0 ? 153 : 102;
      const auto blend = [&](const int channel, const int alpha) {
        return (channel * alpha + background * (255 - alpha)) / 255;
      };
      const auto alpha = int(color.get<ColorChannel::a>());
      result.setPixel(
        x,
        y,
        qRgb(
          blend(color.get<ColorChannel::r>(), alpha),
          blend(color.get<ColorChannel::g>(), alpha),
          blend(color.get<ColorChannel::b>(), alpha)));
    }
  }

  auto pixmap = QPixmap::fromImage(result);
  pixmap.setDevicePixelRatio(pixelRatio);
  return pixmap;
}

bool hasReachedTarget(
  const double value, const double velocity, const double target, const double tolerance)
{
  return std::abs(value - target) < tolerance && std::abs(velocity) < tolerance * 20.0;
}

} // namespace

PaintLayerList::PaintLayerList(QWidget* parent)
  : QWidget{parent}
  , m_animationTimer{new QTimer{this}}
{
  // Clicking must not take the focus from the canvas, but the keyboard can reach the list
  setFocusPolicy(Qt::TabFocus);
  setAccessibleName(tr("Layers"));

  m_animationTimer->setInterval(8);
  m_animationTimer->setTimerType(Qt::PreciseTimer);
  connect(m_animationTimer, &QTimer::timeout, this, &PaintLayerList::animate);
}

PaintLayerList::~PaintLayerList() = default;

void PaintLayerList::setDocument(
  const paint::PaintDocument* document, const size_t activeLayer)
{
  const auto animate =
    document && document == m_document && isVisible() && animationsEnabled();
  m_document = document;
  m_activeLayer = activeLayer;

  const auto oldCount =
    std::ranges::count_if(m_rows, [](const auto& row) { return !row->leaving; });
  auto structureChanged = size_t(oldCount) != layerCount();

  for (auto& row : m_rows)
  {
    row->leaving = true;
  }
  for (size_t i = 0; i < layerCount(); ++i)
  {
    const auto& image = m_document->layers()[i].image();
    const auto it =
      std::ranges::find_if(m_rows, [&](const auto& row) { return row->image == &image; });

    // A row that is still leaving turns around if its layer is back
    auto* row = it != m_rows.end() ? it->get() : nullptr;
    structureChanged = structureChanged || !row || row->index != i;
    if (!row)
    {
      row = m_rows.emplace_back(createRow()).get();
      row->image = &image;
      row->index = i;
      row->y = targetY(*row) + RowHeight / 2.0;
      row->opacity = 0.0;
    }
    row->index = i;
    row->leaving = false;
    updateRow(*row);
  }

  if (structureChanged)
  {
    endDrag();
    finishRenaming(false);
    setFixedHeight(int(layerCount()) * RowHeight);
  }

  for (auto& row : m_rows)
  {
    row->widget->setEnabled(!row->leaving);
  }

  if (animate)
  {
    placeRows();
    startAnimation();
  }
  else
  {
    finishAnimation();
  }
}

int PaintLayerList::rowCenter(const size_t layer) const
{
  return int(layerCount() - layer) * RowHeight - RowHeight / 2;
}

bool PaintLayerList::canMergeDown(const size_t layer) const
{
  return layer > 0 && layer < layerCount() && m_document->layers()[layer].visible()
         && m_document->layers()[layer - 1].visible();
}

void PaintLayerList::startRenaming(const size_t layer)
{
  finishRenaming(true);

  if (auto* row = rowOf(layer))
  {
    m_renamedLayer = layer;
    m_nameEdit = new QLineEdit{row->nameLabel->text()};
    m_nameEdit->setObjectName("PaintLayerList_NameEdit");
    m_nameEdit->installEventFilter(this);
    row->nameLabel->hide();
    row->widget->layout()->replaceWidget(row->nameLabel, m_nameEdit);
    connect(
      m_nameEdit, &QLineEdit::editingFinished, this, [&]() { finishRenaming(true); });
    m_nameEdit->show();
    m_nameEdit->selectAll();
    m_nameEdit->setFocus();
  }
}

void PaintLayerList::shake(const size_t layer)
{
  if (isVisible() && animationsEnabled())
  {
    m_shakenLayer = layer;
    m_shakeClock.start();
    startAnimation();
  }
}

bool PaintLayerList::event(QEvent* event)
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

bool PaintLayerList::eventFilter(QObject* object, QEvent* event)
{
  if (object == m_nameEdit && event->type() == QEvent::KeyPress)
  {
    const auto key = static_cast<QKeyEvent*>(event)->key();
    if (key == Qt::Key_Escape || key == Qt::Key_Return || key == Qt::Key_Enter)
    {
      finishRenaming(key != Qt::Key_Escape);
      emit finished();
      return true;
    }
  }
  return QWidget::eventFilter(object, event);
}

void PaintLayerList::paintEvent(QPaintEvent*)
{
  if (layerCount() == 0)
  {
    return;
  }

  auto color = palette().color(hasFocus() ? QPalette::Highlight : QPalette::WindowText);
  color.setAlpha(hasFocus() ? 2 * HighlightAlpha : HighlightAlpha);

  auto painter = QPainter{this};
  painter.setRenderHint(QPainter::Antialiasing);
  painter.setPen(Qt::NoPen);
  painter.setBrush(color);
  painter.drawRoundedRect(
    QRectF{4.0, m_highlightY + 1.0, width() - 8.0, RowHeight - 2.0}, 4.0, 4.0);
}

void PaintLayerList::resizeEvent(QResizeEvent* event)
{
  QWidget::resizeEvent(event);
  placeRows();
}

void PaintLayerList::focusInEvent(QFocusEvent* event)
{
  QWidget::focusInEvent(event);
  update();
}

void PaintLayerList::focusOutEvent(QFocusEvent* event)
{
  QWidget::focusOutEvent(event);
  update();
}

void PaintLayerList::keyPressEvent(QKeyEvent* event)
{
  const auto movesLayer = event->modifiers() & Qt::AltModifier;
  const auto isTop = m_activeLayer + 1 >= layerCount();
  const auto isBottom = m_activeLayer == 0;

  if (layerCount() == 0)
  {
    QWidget::keyPressEvent(event);
    return;
  }

  switch (event->key())
  {
  case Qt::Key_Up:
  case Qt::Key_Down: {
    const auto up = event->key() == Qt::Key_Up;
    if (!(up ? isTop : isBottom))
    {
      const auto newIndex = up ? m_activeLayer + 1 : m_activeLayer - 1;
      if (movesLayer)
      {
        emit layerMoved(m_activeLayer, newIndex);
      }
      else
      {
        emit layerSelected(newIndex);
      }
    }
    break;
  }
  case Qt::Key_Space:
    emit layerHidden(m_activeLayer, m_document->layers()[m_activeLayer].visible());
    break;
  case Qt::Key_Return:
  case Qt::Key_Enter:
  case Qt::Key_F2:
    startRenaming(m_activeLayer);
    break;
  case Qt::Key_Delete:
  case Qt::Key_Backspace:
    if (layerCount() > 1)
    {
      emit layerRemoved(m_activeLayer);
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

void PaintLayerList::mousePressEvent(QMouseEvent* event)
{
  auto* row = rowAt(event->position());
  if (row && event->button() == Qt::LeftButton)
  {
    finishRenaming(true);
    const auto index = row->index;
    emit layerSelected(index);
    if (auto* selectedRow = rowOf(index))
    {
      m_drag = Drag{selectedRow, event->position(), targetY(*selectedRow)};
    }
  }
}

void PaintLayerList::mouseMoveEvent(QMouseEvent* event)
{
  if (!m_drag || layerCount() < 2)
  {
    return;
  }

  const auto distance = event->position().y() - m_drag->startPosition.y();
  if (!m_drag->moving && std::abs(distance) >= QApplication::startDragDistance())
  {
    m_drag->moving = true;

    // The other rows must not shine through while this one passes over them
    const auto window = palette().color(QPalette::Window);
    const auto text = palette().color(QPalette::WindowText);
    const auto mix = [](const int lhs, const int rhs) {
      return lhs + (rhs - lhs) * HighlightAlpha / 255;
    };
    auto rowPalette = m_drag->row->widget->palette();
    rowPalette.setColor(
      QPalette::Window,
      QColor{
        mix(window.red(), text.red()),
        mix(window.green(), text.green()),
        mix(window.blue(), text.blue())});
    m_drag->row->widget->setPalette(rowPalette);
    m_drag->row->widget->setAutoFillBackground(true);
    m_drag->row->widget->raise();
  }

  if (m_drag->moving)
  {
    auto& row = *m_drag->row;
    row.y = std::clamp(
      m_drag->startY + distance, 0.0, double((layerCount() - 1) * size_t(RowHeight)));
    row.yVelocity = 0.0;
    m_highlightY = row.y;
    m_highlightVelocity = 0.0;
    placeRows();
    startAnimation();
  }
}

void PaintLayerList::mouseReleaseEvent(QMouseEvent* event)
{
  if (m_drag && event->button() == Qt::LeftButton)
  {
    const auto index = m_drag->row->index;
    const auto newIndex =
      m_drag->moving ? layerCount() - 1 - size_t(std::lround(m_drag->row->y / RowHeight))
                     : index;
    endDrag();
    startAnimation();
    if (newIndex != index)
    {
      emit layerMoved(index, newIndex);
    }
    emit finished();
  }
}

void PaintLayerList::mouseDoubleClickEvent(QMouseEvent* event)
{
  if (const auto* row = rowAt(event->position());
      row && event->button() == Qt::LeftButton)
  {
    startRenaming(row->index);
  }
}

void PaintLayerList::contextMenuEvent(QContextMenuEvent* event)
{
  const auto* row = event->reason() == QContextMenuEvent::Mouse ? rowAt(event->pos())
                                                                : rowOf(m_activeLayer);
  if (!row)
  {
    return;
  }

  endDrag();
  const auto layer = row->index;
  emit layerSelected(layer);

  auto menu = QMenu{this};
  const auto addAction = [&](const QString& text, const bool enabled, auto callback) {
    menu.addAction(text, this, callback)->setEnabled(enabled);
  };
  addAction(tr("Rename"), true, [&]() { startRenaming(layer); });
  addAction(
    tr("Merge down"), canMergeDown(layer), [&]() { emit layerMergedDown(layer); });
  menu.addSeparator();
  addAction(tr("Move up"), layer + 1 < layerCount(), [&]() {
    emit layerMoved(layer, layer + 1);
  });
  addAction(tr("Move down"), layer > 0, [&]() { emit layerMoved(layer, layer - 1); });
  menu.addSeparator();
  addAction(tr("Remove"), layerCount() > 1, [&]() { emit layerRemoved(layer); });
  menu.exec(event->globalPos());
}

size_t PaintLayerList::layerCount() const
{
  return m_document ? m_document->layers().size() : 0;
}

PaintLayerList::Row* PaintLayerList::rowAt(const QPointF& position) const
{
  const auto slot = int(std::floor(position.y() / RowHeight));
  return slot >= 0 && size_t(slot) < layerCount() ? rowOf(layerCount() - 1 - size_t(slot))
                                                  : nullptr;
}

PaintLayerList::Row* PaintLayerList::rowOf(const size_t layer) const
{
  const auto it = std::ranges::find_if(
    m_rows, [&](const auto& row) { return !row->leaving && row->index == layer; });
  return it != m_rows.end() ? it->get() : nullptr;
}

std::unique_ptr<PaintLayerList::Row> PaintLayerList::createRow()
{
  auto row = std::make_unique<Row>();
  row->hiddenButton = createBitmapToggleButton("Hidden.svg", "");
  row->hiddenButton->setObjectName("PaintLayerList_Hidden");
  row->hiddenButton->setFixedSize(22, 22);
  row->hiddenButton->setFocusPolicy(Qt::NoFocus);
  connect(
    row->hiddenButton,
    &QToolButton::toggled,
    this,
    [this, rowPointer = row.get()](const auto hidden) {
      emit layerHidden(rowPointer->index, hidden);
    });

  row->thumbnailLabel = new QLabel{};
  row->thumbnailLabel->setFixedSize(ThumbnailSize, ThumbnailSize);
  row->thumbnailLabel->setAlignment(Qt::AlignCenter);

  row->nameLabel = new ElidedLabel{Qt::ElideRight};
  row->nameLabel->setObjectName("PaintLayerList_Name");

  row->opacityLabel = new QLabel{};

  auto* layout = new QHBoxLayout{};
  layout->setContentsMargins(
    LayoutConstants::WideHMargin, 0, LayoutConstants::WideHMargin, 0);
  layout->setSpacing(LayoutConstants::WideHMargin);
  layout->addWidget(row->hiddenButton);
  layout->addWidget(row->thumbnailLabel);
  layout->addWidget(row->nameLabel, 1);
  layout->addWidget(row->opacityLabel);

  row->widget = new QWidget{this};
  row->widget->setLayout(layout);
  row->widget->show();
  return row;
}

void PaintLayerList::updateRow(Row& row)
{
  const auto& layer = m_document->layers()[row.index];
  const auto name = QString::fromStdString(layer.name());
  row.nameLabel->setText(name);
  row.nameLabel->setEnabled(layer.visible());
  row.opacityLabel->setText(
    layer.opacity() == 255 ? QString{}
                           : tr("%1%").arg(qRound(layer.opacity() * 100.0 / 255.0)));
  row.opacityLabel->setEnabled(layer.visible());
  row.thumbnailLabel->setPixmap(makeThumbnail(layer.image(), devicePixelRatioF()));

  const auto blocker = QSignalBlocker{row.hiddenButton};
  row.hiddenButton->setChecked(!layer.visible());
  row.hiddenButton->setToolTip(layer.visible() ? tr("Hide layer") : tr("Show layer"));
}

void PaintLayerList::deleteRow(Row& row)
{
  // This can be called while the row handles an event
  row.widget->hide();
  row.widget->deleteLater();
}

void PaintLayerList::finishRenaming(const bool accept)
{
  if (!m_nameEdit)
  {
    return;
  }

  // Hiding the field makes it lose the focus, which must not end up here again
  auto* nameEdit = m_nameEdit.data();
  m_nameEdit = nullptr;
  nameEdit->disconnect(this);

  const auto name = nameEdit->text().trimmed();
  const auto renamedLayer = m_renamedLayer;
  for (auto& row : m_rows)
  {
    if (row->widget == nameEdit->parentWidget())
    {
      row->widget->layout()->replaceWidget(nameEdit, row->nameLabel);
      row->nameLabel->show();
    }
  }
  nameEdit->hide();
  nameEdit->deleteLater();

  if (
    accept && !name.isEmpty() && renamedLayer < layerCount()
    && name != QString::fromStdString(m_document->layers()[renamedLayer].name()))
  {
    emit layerRenamed(renamedLayer, name);
  }
}

void PaintLayerList::endDrag()
{
  if (m_drag)
  {
    if (m_drag->moving)
    {
      m_drag->row->widget->setAutoFillBackground(false);
      m_drag->row->widget->setPalette(QPalette{});
    }
    m_drag = std::nullopt;
  }
}

double PaintLayerList::targetY(const Row& row) const
{
  auto slot = int(layerCount()) - 1 - int(row.index);
  if (m_drag && m_drag->moving && m_drag->row != &row)
  {
    // Make room for the row that is being dragged
    const auto oldSlot = int(layerCount()) - 1 - int(m_drag->row->index);
    const auto newSlot = int(std::lround(m_drag->row->y / RowHeight));
    if (slot > oldSlot && slot <= newSlot)
    {
      --slot;
    }
    else if (slot < oldSlot && slot >= newSlot)
    {
      ++slot;
    }
  }
  return double(slot * RowHeight);
}

bool PaintLayerList::animationsEnabled() const
{
  return style()->styleHint(QStyle::SH_Widget_Animation_Duration, nullptr, this) > 0;
}

void PaintLayerList::startAnimation()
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

void PaintLayerList::finishAnimation()
{
  m_animationTimer->stop();
  m_shakenLayer = std::nullopt;

  std::erase_if(m_rows, [](auto& row) {
    if (row->leaving)
    {
      deleteRow(*row);
    }
    return row->leaving;
  });
  for (auto& row : m_rows)
  {
    row->opacity = 1.0;
    row->opacityVelocity = 0.0;
    if (!m_drag || !m_drag->moving || m_drag->row != row.get())
    {
      row->y = targetY(*row);
      row->yVelocity = 0.0;
    }
    if (row->index == m_activeLayer)
    {
      m_highlightY = row->y;
      m_highlightVelocity = 0.0;
    }
  }
  placeRows();
}

void PaintLayerList::animate()
{
  const auto seconds = double(m_animationClock.nsecsElapsed()) / 1e9;
  m_animationClock.restart();

  auto done = !m_shakenLayer || double(m_shakeClock.elapsed()) / 1000.0 > ShakeSeconds;
  for (auto& row : m_rows)
  {
    const auto targetOpacity = row->leaving ? 0.0 : 1.0;
    moveOnSpring(row->opacity, row->opacityVelocity, targetOpacity, seconds);
    done =
      done && hasReachedTarget(row->opacity, row->opacityVelocity, targetOpacity, 0.02);

    const auto isDragged = m_drag && m_drag->moving && m_drag->row == row.get();
    if (!row->leaving && !isDragged)
    {
      const auto target = targetY(*row);
      moveOnSpring(row->y, row->yVelocity, target, seconds);
      done = done && hasReachedTarget(row->y, row->yVelocity, target, 0.25);
    }
    if (!row->leaving && row->index == m_activeLayer)
    {
      const auto target = isDragged ? row->y : targetY(*row);
      moveOnSpring(m_highlightY, m_highlightVelocity, target, seconds);
      done = done && hasReachedTarget(m_highlightY, m_highlightVelocity, target, 0.25);
    }
  }

  if (done)
  {
    finishAnimation();
  }
  else
  {
    placeRows();
  }
}

void PaintLayerList::placeRows()
{
  for (auto& row : m_rows)
  {
    auto x = 0.0;
    if (!row->leaving && m_shakenLayer == row->index)
    {
      const auto seconds = double(m_shakeClock.elapsed()) / 1000.0;
      x =
        5.0 * std::sin(seconds * 9.0 * 2.0 * std::numbers::pi) * std::exp(-seconds * 9.0);
    }
    row->widget->setGeometry(
      int(std::lround(x)), int(std::lround(row->y)), width(), RowHeight);

    auto* effect = qobject_cast<QGraphicsOpacityEffect*>(row->widget->graphicsEffect());
    if (row->opacity < 1.0)
    {
      if (!effect)
      {
        effect = new QGraphicsOpacityEffect{row->widget};
        row->widget->setGraphicsEffect(effect);
      }
      effect->setOpacity(std::clamp(row->opacity, 0.0, 1.0));
    }
    else if (effect)
    {
      row->widget->setGraphicsEffect(nullptr);
    }
  }
  update();
}

} // namespace tb::ui
