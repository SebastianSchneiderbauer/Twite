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

#include "ui/TextureTabBar.h"

#include <QMouseEvent>
#include <QPainter>
#include <QStyle>
#include <QTimer>
#include <QToolButton>
#include <QVariantAnimation>
#include <QWheelEvent>

#include "ui/BitmapButton.h"
#include "ui/ImageUtils.h"
#include "ui/PaintToggleButton.h"
#include "ui/Spring.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <utility>

namespace tb::ui
{
namespace
{

constexpr auto BarHeight = 28;
constexpr auto UnderlineHeight = 2;
constexpr auto ButtonWidth = 26;
constexpr auto ButtonHeight = 22;
constexpr auto Margin = 4;
constexpr auto TabPadding = 10;
constexpr auto DotSize = 5;
constexpr auto DotSpace = DotSize + 5;
constexpr auto CloseButtonSize = 16;
constexpr auto MinTabWidth = 84;
constexpr auto MaxTabWidth = 180;

bool animationsEnabled(const QWidget& widget)
{
  return widget.isVisible()
         && widget.style()->styleHint(
              QStyle::SH_Widget_Animation_Duration, nullptr, &widget)
              > 0;
}

QString displayName(const TextureTab& tab)
{
  return tab.name.empty()
           ? TextureTabBar::tr("New tab")
           : QString::fromStdString(tab.name.substr(tab.name.rfind('/') + 1));
}

QString tabToolTip(const TextureTab& tab)
{
  auto result = tab.name.empty() ? displayName(tab) : QString::fromStdString(tab.name);
  if (tab.draft)
  {
    result += "\n" + TextureTabBar::tr("This new texture isn't saved yet.");
  }
  else if (tab.modified)
  {
    result += "\n" + TextureTabBar::tr("This texture has unsaved changes.");
  }
  if (tab.temporary)
  {
    result += "\n" + TextureTabBar::tr("Double-click to keep this tab open.");
  }
  return result;
}

/** A cross that can fade out, but remains clickable. */
class CloseButton : public QToolButton
{
private:
  double m_opacity = 0.0;
  QVariantAnimation* m_animation;

public:
  explicit CloseButton(QWidget* parent)
    : QToolButton{parent}
    , m_animation{new QVariantAnimation{this}}
  {
    setObjectName("TextureTabBar_Close");
    setFixedSize(CloseButtonSize, CloseButtonSize);
    setFocusPolicy(Qt::NoFocus);
    m_animation->setDuration(120);
    connect(m_animation, &QVariantAnimation::valueChanged, this, [&](const auto& value) {
      m_opacity = value.toDouble();
      update();
    });
  }

  void setShown(const bool shown)
  {
    const auto target = shown ? 1.0 : 0.0;
    m_animation->stop();
    if (animationsEnabled(*this))
    {
      m_animation->setStartValue(m_opacity);
      m_animation->setEndValue(target);
      m_animation->start();
    }
    else
    {
      m_opacity = target;
      update();
    }
  }

protected:
  void paintEvent(QPaintEvent*) override
  {
    auto painter = QPainter{this};
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setOpacity(m_opacity);

    auto color = palette().color(QPalette::WindowText);
    if (underMouse())
    {
      auto background = color;
      background.setAlpha(isDown() ? 76 : 48);
      painter.setPen(Qt::NoPen);
      painter.setBrush(background);
      painter.drawRoundedRect(QRectF{rect()}, 4.0, 4.0);
    }

    color.setAlpha(200);
    painter.setPen(QPen{color, 1.3, Qt::SolidLine, Qt::RoundCap});
    const auto cross = QRectF{rect()}.adjusted(5.0, 5.0, -5.0, -5.0);
    painter.drawLine(cross.topLeft(), cross.bottomRight());
    painter.drawLine(cross.topRight(), cross.bottomLeft());
  }
};

} // namespace

/** One tab. The bar decides what its signals mean. */
class TextureTabBar::TabButton : public QToolButton
{
private:
  TextureTabBar& m_bar;
  TextureTab m_tab;
  CloseButton* m_closeButton;

public:
  TabButton(TextureTabBar& bar, QWidget* parent)
    : QToolButton{parent}
    , m_bar{bar}
    , m_closeButton{new CloseButton{this}}
  {
    setObjectName("TextureTabBar_Tab");
    setCheckable(true);
    // Drawing goes on in the canvas, so it must keep the focus
    setFocusPolicy(Qt::NoFocus);

    connect(this, &QToolButton::clicked, this, [&]() {
      if (const auto index = m_bar.indexOf(this))
      {
        emit m_bar.tabClicked(*index);
      }
    });
    connect(m_closeButton, &QToolButton::clicked, this, [&]() { requestClose(); });
  }

