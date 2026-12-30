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

#include "ui/AnimationPanel.h"

#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLocale>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>
#include <QWheelEvent>

#include "paint/PaintDocument.h"
#include "ui/BitmapButton.h"
#include "ui/CrossFade.h"
#include "ui/GodotMaterial.h"
#include "ui/ImageUtils.h"
#include "ui/PaintFrameList.h"
#include "ui/ViewConstants.h"

#include <algorithm>
#include <functional>
#include <utility>

namespace tb::ui
{
namespace
{

constexpr auto MaxScrollSpeed = 4096.0;

class ValueSpinBox : public QDoubleSpinBox
{
private:
  std::function<void()> m_onFinished;

public:
  /** The function is called when the user confirms the value or leaves it. */
  explicit ValueSpinBox(std::function<void()> onFinished)
    : m_onFinished{std::move(onFinished)}
  {
    setDecimals(2);
    // Typing 12 must not set the value to 1 first
    setKeyboardTracking(false);
    setMinimumWidth(50);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
  }

  /** Most values are whole numbers. */
  QString textFromValue(const double value) const override
  {
    return locale().toString(value, 'g', 8);
  }

protected:
  void keyPressEvent(QKeyEvent* event) override
  {
    const auto key = event->key();
    QDoubleSpinBox::keyPressEvent(event);
    if (key == Qt::Key_Return || key == Qt::Key_Enter || key == Qt::Key_Escape)
    {
      event->accept();
      m_onFinished();
    }
  }

