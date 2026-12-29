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

#include <QElapsedTimer>
#include <QWidget>

class QTimer;

namespace tb::ui
{

/**
 * Shows its content by sliding it out from under the widget above, and hides it the same
 * way. The widgets below make room.
 */
class SlidePanel : public QWidget
{
  Q_OBJECT
private:
  QWidget* m_content;
  bool m_open = false;

  // The visible part of the content
  double m_height = 0.0;
  double m_velocity = 0.0;

  QTimer* m_animationTimer;
  QElapsedTimer m_animationClock;

public:
  /** Takes ownership of the content. */
  explicit SlidePanel(QWidget* content, QWidget* parent = nullptr);

  bool isOpen() const;
  void setOpen(bool open);

protected:
  void resizeEvent(QResizeEvent* event) override;
  bool eventFilter(QObject* object, QEvent* event) override;

private:
  int contentHeight() const;
  int targetHeight() const;
  void updateContentGeometry();
  void startAnimation();
  void animate();
};

} // namespace tb::ui
