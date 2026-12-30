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

#include "paint/AnimationSettings.h"

#include <cstddef>
#include <optional>

class QDoubleSpinBox;
class QScrollArea;
class QToolButton;

namespace tb::paint
{
class PaintDocument;
}

namespace tb::ui
{
class PaintFrameList;

/**
 * The frames of a texture with the controls for how it's animated. Like the list, it only
 * reports what the user wants to do.
 */
class AnimationPanel : public QWidget
{
  Q_OBJECT
private:
  const paint::PaintDocument* m_document = nullptr;
  size_t m_currentFrame = 0;
  bool m_playing = false;

  // The value that was changed last, as long as further changes belong to the same step
  QDoubleSpinBox* m_changedValue = nullptr;

  PaintFrameList* m_list = nullptr;
  QScrollArea* m_scrollArea = nullptr;
  QToolButton* m_addButton = nullptr;
  QToolButton* m_duplicateButton = nullptr;
  QToolButton* m_removeButton = nullptr;
  QToolButton* m_removeAnimationButton = nullptr;
  QToolButton* m_playButton = nullptr;
  QDoubleSpinBox* m_speed = nullptr;
  QDoubleSpinBox* m_scrollX = nullptr;
  QDoubleSpinBox* m_scrollY = nullptr;
  QDoubleSpinBox* m_glow = nullptr;

public:
  explicit AnimationPanel(QWidget* parent = nullptr);

  PaintFrameList& list();

  /** See PaintFrameList::setDocument. */
  void setDocument(const paint::PaintDocument* document, size_t currentFrame);

  void setPlaying(bool playing);

  /** How many frames fit into the image that contains all of them. */
  static size_t maxFrameCount(const paint::PaintDocument& document);

  /** Whether there is anything to see when the animation plays. */
  static bool canPlay(const paint::PaintDocument& document);

signals:
  void frameAdded();
  void playClicked();
  void animationRemoved();

  /** The change replaces the previous one if the user is still changing the same value.
   */
  void settingsChanged(
    const tb::paint::AnimationSettings& settings, bool replacesPrevious);

protected:
  bool event(QEvent* event) override;
  void resizeEvent(QResizeEvent* event) override;

private:
  void createGui();
  QDoubleSpinBox* createValue(
    const char* objectName,
    const QString& name,
    const QString& toolTip,
    double min,
    double max,
    double paint::AnimationSettings::* setting);
  void updateListHeight();
  void updateControls();
};

} // namespace tb::ui