  const TextureTab& tab() const { return m_tab; }

  void setTab(TextureTab tab, const bool current)
  {
    m_tab = std::move(tab);
    auto tabFont = m_bar.font();
    tabFont.setItalic(m_tab.temporary);
    setFont(tabFont);
    setChecked(current);

    const auto name =
      m_tab.name.empty() ? displayName(m_tab) : QString::fromStdString(m_tab.name);
    setText(displayName(m_tab));
    setToolTip(tabToolTip(m_tab));
    setAccessibleName(m_tab.modified ? tr("%1, unsaved changes").arg(name) : name);
    m_closeButton->setToolTip(
      m_tab.draft ? tr("Discard this texture") : tr("Close this tab"));
    m_closeButton->setAccessibleName(tr("Close %1").arg(name));
    updateCloseButton();
    update();
  }

  int naturalWidth() const
  {
    const auto width = TabPadding + (m_tab.modified ? DotSpace : 0)
                       + fontMetrics().horizontalAdvance(text()) + Margin
                       + CloseButtonSize + Margin + 1;
    return std::clamp(width, MinTabWidth, MaxTabWidth);
  }

protected:
  // The bar decides which tab is the current one
  void nextCheckState() override {}

  void enterEvent(QEnterEvent* event) override
  {
    QToolButton::enterEvent(event);
    updateCloseButton();
  }

  void leaveEvent(QEvent* event) override
  {
    QToolButton::leaveEvent(event);
    updateCloseButton();
  }

  void mouseReleaseEvent(QMouseEvent* event) override
  {
    if (event->button() == Qt::MiddleButton)
    {
      if (rect().contains(event->position().toPoint()))
      {
        requestClose();
      }
      return;
    }
    QToolButton::mouseReleaseEvent(event);
  }

  void mouseDoubleClickEvent(QMouseEvent* event) override
  {
    QToolButton::mouseDoubleClickEvent(event);
    if (event->button() == Qt::LeftButton)
    {
      if (const auto index = m_bar.indexOf(this))
      {
        emit m_bar.tabKept(*index);
      }
    }
  }

  void resizeEvent(QResizeEvent* event) override
  {
    QToolButton::resizeEvent(event);
    m_closeButton->move(
      width() - Margin - CloseButtonSize, (height() - CloseButtonSize) / 2);
  }

