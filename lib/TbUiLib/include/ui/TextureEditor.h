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

#include <QColor>
#include <QWidget>

#include "base/NotifierConnection.h"

#include <string>

class QLabel;
class QPoint;
class QStackedLayout;
class QToolButton;

namespace tb::paint
{
class PaintDocument;
} // namespace tb::paint

namespace tb::ui
{
class ColorButton;
class MapDocument;
class PaintCanvas;
class PaintSession;

/**
 * The pane in which the current material's texture is edited.
 *
 * Reading a texture takes time, so the pane only follows the current material while it's
 * visible.
 */
class TextureEditor : public QWidget
{
  Q_OBJECT
private:
  MapDocument& m_document;
  PaintSession& m_paintSession;

  // Empty if no texture is shown
  std::string m_materialName;

  QColor m_color = Qt::white;

  QWidget* m_header = nullptr;
  QLabel* m_nameLabel = nullptr;
  ColorButton* m_colorButton = nullptr;
  QToolButton* m_zoomButton = nullptr;
  PaintCanvas* m_canvas = nullptr;
  QLabel* m_messageLabel = nullptr;
  QStackedLayout* m_contentLayout = nullptr;

  NotifierConnection m_notifierConnection;

public:
  /** The map document and the paint session must outlive this pane. */
  TextureEditor(
    MapDocument& document, PaintSession& paintSession, QWidget* parent = nullptr);

  const std::string& materialName() const;
  PaintCanvas& canvas();

  void setColor(const QColor& color);

  bool canUndo() const;
  bool canRedo() const;

  /** Undoes the last step, or cancels the current stroke. */
  void undo();
  void redo();

  QByteArray saveState() const;
  bool restoreState(const QByteArray& state);

signals:
  void undoStateChanged();

protected:
  void showEvent(QShowEvent* event) override;

private:
  void createGui();
  void connectObservers();

  const paint::PaintDocument* paintDocument() const;

  void updateMaterial();
  void closeMaterial();
  void showMessage(const QString& message);
  void updateName();
  void updateZoom();

  void startStroke(const QPoint& pixel);
  void continueStroke(const QPoint& from, const QPoint& to);
  void finishStroke();
  void cancelStroke();
};

} // namespace tb::ui
