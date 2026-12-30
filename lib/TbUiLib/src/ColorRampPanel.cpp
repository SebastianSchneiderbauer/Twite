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

#include "ui/ColorRampPanel.h"

#include <QColor>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QVBoxLayout>

#include "ui/ColorButton.h"
#include "ui/ViewConstants.h"

#include <algorithm>
#include <functional>
#include <tuple>
#include <utility>

namespace tb::ui
{
namespace
{

constexpr auto StripHeight = 22;
constexpr auto MaxStripWidth = 400;
constexpr auto MinWidthWithTexts = 330;

RgbaB toRgba(const QColor& color)
{
  return RgbaB{
    uint8_t(color.red()), uint8_t(color.green()), uint8_t(color.blue()), uint8_t(255)};
}

QColor toQColor(const RgbaB& color)
{
  return {
    color.get<ColorChannel::r>(),
    color.get<ColorChannel::g>(),
    color.get<ColorChannel::b>()};
}

QSlider* createSlider(const QString& objectName, const QString& name)
{
  auto* result = new QSlider{Qt::Horizontal};
  result->setObjectName(objectName);
  result->setAccessibleName(name);
  result->setFocusPolicy(Qt::TabFocus);
  result->setMinimumWidth(40);
  result->setMaximumWidth(140);
  return result;
}

QLabel* createValueLabel(const QString& longestText)
{
  auto* result = new QLabel{};
  result->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  result->setFixedWidth(QFontMetrics{result->font()}.horizontalAdvance(longestText) + 4);
  return result;
}

} // namespace

/** Shows the shades side by side. A click chooses one. */
class ColorRampStrip : public QWidget
{
private:
  std::vector<RgbaB> m_colors;
  std::function<void(const QColor&)> m_onClick;

public:
  explicit ColorRampStrip(std::function<void(const QColor&)> onClick)
    : m_onClick{std::move(onClick)}
  {
    setObjectName("ColorRampPanel_Strip");
    setToolTip(tr("Click on a shade to draw with it"));
    setFixedHeight(StripHeight);
    setMinimumWidth(60);
    setMaximumWidth(MaxStripWidth);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  }

  void setColors(std::vector<RgbaB> colors)
  {
    m_colors = std::move(colors);
    update();
  }

protected:
  void paintEvent(QPaintEvent*) override
  {
    auto clip = QPainterPath{};
    clip.addRoundedRect(QRectF{rect()}, 4.0, 4.0);

    auto painter = QPainter{this};
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setClipPath(clip);
    const auto count = int(m_colors.size());
    for (auto i = 0; i < count; ++i)
    {
      const auto left = width() * i / count;
      const auto right = width() * (i + 1) / count;
      painter.fillRect(left, 0, right - left, height(), toQColor(m_colors[size_t(i)]));
    }
  }

  void mouseReleaseEvent(QMouseEvent* event) override
  {
    if (event->button() == Qt::LeftButton && rect().contains(event->pos()))
    {
      const auto index = event->pos().x() * int(m_colors.size()) / width();
      m_onClick(toQColor(m_colors[size_t(index)]));
    }
  }
};

ColorRampPanel::ColorRampPanel(QWidget* parent)
  : QWidget{parent}
{
  createGui();
  updateControls();
}

const paint::RampSettings& ColorRampPanel::settings() const
{
  return m_settings;
}

void ColorRampPanel::setSettings(const paint::RampSettings& settings)
{
  using paint::RampSettings;
  m_settings = settings;
  m_settings.count =
    std::clamp(settings.count, RampSettings::MinCount, RampSettings::MaxCount);
  m_settings.hueShift =
    std::clamp(settings.hueShift, -RampSettings::MaxHueShift, RampSettings::MaxHueShift);
  updateControls();
}

void ColorRampPanel::setMiddle(const QColor& color)
{
  std::tie(m_settings.from, m_settings.to) = paint::suggestRampEnds(toRgba(color));
  updateControls();
}

bool ColorRampPanel::event(QEvent* event)
{
  if (event->type() == QEvent::ShortcutOverride)
  {
    // Otherwise, the arrow keys would move objects in the map instead of the slider
    const auto* keyEvent = static_cast<QKeyEvent*>(event);
    if (!(keyEvent->modifiers()
          & (Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier)))
    {
      event->accept();
      return true;
    }
  }
  return QWidget::event(event);
}

void ColorRampPanel::resizeEvent(QResizeEvent* event)
{
  QWidget::resizeEvent(event);
  m_countText->setVisible(width() >= MinWidthWithTexts);
  m_hueText->setVisible(width() >= MinWidthWithTexts);
}

void ColorRampPanel::createGui()
{
  // The panel must not widen the pane
  setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);

