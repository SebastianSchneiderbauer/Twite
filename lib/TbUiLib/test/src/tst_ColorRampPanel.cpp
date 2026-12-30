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

#include <QColor>
#include <QLabel>
#include <QPushButton>
#include <QSignalSpy>
#include <QSlider>
#include <QtTest/QTest>

#include "ui/ColorRampPanel.h"

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{

TEST_CASE("ColorRampPanel")
{
  const auto Black = RgbaB{0, 0, 0, 255};
  const auto White = RgbaB{255, 255, 255, 255};

  auto panel = ColorRampPanel{};
  panel.setAttribute(Qt::WA_DontShowOnScreen);
  panel.resize(250, panel.sizeHint().height());
  panel.show();

  auto* strip = panel.findChild<QWidget*>("ColorRampPanel_Strip");
  auto* countSlider = panel.findChild<QSlider*>("ColorRampPanel_Count");
  auto* hueSlider = panel.findChild<QSlider*>("ColorRampPanel_HueShift");
  auto* middleButton = panel.findChild<QPushButton*>("ColorRampPanel_Middle");
  auto* addButton = panel.findChild<QPushButton*>("ColorRampPanel_Add");
  REQUIRE(strip != nullptr);
  REQUIRE(countSlider != nullptr);
  REQUIRE(hueSlider != nullptr);
  REQUIRE(middleButton != nullptr);
  REQUIRE(addButton != nullptr);

  SECTION("fits into a narrow pane")
  {
    CHECK(panel.width() == 250);
    for (const auto* widget : panel.findChildren<QWidget*>())
    {
      if (widget->isVisible())
      {
        CHECK(widget->mapTo(&panel, widget->rect().topRight()).x() < 250);
      }
    }
  }

  SECTION("sliders change the settings")
  {
    countSlider->setValue(9);
    hueSlider->setValue(-30);
    CHECK(panel.settings().count == 9);
    CHECK(panel.settings().hueShift == -30);
  }

  SECTION("clamps the settings")
  {
    panel.setSettings({Black, White, 1000, 1000});
    CHECK(
      panel.settings()
      == paint::RampSettings{
        Black, White, paint::RampSettings::MaxCount, paint::RampSettings::MaxHueShift});
    CHECK(countSlider->value() == paint::RampSettings::MaxCount);
  }

  SECTION("a click chooses a shade")
  {
    auto clicked = QSignalSpy{&panel, &ColorRampPanel::colorClicked};
    panel.setSettings({Black, White, 4, 0});
    QTest::mouseClick(strip, Qt::LeftButton, {}, {1, 5});
    QTest::mouseClick(strip, Qt::LeftButton, {}, {strip->width() - 1, 5});
    REQUIRE(clicked.size() == 2);
    CHECK(clicked[0][0].value<QColor>() == QColor{0, 0, 0});
    CHECK(clicked[1][0].value<QColor>() == QColor{255, 255, 255});
  }

  SECTION("makes shades of a colour")
  {
    const auto count = panel.settings().count;
    panel.setMiddle(QColor{120, 80, 50});
    const auto [dark, light] = paint::suggestRampEnds(RgbaB{120, 80, 50, 255});
    CHECK(panel.settings() == paint::RampSettings{dark, light, count, 0});
  }

  SECTION("buttons")
  {
    auto middle = QSignalSpy{&panel, &ColorRampPanel::middleRequested};
    auto added = QSignalSpy{&panel, &ColorRampPanel::addClicked};
    middleButton->click();
    addButton->click();
    CHECK(middle.size() == 1);
    CHECK(added.size() == 1);
  }
}

} // namespace tb::ui
