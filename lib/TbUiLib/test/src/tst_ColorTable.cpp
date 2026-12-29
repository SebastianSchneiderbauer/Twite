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
#include <QtTest/QTest>

#include "ui/CatchConfig.h"
#include "ui/ColorTable.h"

#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{

TEST_CASE("ColorTable")
{
  // Two cells of 10 pixels with a spacing of 2 pixels fit, and 8 pixels remain
  auto colorTable = ColorTable{10};
  colorTable.resize(34, 26);
  colorTable.setColors({Qt::red, Qt::green, Qt::blue});

  auto selected = std::vector<QColor>{};
  QObject::connect(&colorTable, &ColorTable::colorTableSelected, [&](const auto& color) {
    selected.push_back(color);
  });

  SECTION("clicking on a colour selects it")
  {
    QTest::mouseClick(&colorTable, Qt::LeftButton, {}, {18, 6});
    QTest::mouseClick(&colorTable, Qt::LeftButton, {}, {6, 18});
    CHECK(selected == std::vector<QColor>{Qt::green, Qt::blue});
  }

  SECTION("clicking next to the colours selects nothing")
  {
    QTest::mouseClick(&colorTable, Qt::LeftButton, {}, {30, 6});
    QTest::mouseClick(&colorTable, Qt::LeftButton, {}, {18, 18});
    CHECK(selected.empty());
  }
}

} // namespace tb::ui
