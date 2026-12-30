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

#include <QApplication>
#include <QKeyEvent>
#include <QSignalSpy>
#include <QSlider>
#include <QToolButton>
#include <QtTest/QTest>

#include "ui/PaintToolOptions.h"

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{

TEST_CASE("PaintToolOptions")
{
  auto options = PaintToolOptions{};
  options.setAttribute(Qt::WA_DontShowOnScreen);
  options.resize(250, options.height());
  options.show();

  auto* sizeSlider = options.findChild<QSlider*>("PaintToolOptions_Size");
  auto* opacitySlider = options.findChild<QSlider*>("PaintToolOptions_Opacity");
  auto* turnLeft = options.findChild<QToolButton*>("PaintToolOptions_TurnLeft");
  auto* turnRight = options.findChild<QToolButton*>("PaintToolOptions_TurnRight");
  auto* flipX = options.findChild<QToolButton*>("PaintToolOptions_FlipX");
  auto* flipY = options.findChild<QToolButton*>("PaintToolOptions_FlipY");
  REQUIRE(sizeSlider != nullptr);
  REQUIRE(opacitySlider != nullptr);
  REQUIRE(turnLeft != nullptr);
  REQUIRE(turnRight != nullptr);
  REQUIRE(flipX != nullptr);
  REQUIRE(flipY != nullptr);

  auto changed = QSignalSpy{&options, &PaintToolOptions::brushChanged};
  auto finished = QSignalSpy{&options, &PaintToolOptions::finished};

  SECTION("fits into a narrow pane")
  {
    CHECK(options.width() == 250);
    CHECK(sizeSlider->width() >= 40);
    CHECK(opacitySlider->width() >= 40);
    CHECK(opacitySlider->mapTo(&options, opacitySlider->rect().topRight()).x() < 250);
  }

  SECTION("keeps plain keys from triggering shortcuts of the map")
  {
    auto event = QKeyEvent{QEvent::ShortcutOverride, Qt::Key_Left, Qt::NoModifier};
    event.ignore();
    QApplication::sendEvent(&options, &event);
    CHECK(event.isAccepted());

    auto undo = QKeyEvent{QEvent::ShortcutOverride, Qt::Key_Z, Qt::ControlModifier};
    undo.ignore();
    QApplication::sendEvent(&options, &undo);
    CHECK(!undo.isAccepted());
  }

  SECTION("the pencil and the line share a brush")
  {
    sizeSlider->setValue(7);
    opacitySlider->setValue(40);
    CHECK(changed.size() == 2);
    CHECK(options.brush(PaintTool::Pencil) == paint::Brush{8, 40});
    CHECK(options.brush(PaintTool::Line) == paint::Brush{8, 40});
    CHECK(options.brush(PaintTool::Eraser) == paint::Brush{1, 100});

    options.setTool(PaintTool::Eraser);
    CHECK(sizeSlider->value() == 0);
    CHECK(opacitySlider->value() == 100);
    sizeSlider->setValue(1);
    CHECK(options.brush(PaintTool::Eraser) == paint::Brush{2, 100});
    CHECK(options.brush(PaintTool::Pencil) == paint::Brush{8, 40});
  }

  SECTION("noise has a density instead of an opacity")
  {
    auto* vary = options.findChild<QToolButton*>("PaintToolOptions_Vary");
    REQUIRE(vary != nullptr);
    CHECK(!vary->isVisible());

    options.setTool(PaintTool::Noise);
    CHECK(vary->isVisible());
    CHECK(opacitySlider->accessibleName() == "Density");
    CHECK(vary->mapTo(&options, vary->rect().topRight()).x() < 250);

    opacitySlider->setValue(35);
    CHECK(options.noiseDensity() == 35);
    CHECK(options.brush(PaintTool::Noise).opacity == 100);

    vary->click();
    CHECK(options.noiseVaries());
    CHECK(finished.size() == 1);

    options.setNoiseDensity(1000);
    CHECK(opacitySlider->value() == 100);

    // The pencil still has its own opacity
    options.setBrush(PaintTool::Pencil, {1, 50});
    options.setTool(PaintTool::Pencil);
    CHECK(opacitySlider->value() == 50);
    CHECK(opacitySlider->accessibleName() == "Opacity");
    CHECK(!vary->isVisible());
  }

  SECTION("shading goes in one of two directions")
  {
    auto* lighter = options.findChild<QToolButton*>("PaintToolOptions_Lighter");
    auto* darker = options.findChild<QToolButton*>("PaintToolOptions_Darker");
    REQUIRE(lighter != nullptr);
    REQUIRE(darker != nullptr);

    options.setTool(PaintTool::Shade);
    CHECK(lighter->isVisible());
    CHECK(darker->isVisible());
    CHECK(!opacitySlider->isVisible());
    CHECK(!options.shadesLighter());

    lighter->click();
    CHECK(options.shadesLighter());
    CHECK(!darker->isChecked());
    options.setShadesLighter(false);
    CHECK(!options.shadesLighter());
    CHECK(!lighter->isChecked());
  }

  SECTION("setBrush")
  {
    options.setBrush(PaintTool::Pencil, {1000, 0});
    CHECK(options.brush(PaintTool::Pencil) == paint::Brush{paint::Brush::MaxSize, 1});
    CHECK(sizeSlider->value() == sizeSlider->maximum());
    CHECK(changed.empty());

    // Between two steps of the slider
    options.setBrush(PaintTool::Pencil, {17, 100});
    CHECK(options.brush(PaintTool::Pencil).size == 17);
  }

  SECTION("changeSize")
  {
    options.changeSize(1);
    CHECK(options.brush(PaintTool::Pencil).size == 2);
    options.changeSize(-5);
    CHECK(options.brush(PaintTool::Pencil).size == 1);
    CHECK(changed.size() == 2);
    options.changeSize(-1);
    CHECK(changed.size() == 2);

    options.setBrush(PaintTool::Pencil, {17, 100});
    options.changeSize(-1);
    CHECK(options.brush(PaintTool::Pencil).size == 16);
    options.changeSize(1);
    CHECK(options.brush(PaintTool::Pencil).size == 18);
    options.changeSize(100);
    CHECK(options.brush(PaintTool::Pencil).size == paint::Brush::MaxSize);

    options.setTool(PaintTool::Fill);
    options.changeSize(-1);
    CHECK(options.brush(PaintTool::Pencil).size == paint::Brush::MaxSize);
  }

  SECTION("changes the selection")
  {
    auto turned = QSignalSpy{&options, &PaintToolOptions::turnClicked};
    auto flipped = QSignalSpy{&options, &PaintToolOptions::flipClicked};
    const auto height = options.height();

    CHECK(!turnLeft->isVisible());
    options.setTool(PaintTool::Select);
    CHECK(options.height() == height);
    CHECK(turnLeft->isVisible());
    CHECK(!turnLeft->isEnabled());

    options.setHasSelection(true);
    turnLeft->click();
    turnRight->click();
    flipX->click();
    flipY->click();
    REQUIRE(turned.size() == 2);
    CHECK(!turned[0][0].toBool());
    CHECK(turned[1][0].toBool());
    REQUIRE(flipped.size() == 2);
    CHECK(flipped[0][0].toBool());
    CHECK(!flipped[1][0].toBool());
    CHECK(finished.size() == 4);

    options.setHasSelection(false);
    CHECK(!turnLeft->isEnabled());
  }

  SECTION("shows nothing for other tools")
  {
    options.setTool(PaintTool::Fill);
    CHECK(!sizeSlider->isVisible());
    CHECK(!turnLeft->isVisible());
  }
}

} // namespace tb::ui