  void paintEvent(QPaintEvent*) override
  {
    auto painter = QPainter{this};
    painter.setRenderHint(QPainter::Antialiasing);
    // Tabs grow and shrink when they come and go
    painter.setOpacity(std::clamp(double(width()) / MinTabWidth, 0.0, 1.0));

    auto color = palette().color(QPalette::WindowText);
    if (isEnabled() && (isDown() || underMouse()))
    {
      auto background = color;
      background.setAlpha(isDown() ? 48 : 24);
      painter.setPen(Qt::NoPen);
      painter.setBrush(background);
      painter.drawRoundedRect(QRectF{rect()}.adjusted(1.0, 2.0, -1.0, -1.0), 4.0, 4.0);
    }

    color.setAlpha(isChecked() ? 255 : 165);
    // Narrow tabs need the space of the close button for the name while it's hidden
    const auto rightPadding =
      showsCloseButton() ? CloseButtonSize + 2 * Margin : TabPadding;
    auto textRect = rect().adjusted(TabPadding, 0, -rightPadding, 0);
    if (m_tab.modified)
    {
      painter.setPen(Qt::NoPen);
      painter.setBrush(color);
      painter.drawEllipse(
        QRectF{
          double(textRect.left()),
          (height() - DotSize) / 2.0,
          double(DotSize),
          double(DotSize)});
      textRect.adjust(DotSpace, 0, 0, 0);
    }
    if (textRect.width() > 0)
    {
      painter.setPen(color);
      painter.drawText(
        textRect,
        Qt::AlignLeft | Qt::AlignVCenter,
        fontMetrics().elidedText(text(), Qt::ElideMiddle, textRect.width()));
    }
  }

private:
  bool showsCloseButton() const { return isChecked() || underMouse(); }

  void updateCloseButton()
  {
    m_closeButton->setShown(showsCloseButton());
    update();
  }

