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
#include <QSignalSpy>
#include <QToolButton>
#include <QWheelEvent>
#include <QtTest/QTest>

#include "ui/CatchConfig.h"
#include "ui/TextureTabBar.h"

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{
namespace
{

using Tabs = std::vector<TextureTab>;

/** The tabs from left to right, without those that are closing. */
std::vector<QToolButton*> tabButtons(const TextureTabBar& bar)
{
  auto result = std::vector<QToolButton*>{};
  for (auto* button : bar.findChildren<QToolButton*>("TextureTabBar_Tab"))
  {
    if (button->isEnabled() && !button->isHidden())
    {
      result.push_back(button);
    }
  }
  std::ranges::sort(result, {}, [](const auto* button) { return button->x(); });
  return result;
}

/** Whether the whole tab can be seen. */
bool isInView(const QToolButton& button)
{
  return button.parentWidget()->rect().contains(button.geometry());
}

} // namespace

TEST_CASE("TextureTabBar")
{
  auto bar = TextureTabBar{};
  bar.setAttribute(Qt::WA_DontShowOnScreen);
  bar.resize(400, bar.height());

  auto* newButton = bar.findChild<QToolButton*>("TextureTabBar_New");
  auto* lockButton = bar.findChild<QToolButton*>("TextureTabBar_Lock");
  REQUIRE(newButton != nullptr);
  REQUIRE(lockButton != nullptr);

  SECTION("without tabs")
  {
    CHECK(bar.tabs().empty());
    CHECK(bar.current() == std::nullopt);

    auto newSpy = QSignalSpy{&bar, &TextureTabBar::newTabClicked};
    newButton->click();
    CHECK(newSpy.count() == 1);
  }

  SECTION("the lock reports changes only")
  {
    auto lockSpy = QSignalSpy{&bar, &TextureTabBar::lockToggled};
    bar.setLocked(false);
    CHECK(lockSpy.count() == 0);
    bar.setLocked(true);
    bar.setLocked(true);
    CHECK(lockSpy.count() == 1);
    CHECK(bar.locked());
    lockButton->click();
    CHECK(lockSpy.count() == 2);
    CHECK(!bar.locked());
  }

  SECTION("shows tabs")
  {
    bar.setTabs({{"metal/wall", true}, {"floor", false, true}, {""}}, 1);
    const auto buttons = tabButtons(bar);
    REQUIRE(buttons.size() == 3);

    CHECK(buttons[0]->text() == "wall");
    CHECK(buttons[0]->toolTip().startsWith("metal/wall"));
    CHECK(buttons[0]->accessibleName().contains("unsaved"));
    CHECK(!buttons[0]->font().italic());
    CHECK(buttons[1]->text() == "floor");
    CHECK(buttons[1]->font().italic());
    CHECK(buttons[1]->isChecked());
    CHECK(!buttons[0]->isChecked());
    CHECK(buttons[2]->text() == "New tab");
    CHECK(newButton->x() >= buttons[2]->mapTo(&bar, buttons[2]->rect().topRight()).x());

    SECTION("and reports clicks without changing anything itself")
    {
      auto clickSpy = QSignalSpy{&bar, &TextureTabBar::tabClicked};
      auto closeSpy = QSignalSpy{&bar, &TextureTabBar::tabCloseRequested};
      auto keepSpy = QSignalSpy{&bar, &TextureTabBar::tabKept};

      QTest::mouseClick(buttons[2], Qt::LeftButton, {}, QPoint{12, 12});
      REQUIRE(clickSpy.count() == 1);
      CHECK(clickSpy.front().front().value<size_t>() == 2);
      CHECK(bar.current() == 1);
      CHECK(buttons[1]->isChecked());
      CHECK(!buttons[2]->isChecked());

      QTest::mouseClick(buttons[0], Qt::MiddleButton, {}, QPoint{12, 12});
      REQUIRE(closeSpy.count() == 1);
      CHECK(closeSpy.front().front().value<size_t>() == 0);

      auto* closeButton = buttons[1]->findChild<QToolButton*>("TextureTabBar_Close");
      REQUIRE(closeButton != nullptr);
      closeButton->click();
      REQUIRE(closeSpy.count() == 2);
      CHECK(closeSpy.back().front().value<size_t>() == 1);
      CHECK(clickSpy.count() == 1);

      QTest::mouseDClick(buttons[1], Qt::LeftButton, {}, QPoint{12, 12});
      REQUIRE(keepSpy.count() == 1);
      CHECK(keepSpy.front().front().value<size_t>() == 1);
      CHECK(bar.tabs().size() == 3);
    }

    SECTION("and keeps the buttons of tabs that remain")
    {
      bar.setTabs({{"floor"}, {"sky"}}, 0);
      const auto newButtons = tabButtons(bar);
      REQUIRE(newButtons.size() == 2);
      CHECK(newButtons[0] == buttons[1]);
      CHECK(!newButtons[0]->font().italic());
      CHECK(newButtons[1]->text() == "sky");
    }
  }

  SECTION("tabs can be changed while a signal is handled")
  {
    bar.show();
    bar.setTabs({{"a"}, {"b"}}, 0);
    QTest::qWait(500);

    QObject::connect(
      &bar, &TextureTabBar::tabCloseRequested, &bar, [&](const size_t index) {
        auto tabs = bar.tabs();
        tabs.erase(tabs.begin() + int(index));
        bar.setTabs(
          tabs, tabs.empty() ? std::optional<size_t>{} : std::optional<size_t>{0});
      });

    QTest::mouseClick(tabButtons(bar)[0], Qt::MiddleButton, {}, QPoint{12, 12});
    CHECK(bar.tabs() == Tabs{{"b"}});

    // also while the first one is still closing
    auto* closeButton =
      tabButtons(bar).front()->findChild<QToolButton*>("TextureTabBar_Close");
    REQUIRE(closeButton != nullptr);
    QTest::mouseClick(closeButton, Qt::LeftButton);
    CHECK(bar.tabs().empty());
    REQUIRE(QTest::qWaitFor([&]() {
      return bar.findChildren<QToolButton*>("TextureTabBar_Tab").empty();
    }));

    // a tab that comes back while it closes is not lost
    bar.setTabs({{"a"}}, 0);
    bar.setTabs({}, std::nullopt);
    bar.setTabs({{"a"}}, 0);
    QTest::qWait(500);
    REQUIRE(tabButtons(bar).size() == 1);
    CHECK(tabButtons(bar).front()->width() >= 40);
  }

  SECTION("many tabs shrink and scroll")
  {
    bar.resize(250, bar.height());
    auto tabs = Tabs{};
    for (auto i = 0; i < 10; ++i)
    {
      tabs.push_back({"folder/a_rather_long_name_" + std::to_string(i)});
    }

    bar.setTabs(tabs, 9);
    auto buttons = tabButtons(bar);
    REQUIRE(buttons.size() == 10);
    CHECK(isInView(*buttons[9]));
    CHECK(!isInView(*buttons[0]));
    CHECK(bar.rect().contains(newButton->geometry()));
    CHECK(bar.rect().contains(lockButton->geometry()));
    CHECK(!newButton->geometry().intersects(lockButton->geometry()));

    bar.setTabs(tabs, 0);
    CHECK(isInView(*buttons[0]));
    CHECK(!isInView(*buttons[9]));

    auto event = QWheelEvent{
      QPointF{20, 10},
      bar.mapToGlobal(QPointF{20, 10}),
      QPoint{},
      QPoint{0, -12000},
      Qt::NoButton,
      Qt::NoModifier,
      Qt::NoScrollPhase,
      false};
    QApplication::sendEvent(&bar, &event);
    CHECK(isInView(*buttons[9]));
  }
}

} // namespace tb::ui
