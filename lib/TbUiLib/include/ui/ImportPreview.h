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

#pragma once

#include <QWidget>

#include "paint/ImportImage.h"
#include "paint/PaintDocument.h"
#include "paint/PaintImage.h"

#include <optional>

class QTimer;

namespace tb::ui
{
class PaintCanvas;

/**
 * Shows what an image looks like as a texture. If a part of the image is cut off,
 * dragging chooses the part that is kept.
 */
class ImportPreview : public QWidget
{
  Q_OBJECT
private:
  std::optional<paint::PaintImage> m_source;
  paint::ImportOptions m_options;

  // The canvas shows this
  std::optional<paint::PaintDocument> m_result;

  PaintCanvas* m_canvas = nullptr;

  // Several changes at once lead to only one update
  QTimer* m_updateTimer = nullptr;

public:
  explicit ImportPreview(QWidget* parent = nullptr);

  PaintCanvas& canvas();

  /** Shows the middle of the given image. */
  void setImage(paint::PaintImage image, const paint::ImportOptions& options);

  /** Keeps the part of the image that was chosen by dragging. */
  void setOptions(const paint::ImportOptions& options);

  /** Forgets the image. */
  void clear();

  /** The finished texture. There must be an image. */
  const paint::PaintImage& result();

private:
  void queueUpdate();
  void updateResult();
  void moveImage(const QPoint& delta);
};

} // namespace tb::ui
