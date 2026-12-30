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

#include <QSignalSpy>
#include <QSpinBox>
#include <QToolButton>
#include <QtTest/QTest>

#include "ui/ResizePanel.h"

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{

TEST_CASE("ResizePanel")
{
  auto panel = ResizePanel{};
  panel.setAttribute(Qt::WA_DontShowOnScreen);
  panel.resize(400, 28);
  panel.setMaxTextureSize({256, 128});
  panel.setTextureSize({64, 32});
  panel.show();

  auto* widthBox = panel.findChild<QSpinBox*>("ResizePanel_Width");
  auto* heightBox = panel.findChild<QSpinBox*>("ResizePanel_Height");
  auto* acceptButton = panel.findChild<QToolButton*>("ResizePanel_Accept");
  auto* cancelButton = panel.findChild<QToolButton*>("ResizePanel_Cancel");
  REQUIRE(widthBox != nullptr);
  REQUIRE(heightBox != nullptr);
  REQUIRE(acceptButton != nullptr);
  REQUIRE(cancelButton != nullptr);

  auto changed = QSignalSpy{&panel, &ResizePanel::textureSizeChanged};
  auto accepted = QSignalSpy{&panel, &ResizePanel::accepted};
  auto cancelled = QSignalSpy{&panel, &ResizePanel::cancelled};

  SECTION("shows a size")
  {
    CHECK(widthBox->value() == 64);
    CHECK(heightBox->value() == 32);

    panel.setTextureSize({20, 1000});
    CHECK(panel.textureSize() == QSize{20, 128});
    CHECK(changed.empty());
  }

  SECTION("typing a size and confirming it")
  {
    widthBox->selectAll();
    QTest::keyClicks(widthBox, "96");
    CHECK(panel.textureSize() == QSize{96, 32});
    REQUIRE(!changed.empty());
    CHECK(changed.back()[0].toSize() == QSize{96, 32});

    CHECK(accepted.empty());
    QTest::keyClick(widthBox, Qt::Key_Return);
    CHECK(accepted.size() == 1);
    CHECK(cancelled.empty());
  }

  SECTION("Escape cancels")
  {
    QTest::keyClick(heightBox, Qt::Key_Escape);
    CHECK(cancelled.size() == 1);
    CHECK(accepted.empty());
  }

  SECTION("buttons")
  {
    acceptButton->click();
    cancelButton->click();
    CHECK(accepted.size() == 1);
    CHECK(cancelled.size() == 1);
  }

  SECTION("fits into a narrow pane")
  {
    panel.resize(230, 28);
    for (const auto* widget : panel.findChildren<QWidget*>())
    {
      if (widget->isVisible())
      {
        CHECK(widget->mapTo(&panel, widget->rect().topRight()).x() < 230);
      }
    }
  }
}

} // namespace tb::ui
