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

#include "paint/ColorRamp.h"

#include <vector>

class QColor;
class QLabel;
class QSlider;

namespace tb::ui
{
class ColorButton;
class ColorRampStrip;

/** Makes shades between two colours. */
class ColorRampPanel : public QWidget
{
  Q_OBJECT
private:
  paint::RampSettings m_settings;

  ColorButton* m_fromButton = nullptr;
  ColorButton* m_toButton = nullptr;
  ColorRampStrip* m_strip = nullptr;
  QSlider* m_countSlider = nullptr;
  QLabel* m_countLabel = nullptr;
  QSlider* m_hueSlider = nullptr;
  QLabel* m_hueLabel = nullptr;

  // Hidden if there isn't enough space
  QWidget* m_countText = nullptr;
  QWidget* m_hueText = nullptr;

public:
  explicit ColorRampPanel(QWidget* parent = nullptr);

  const paint::RampSettings& settings() const;

  /** Values that are out of range are clamped. */
  void setSettings(const paint::RampSettings& settings);

  /** Uses a dark and a light shade of the given colour as the ends. */
  void setMiddle(const QColor& color);

signals:
  /** The user wants to draw with one of the shades. */
  void colorClicked(const QColor& color);

  /** The user wants to use the current colour, see setMiddle. */
  void middleRequested();

  /** The user wants to see the shades in the palette. */
  void addClicked();

protected:
  bool event(QEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;

private:
  void createGui();
  void updateControls();
};

} // namespace tb::ui