  void requestClose()
  {
    if (const auto index = m_bar.indexOf(this))
    {
      emit m_bar.tabCloseRequested(*index);
    }
  }
};

TextureTabBar::TextureTabBar(QWidget* parent)
  : QWidget{parent}
  , m_strip{new QWidget{this}}
  , m_animationTimer{new QTimer{this}}
{
  setFixedHeight(BarHeight);
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

  m_strip->setObjectName("TextureTabBar_Strip");
  m_strip->installEventFilter(this);

  m_newButton = createBitmapButton("Add.svg", tr("Create or import a texture"), this);
  m_newButton->setObjectName("TextureTabBar_New");
  m_newButton->setAccessibleName(m_newButton->toolTip());
  m_newButton->setFixedSize(ButtonWidth, ButtonHeight);
  m_newButton->setFocusPolicy(Qt::NoFocus);
  m_newButton->setAutoRaise(true);
  connect(m_newButton, &QToolButton::clicked, this, &TextureTabBar::newTabClicked);

  m_lockButton = new PaintToggleButton{
    "Lock_off.svg",
    tr("Keep showing this texture when something else is selected"),
    this};
  m_lockButton->setObjectName("TextureTabBar_Lock");
  connect(m_lockButton, &QToolButton::toggled, this, [&](const bool checked) {
    m_lockButton->setIcon(loadSVGIcon(checked ? "Lock_on.svg" : "Lock_off.svg"));
    emit lockToggled(checked);
  });

  m_animationTimer->setInterval(8);
  m_animationTimer->setTimerType(Qt::PreciseTimer);
  connect(m_animationTimer, &QTimer::timeout, this, &TextureTabBar::animate);
  placeWidgets();
}

void TextureTabBar::setTabs(
  std::vector<TextureTab> tabs, const std::optional<size_t> current)
{
  if (tabs == m_tabs && current == m_current)
  {
    return;
  }

  m_tabs = std::move(tabs);
  m_current = current;

  auto oldItems = std::exchange(m_items, {});
  for (size_t i = 0; i < m_tabs.size(); ++i)
  {
    const auto& tab = m_tabs[i];
    // A tab that is still closing opens again
    const auto it = std::ranges::find_if(oldItems, [&](const auto& item) {
      return item.button && item.button->tab().name == tab.name;
    });

    auto item = it != oldItems.end() ? *it : Item{createButton()};
    if (it != oldItems.end())
    {
      it->button = nullptr;
    }
    item.closing = false;
    item.button->setEnabled(true);
    item.button->setTab(tab, m_current == i);
    m_items.push_back(item);
  }

  // The other tabs close where they are
  for (size_t i = 0; i < oldItems.size(); ++i)
  {
    if (auto item = oldItems[i]; item.button)
    {
      item.closing = true;
      item.button->setEnabled(false);
      m_items.insert(
        std::next(m_items.begin(), std::ptrdiff_t(std::min(i, m_items.size()))), item);
    }
  }

  updateTargets();
  showCurrentTab();
  startAnimation();
}

const std::vector<TextureTab>& TextureTabBar::tabs() const
{
  return m_tabs;
}

std::optional<size_t> TextureTabBar::current() const
{
  return m_current;
}

bool TextureTabBar::locked() const
{
  return m_lockButton->isChecked();
}

void TextureTabBar::setLocked(const bool locked)
{
  m_lockButton->setChecked(locked);
}

QSize TextureTabBar::sizeHint() const
{
  return {400, BarHeight};
}

QSize TextureTabBar::minimumSizeHint() const
{
  return {MinTabWidth + 2 * ButtonWidth + 3 * Margin, BarHeight};
}

bool TextureTabBar::eventFilter(QObject* object, QEvent* event)
{
  if (object == m_strip && event->type() == QEvent::Paint)
  {
    paintUnderline();
  }
  return QWidget::eventFilter(object, event);
}

void TextureTabBar::resizeEvent(QResizeEvent* event)
{
  QWidget::resizeEvent(event);
  updateTargets();
  showCurrentTab();
  // The tabs must follow the edge of the pane while it's dragged
  finishAnimation();
}

void TextureTabBar::wheelEvent(QWheelEvent* event)
{
  const auto pixels = event->pixelDelta();
  const auto angle = event->angleDelta();
  const auto larger = [](const QPoint& delta) {
    return std::abs(delta.x()) > std::abs(delta.y()) ? delta.x() : delta.y();
  };

  if (!pixels.isNull())
  {
    // The tabs must stay under the fingers
    m_scroll.target -= larger(pixels);
    clampScroll();
    m_scroll.current = m_scroll.target;
    m_scroll.velocity = 0.0;
    placeWidgets();
  }
  else
  {
    m_scroll.target -= larger(angle) / 2.0;
    clampScroll();
    startAnimation();
  }
  event->accept();
}

TextureTabBar::TabButton* TextureTabBar::createButton()
{
  auto* button = new TabButton{*this, m_strip};
  button->setGeometry(0, 0, 0, BarHeight - UnderlineHeight);
  button->show();
  return button;
}

/** Returns nothing if the tab is closing. */
std::optional<size_t> TextureTabBar::indexOf(const TabButton* button) const
{
  auto index = size_t(0);
  for (const auto& item : m_items)
  {
    if (!item.closing)
    {
      if (item.button == button)
      {
        return index;
      }
      ++index;
    }
  }
  return std::nullopt;
}

/** The space for the tabs beside the buttons that are always visible. */
int TextureTabBar::availableWidth() const
{
  return std::max(0, width() - 2 * ButtonWidth - 3 * Margin);
}

/** The width of all tabs once they are in their places. */
double TextureTabBar::contentWidth() const
{
  auto result = 0.0;
  for (const auto& item : m_items)
  {
    result += item.targetWidth;
  }
  return result;
}

void TextureTabBar::updateTargets()
{
  // The widest tabs shrink first
  const auto widthWithLimit = [&](const int limit) {
    auto result = 0;
    for (const auto& item : m_items)
    {
      result += item.closing ? 0 : std::min(item.button->naturalWidth(), limit);
    }
    return result;
  };

  auto limit = MaxTabWidth;
  while (limit > MinTabWidth && widthWithLimit(limit) > availableWidth())
  {
    --limit;
  }

  const auto hadUnderline = std::exchange(m_underlineVisible, false);
  auto x = 0.0;
  for (auto& item : m_items)
  {
    item.targetWidth = item.closing ? 0.0 : std::min(item.button->naturalWidth(), limit);
    if (!item.closing && indexOf(item.button) == m_current)
    {
      m_underlineX.target = x;
      m_underlineWidth.target = item.targetWidth;
      m_underlineVisible = true;
    }
    x += item.targetWidth;
  }

  if (m_underlineVisible && !hadUnderline)
  {
    // There is no other tab from which it could come
    m_underlineX = {m_underlineX.target, 0.0, m_underlineX.target};
    m_underlineWidth = {0.0, 0.0, m_underlineWidth.target};
  }
}

void TextureTabBar::showCurrentTab()
{
  if (m_underlineVisible)
  {
    const auto left = m_underlineX.target;
    const auto right = left + m_underlineWidth.target;
    m_scroll.target = std::min(std::max(m_scroll.target, right - availableWidth()), left);
  }
  clampScroll();
}

void TextureTabBar::clampScroll()
{
  m_scroll.target =
    std::clamp(m_scroll.target, 0.0, std::max(0.0, contentWidth() - availableWidth()));
}

void TextureTabBar::placeWidgets()
{
  // Rounding the edges and not the widths keeps the tabs together
  auto x = -m_scroll.current;
  for (auto& item : m_items)
  {
    const auto left = int(std::lround(x));
    x += item.width;
    item.button->setGeometry(
      left, 0, int(std::lround(x)) - left, BarHeight - UnderlineHeight);
  }

  const auto stripWidth = std::clamp(int(std::lround(x)), 0, availableWidth());
  const auto buttonY = (BarHeight - ButtonHeight) / 2;
  m_strip->setGeometry(Margin, 0, stripWidth, BarHeight);
  m_newButton->move(Margin + stripWidth, buttonY);
  m_lockButton->move(width() - Margin - ButtonWidth, buttonY);
  m_strip->update();
}

void TextureTabBar::removeClosedItems()
{
  std::erase_if(m_items, [](const auto& item) {
    const auto isClosed = item.closing && item.width < 0.5;
    if (isClosed)
    {
      // It can be the one that sent the signal which is being handled
      item.button->hide();
      item.button->deleteLater();
    }
    return isClosed;
  });
}

void TextureTabBar::paintUnderline()
{
  if (m_underlineVisible)
  {
    auto painter = QPainter{m_strip};
    painter.fillRect(
      QRectF{
        m_underlineX.current - m_scroll.current + 1.0,
        double(BarHeight - UnderlineHeight),
        std::max(0.0, m_underlineWidth.current - 2.0),
        double(UnderlineHeight)},
      palette().color(QPalette::Highlight));
  }
}

void TextureTabBar::startAnimation()
{
  if (!animationsEnabled(*this))
  {
    finishAnimation();
  }
  else if (!m_animationTimer->isActive())
  {
    m_animationClock.start();
    m_animationTimer->start();
  }
}

void TextureTabBar::finishAnimation()
{
  m_animationTimer->stop();
  for (auto& item : m_items)
  {
    item.width = item.targetWidth;
    item.velocity = 0.0;
  }
  for (auto* value : {&m_scroll, &m_underlineX, &m_underlineWidth})
  {
    value->current = value->target;
    value->velocity = 0.0;
  }
  removeClosedItems();
  placeWidgets();
}

void TextureTabBar::animate()
{
  const auto seconds = double(m_animationClock.nsecsElapsed()) / 1e9;
  m_animationClock.restart();

  auto moving = false;
  const auto move = [&](double& value, double& velocity, const double target) {
    moveOnSpring(value, velocity, target, seconds);
    moving = moving || std::abs(value - target) > 0.25 || std::abs(velocity) > 5.0;
  };

  for (auto& item : m_items)
  {
    move(item.width, item.velocity, item.targetWidth);
  }
  for (auto* value : {&m_scroll, &m_underlineX, &m_underlineWidth})
  {
    move(value->current, value->velocity, value->target);
  }

  if (moving)
  {
    placeWidgets();
  }
  else
  {
    finishAnimation();
  }
}

} // namespace tb::ui
