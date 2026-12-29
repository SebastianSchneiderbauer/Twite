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

#include "ui/ImportPreview.h"

#include <QTimer>
#include <QVBoxLayout>

#include "ui/PaintCanvas.h"

#include "kd/contracts.h"

#include <algorithm>
#include <utility>

namespace tb::ui
{

ImportPreview::ImportPreview(QWidget* parent)
  : QWidget{parent}
  , m_canvas{new PaintCanvas{}}
  , m_updateTimer{new QTimer{this}}
{
  m_canvas->setObjectName("ImportPreview_Canvas");
  m_updateTimer->setSingleShot(true);

  auto* layout = new QVBoxLayout{};
  layout->setContentsMargins(0, 0, 0, 0);
  layout->addWidget(m_canvas);
  setLayout(layout);

  connect(m_updateTimer, &QTimer::timeout, this, &ImportPreview::updateResult);
  connect(
    m_canvas,
    &PaintCanvas::strokeContinued,
    this,
    [&](const QPoint& from, const QPoint& to) { moveImage(to - from); });
}

PaintCanvas& ImportPreview::canvas()
{
  return *m_canvas;
}

void ImportPreview::setImage(paint::PaintImage image, const paint::ImportOptions& options)
{
  m_canvas->setDocument(nullptr);
  m_result = std::nullopt;
  m_source = std::move(image);
  m_options = options;
  updateResult();
}

void ImportPreview::setOptions(const paint::ImportOptions& options)
{
  const auto centerX = m_options.centerX;
  const auto centerY = m_options.centerY;
  m_options = options;
  m_options.centerX = centerX;
  m_options.centerY = centerY;
  queueUpdate();
}

void ImportPreview::clear()
{
  m_updateTimer->stop();
  m_canvas->setDocument(nullptr);
  m_result = std::nullopt;
  m_source = std::nullopt;
}

const paint::PaintImage& ImportPreview::result()
{
  contract_pre(m_source.has_value());

  if (m_updateTimer->isActive())
  {
    updateResult();
  }
  return m_result->layers().front().image();
}

void ImportPreview::queueUpdate()
{
  if (m_source && !m_updateTimer->isActive())
  {
    m_updateTimer->start(0);
  }
}

void ImportPreview::updateResult()
{
  m_updateTimer->stop();

  // The canvas keeps its zoom and the current drag if the document stays in its place
  auto document = paint::PaintDocument{paint::importImage(*m_source, m_options)};
  if (m_result)
  {
    *m_result = std::move(document);
    m_canvas->documentDidChange(m_result->bounds());
  }
  else
  {
    m_result.emplace(std::move(document));
    m_canvas->setDocument(&*m_result);
  }
}

void ImportPreview::moveImage(const QPoint& delta)
{
  const auto width = m_source->width();
  const auto height = m_source->height();
  const auto rect = paint::importedRect(width, height, m_options);

  // The image moves with the mouse, so the visible part moves the other way. It stops at
  // the edges, so that it follows immediately when the mouse returns.
  const auto move = [](
                      const double center,
                      const int pixels,
                      const int resultSize,
                      const int visibleSize,
                      const int fullSize) {
    const auto margin = double(visibleSize) / 2.0 / double(fullSize);
    const auto moved =
      std::clamp(center, margin, 1.0 - margin)
      - double(pixels) * double(visibleSize) / (double(resultSize) * double(fullSize));
    return std::clamp(moved, margin, 1.0 - margin);
  };
  if (rect.width < width)
  {
    m_options.centerX =
      move(m_options.centerX, delta.x(), m_options.width, rect.width, width);
  }
  if (rect.height < height)
  {
    m_options.centerY =
      move(m_options.centerY, delta.y(), m_options.height, rect.height, height);
  }
  queueUpdate();
}

} // namespace tb::ui
