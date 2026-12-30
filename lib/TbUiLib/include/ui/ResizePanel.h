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

#include <QSize>
#include <QWidget>

class QSpinBox;
class QToolButton;

namespace tb::ui
{

/** Shows the new size of a texture while it's being resized, and lets the user type it.
 */
class ResizePanel : public QWidget
{
  Q_OBJECT
private:
  QSpinBox* m_widthBox = nullptr;
  QSpinBox* m_heightBox = nullptr;
  QToolButton* m_cancelButton = nullptr;
  QToolButton* m_acceptButton = nullptr;

public:
  explicit ResizePanel(QWidget* parent = nullptr);

  /** Named like this because the panel has a size of its own. */
  QSize textureSize() const;

  /** Doesn't emit a signal. */
  void setTextureSize(const QSize& size);
  void setMaxTextureSize(const QSize& size);

signals:
  /** The user has entered another size. */
  void textureSizeChanged(const QSize& size);
  void accepted();
  void cancelled();

protected:
  bool event(QEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;

private:
  void createGui();
};

} // namespace tb::ui