  void wheelEvent(QWheelEvent* event) override
  {
    // Otherwise, scrolling past the field would change the texture
    if (hasFocus())
    {
      QDoubleSpinBox::wheelEvent(event);
    }
    else
    {
      event->ignore();
    }
  }
};

} // namespace

AnimationPanel::AnimationPanel(QWidget* parent)
  : QWidget{parent}
{
  createGui();
}

PaintFrameList& AnimationPanel::list()
{
  return *m_list;
}

void AnimationPanel::setDocument(
  const paint::PaintDocument* document, const size_t currentFrame)
{
  const auto currentFrameChanged =
    document != m_document || currentFrame != m_currentFrame;
  if (document != m_document)
  {
    m_changedValue = nullptr;
  }
  m_document = document;
  m_currentFrame = currentFrame;
  m_list->setDocument(document, currentFrame);

  if (m_document)
  {
    updateListHeight();
    if (currentFrameChanged)
    {
      // The list must have its new size
      m_scrollArea->widget()->resize(
        std::max(m_list->minimumWidth(), m_scrollArea->viewport()->width()),
        m_list->height());
      m_scrollArea->ensureVisible(
        m_list->cellCenter(currentFrame), 0, PaintFrameList::CellWidth, 0);
    }
    updateControls();
  }
}

void AnimationPanel::setPlaying(const bool playing)
{
  if (playing != m_playing)
  {
    m_playing = playing;
    crossFade(*m_playButton, m_playButton->rect());
    m_playButton->setIcon(loadSVGIcon(m_playing ? "PaintStop.svg" : "PaintPlay.svg"));
    m_playButton->setToolTip(
      m_playing ? tr("Stop (Return)") : tr("Play here and in the map (Return)"));
  }
}

size_t AnimationPanel::maxFrameCount(const paint::PaintDocument& document)
{
  return size_t(std::max(1, MaxStripWidth / document.width()));
}

bool AnimationPanel::canPlay(const paint::PaintDocument& document)
{
  const auto& animation = document.animation();
  return animation
         && (document.frameCount() > 1 || animation->scrollX != 0.0 || animation->scrollY != 0.0);
}

bool AnimationPanel::event(QEvent* event)
{
  if (event->type() == QEvent::ShortcutOverride)
  {
    // Otherwise, the arrow keys would move objects in the map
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

void AnimationPanel::resizeEvent(QResizeEvent* event)
{
  QWidget::resizeEvent(event);
  updateListHeight();
}

void AnimationPanel::createGui()
{
  // The controls must not widen the pane
  setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

  m_list = new PaintFrameList{};

  m_scrollArea = new QScrollArea{};
  m_scrollArea->setWidget(m_list);
  m_scrollArea->setWidgetResizable(true);
  m_scrollArea->setFrameShape(QFrame::NoFrame);
  m_scrollArea->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  m_scrollArea->setFocusPolicy(Qt::NoFocus);
  const auto createButton = [](const char* objectName, const char* iconName) {
    auto* button = createBitmapButton(iconName, "");
    button->setObjectName(objectName);
    button->setFocusPolicy(Qt::TabFocus);
    return button;
  };
  m_addButton = createButton("AnimationPanel_Add", "Add.svg");
  m_addButton->setAccessibleName(tr("Add a frame"));
  m_duplicateButton = createButton("AnimationPanel_Duplicate", "PaintDuplicate.svg");
  m_duplicateButton->setAccessibleName(tr("Duplicate this frame"));
  m_removeButton = createButton("AnimationPanel_Remove", "Remove.svg");
  m_removeButton->setAccessibleName(tr("Remove this frame"));
  m_removeButton->setToolTip(tr("Remove this frame"));
  m_playButton = createButton("AnimationPanel_Play", "PaintPlay.svg");
  m_playButton->setAccessibleName(tr("Play"));
  m_playButton->setToolTip(tr("Play here and in the map (Return)"));

  m_removeAnimationButton = new QToolButton{};
  m_removeAnimationButton->setObjectName("AnimationPanel_RemoveAnimation");
  m_removeAnimationButton->setText(tr("Remove Animation"));
  m_removeAnimationButton->setToolTip(
    tr("Keep only the first frame, as a normal texture"));
  m_removeAnimationButton->setAutoRaise(true);
  m_removeAnimationButton->setFocusPolicy(Qt::TabFocus);

  using Settings = paint::AnimationSettings;
  m_speed = createValue(
    "AnimationPanel_Speed",
    tr("Speed"),
    tr("Frames per second"),
    0.1,
    120.0,
    &Settings::framesPerSecond);
  m_speed->setSuffix(tr(" fps"));

  m_scrollX = createValue(
    "AnimationPanel_ScrollX",
    tr("Scroll to the right"),
    tr(
      "Pixels per second that the texture moves to the right.\nNegative values move it "
      "to the left."),
    -MaxScrollSpeed,
    MaxScrollSpeed,
    &Settings::scrollX);
  m_scrollY = createValue(
    "AnimationPanel_ScrollY",
    tr("Scroll down"),
    tr("Pixels per second that the texture moves down.\nNegative values move it up."),
    -MaxScrollSpeed,
    MaxScrollSpeed,
    &Settings::scrollY);
  m_scrollX->setPrefix(QStringLiteral("\u2192 "));
  m_scrollY->setPrefix(QStringLiteral("\u2193 "));

  m_glow = createValue(
    "AnimationPanel_Glow",
    tr("Glow"),
    tr("How much light the texture gives off in the game, or 0 for normal light"),
    0.0,
    100.0,
    &Settings::glow);
  m_glow->setSingleStep(0.1);
  m_glow->setPrefix(tr("Glow "));

  const auto createRow = []() {
    auto* layout = new QHBoxLayout{};
    layout->setContentsMargins(
      LayoutConstants::WideHMargin, 0, LayoutConstants::WideHMargin, 0);
    layout->setSpacing(LayoutConstants::WideHMargin);
    return layout;
  };

  auto* frameLayout = createRow();
  frameLayout->addWidget(m_addButton);
  frameLayout->addWidget(m_duplicateButton);
  frameLayout->addWidget(m_removeButton);
  frameLayout->addWidget(m_playButton);
  frameLayout->addStretch(1);
  frameLayout->addWidget(m_removeAnimationButton);

  auto* valueLayout = createRow();
  for (auto* value : {m_speed, m_scrollX, m_scrollY, m_glow})
  {
    valueLayout->addWidget(value, 1);
  }

  auto* layout = new QVBoxLayout{};
  layout->setContentsMargins(0, 0, 0, LayoutConstants::WideVMargin);
  layout->setSpacing(LayoutConstants::MediumVMargin);
  layout->addWidget(m_scrollArea);
  layout->addLayout(frameLayout);
  layout->addLayout(valueLayout);
  setLayout(layout);
  updateListHeight();

  connect(m_list, &PaintFrameList::dragged, this, [&](const auto x) {
    m_scrollArea->ensureVisible(x, 0, PaintFrameList::CellWidth / 2, 0);
  });
  connect(m_addButton, &QToolButton::clicked, this, &AnimationPanel::frameAdded);
  connect(m_duplicateButton, &QToolButton::clicked, this, [&]() {
    emit m_list->frameDuplicated(m_currentFrame);
  });
  connect(m_removeButton, &QToolButton::clicked, this, [&]() {
    emit m_list->frameRemoved(m_currentFrame);
  });
  connect(m_playButton, &QToolButton::clicked, this, &AnimationPanel::playClicked);
  connect(
    m_removeAnimationButton,
    &QToolButton::clicked,
    this,
    &AnimationPanel::animationRemoved);
}

QDoubleSpinBox* AnimationPanel::createValue(
  const char* objectName,
  const QString& name,
  const QString& toolTip,
  const double min,
  const double max,
  double paint::AnimationSettings::* setting)
{
  auto* result = new ValueSpinBox{[&]() { emit m_list->finished(); }};
  result->setObjectName(objectName);
  result->setAccessibleName(name);
  result->setToolTip(toolTip);
  result->setRange(min, max);
  connect(
    result,
    &QDoubleSpinBox::valueChanged,
    this,
    [this, result, setting](const auto value) {
      // The other values can be more precise than what the fields show
      auto settings = m_document->animation().value_or(paint::AnimationSettings{});
      settings.*setting = value;
      const auto replacesPrevious = m_changedValue == result;
      m_changedValue = result;
      emit settingsChanged(settings, replacesPrevious);
    });
  connect(result, &QDoubleSpinBox::editingFinished, this, [this]() {
    m_changedValue = nullptr;
  });
  return result;
}

/** Some systems have scroll bars that need their own space. */
void AnimationPanel::updateListHeight()
{
  const auto needsSpace =
    m_list->minimumWidth() > width()
    && style()->styleHint(QStyle::SH_ScrollBar_Transient, nullptr, m_scrollArea) == 0;
  m_scrollArea->setFixedHeight(
    PaintFrameList::CellHeight
    + (needsSpace ? style()->pixelMetric(QStyle::PM_ScrollBarExtent) : 0));
}

void AnimationPanel::updateControls()
{
  const auto frameCount = m_document->frameCount();
  const auto maxCount = maxFrameCount(*m_document);
  const auto canAdd = frameCount < maxCount;
  const auto fullMessage =
    tr(
      "All frames together can be at most %1 pixels wide, which is %2 frames of this "
      "texture")
      .arg(MaxStripWidth)
      .arg(maxCount);
  m_addButton->setEnabled(canAdd);
  m_addButton->setToolTip(canAdd ? tr("Add an empty frame after this one") : fullMessage);
  m_duplicateButton->setEnabled(canAdd);
  m_duplicateButton->setToolTip(canAdd ? tr("Duplicate this frame") : fullMessage);
  m_removeButton->setEnabled(frameCount > 1);
  m_playButton->setEnabled(canPlay(*m_document));
  m_removeAnimationButton->setEnabled(m_document->animation().has_value());

  const auto settings = m_document->animation().value_or(paint::AnimationSettings{});
  for (const auto& [field, value] :
       {std::pair{m_speed, settings.framesPerSecond},
        std::pair{m_scrollX, settings.scrollX},
        std::pair{m_scrollY, settings.scrollY},
        std::pair{m_glow, settings.glow}})
  {
    const auto blocker = QSignalBlocker{field};
    field->setValue(value);
  }
}

} // namespace tb::ui