  m_fromButton = new ColorButton{};
  m_fromButton->setObjectName("ColorRampPanel_From");
  m_fromButton->setToolTip(tr("First color"));
  m_toButton = new ColorButton{};
  m_toButton->setObjectName("ColorRampPanel_To");
  m_toButton->setToolTip(tr("Last color"));
  for (auto* button : {m_fromButton, m_toButton})
  {
    button->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);
  }
  m_strip = new ColorRampStrip{[this](const auto& color) { emit colorClicked(color); }};

  auto* colorLayout = new QHBoxLayout{};
  colorLayout->setSpacing(LayoutConstants::MediumHMargin);
  colorLayout->addWidget(m_fromButton);
  colorLayout->addWidget(m_strip, 1);
  colorLayout->addWidget(m_toButton);
  colorLayout->addStretch(0);

  using paint::RampSettings;
  m_countSlider = createSlider("ColorRampPanel_Count", tr("Shades"));
  m_countSlider->setToolTip(tr("Number of shades"));
  m_countSlider->setRange(RampSettings::MinCount, RampSettings::MaxCount);
  m_countSlider->setPageStep(2);
  m_countLabel = createValueLabel(QString::number(RampSettings::MaxCount));

  m_hueSlider = createSlider("ColorRampPanel_HueShift", tr("Hue shift"));
  m_hueSlider->setToolTip(tr("Turn the hue of the shades in the middle"));
  m_hueSlider->setRange(-RampSettings::MaxHueShift, RampSettings::MaxHueShift);
  m_hueSlider->setPageStep(10);
  m_hueLabel = createValueLabel(tr("%1\u00b0").arg(-RampSettings::MaxHueShift));

  m_countText = new QLabel{tr("Shades")};
  m_hueText = new QLabel{tr("Hue shift")};
  m_countText->hide();
  m_hueText->hide();

  auto* sliderLayout = new QHBoxLayout{};
  sliderLayout->setSpacing(LayoutConstants::MediumHMargin);
  sliderLayout->addWidget(m_countText);
  sliderLayout->addWidget(m_countSlider, 1);
  sliderLayout->addWidget(m_countLabel);
  sliderLayout->addWidget(m_hueText);
  sliderLayout->addWidget(m_hueSlider, 1);
  sliderLayout->addWidget(m_hueLabel);
  sliderLayout->addStretch(0);

  auto* middleButton = new QPushButton{tr("From Color")};
  middleButton->setObjectName("ColorRampPanel_Middle");
  middleButton->setToolTip(tr("Use a dark and a light shade of the current color"));
  auto* addButton = new QPushButton{tr("Add to Palette")};
  addButton->setObjectName("ColorRampPanel_Add");
  for (auto* button : {middleButton, addButton})
  {
    button->setFocusPolicy(Qt::TabFocus);
  }

  auto* buttonLayout = new QHBoxLayout{};
  buttonLayout->setSpacing(LayoutConstants::MediumHMargin);
  buttonLayout->addWidget(middleButton);
  buttonLayout->addWidget(addButton);
  buttonLayout->addStretch(1);

  auto* layout = new QVBoxLayout{};
  layout->setContentsMargins(
    LayoutConstants::WideHMargin,
    LayoutConstants::MediumVMargin,
    LayoutConstants::WideHMargin,
    LayoutConstants::MediumVMargin);
  layout->setSpacing(LayoutConstants::MediumVMargin);
  layout->addLayout(colorLayout);
  layout->addLayout(sliderLayout);
  layout->addLayout(buttonLayout);
  setLayout(layout);

  connect(
    m_fromButton, &ColorButton::colorChangedByUser, this, [this](const auto& color) {
      m_settings.from = toRgba(color);
      updateControls();
    });
  connect(m_toButton, &ColorButton::colorChangedByUser, this, [this](const auto& color) {
    m_settings.to = toRgba(color);
    updateControls();
  });
  connect(m_countSlider, &QSlider::valueChanged, this, [this](const auto value) {
    m_settings.count = value;
    updateControls();
  });
  connect(m_hueSlider, &QSlider::valueChanged, this, [this](const auto value) {
    m_settings.hueShift = value;
    updateControls();
  });
  connect(middleButton, &QPushButton::clicked, this, &ColorRampPanel::middleRequested);
  connect(addButton, &QPushButton::clicked, this, &ColorRampPanel::addClicked);
}

void ColorRampPanel::updateControls()
{
  const auto countBlocker = QSignalBlocker{m_countSlider};
  const auto hueBlocker = QSignalBlocker{m_hueSlider};
  m_fromButton->setColor(toQColor(m_settings.from));
  m_toButton->setColor(toQColor(m_settings.to));
  m_strip->setColors(paint::makeRamp(m_settings));
  m_countSlider->setValue(m_settings.count);
  m_countLabel->setText(QString::number(m_settings.count));
  m_hueSlider->setValue(m_settings.hueShift);
  m_hueLabel->setText(tr("%1\u00b0").arg(m_settings.hueShift));
}

} // namespace tb::ui
