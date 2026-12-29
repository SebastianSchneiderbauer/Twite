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

#include <QToolButton>

class QVariantAnimation;

namespace tb::ui
{

/**
 * Switches an option of the texture editor. It looks like the tool buttons, and its
 * highlight fades in while it's on.
 */
class PaintToggleButton : public QToolButton
{
  Q_OBJECT
private:
  double m_highlight = 0.0;
  QVariantAnimation* m_animation = nullptr;

public:
  PaintToggleButton(
    const QString& iconName, const QString& toolTip, QWidget* parent = nullptr);

protected:
  void paintEvent(QPaintEvent* event) override;

private:
  void updateHighlight();
};

} // namespace tb::ui
