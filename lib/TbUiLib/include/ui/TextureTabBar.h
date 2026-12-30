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

#include <optional>
#include <string>
#include <vector>

class QTimer;
class QToolButton;

namespace tb::ui
{
class PaintToggleButton;

struct TextureTab
{
  /** The name of a material, or empty for a new tab that doesn't show a texture yet. */
  std::string name;
  bool modified = false;

  /** Whether the tab goes away again unless the user does something with it. */
  bool temporary = false;

  /** Whether the texture was never saved, and is gone once the tab is closed. */
  bool draft = false;

  bool operator==(const TextureTab& other) const = default;
};

/**
 * Shows the open textures as tabs, followed by a button for a new tab, and a lock at the
 * right edge. It only reports what the user does, and setTabs must be called to change
 * the tabs. That's also possible while a signal of this widget is handled.
 */
class TextureTabBar : public QWidget
{
  Q_OBJECT
private:
  class TabButton;

  struct Item
  {
    TabButton* button;

    // All positions follow from the widths, so tabs make room for each other
    double width = 0.0;
    double velocity = 0.0;
    double targetWidth = 0.0;
    bool closing = false;
  };

  std::vector<TextureTab> m_tabs;
  std::optional<size_t> m_current;

  // Contains the tabs, and also those that are still closing
  std::vector<Item> m_items;

  // Clips the tabs
  QWidget* m_strip = nullptr;
  QToolButton* m_newButton = nullptr;
  PaintToggleButton* m_lockButton = nullptr;

  struct Value
  {
    double current = 0.0;
    double velocity = 0.0;
    double target = 0.0;
  };
  Value m_scroll;
  Value m_underlineX;
  Value m_underlineWidth;
  bool m_underlineVisible = false;

  QTimer* m_animationTimer = nullptr;
  QElapsedTimer m_animationClock;

public:
  explicit TextureTabBar(QWidget* parent = nullptr);

  /** Tabs are recognized by their names, which must differ. */
  void setTabs(std::vector<TextureTab> tabs, std::optional<size_t> current);
  const std::vector<TextureTab>& tabs() const;
  std::optional<size_t> current() const;

  bool locked() const;
  void setLocked(bool locked);

  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;

signals:
  void tabClicked(size_t index);

  /** The user wants to keep a temporary tab. */
  void tabKept(size_t index);
  void tabCloseRequested(size_t index);
  void newTabClicked();
  void lockToggled(bool locked);

protected:
  bool eventFilter(QObject* object, QEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;
  void wheelEvent(QWheelEvent* event) override;

private:
  TabButton* createButton();
  std::optional<size_t> indexOf(const TabButton* button) const;
  int availableWidth() const;
  double contentWidth() const;

  void updateTargets();
  void showCurrentTab();
  void clampScroll();
  void placeWidgets();
  void removeClosedItems();
  void paintUnderline();

  void startAnimation();
  void finishAnimation();
  void animate();
};

} // namespace tb::ui
