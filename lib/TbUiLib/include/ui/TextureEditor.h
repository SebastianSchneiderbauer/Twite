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

#include "base/Color.h"
#include "base/NotifierConnection.h"
#include "ui/NewTextureForm.h"
#include "ui/PaintToolBar.h"

#include <optional>
#include <string>
#include <vector>

class QLabel;
class QScrollArea;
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
class ColorTable;
class MapDocument;
class PaintCanvas;
class PaintSession;
class SlidePanel;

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

  // Says why the texture can't be saved, or empty if it can be
  QString m_saveError;

  QColor m_color = Qt::white;

  // The colours of the texture when it was opened, and those that were used since
  std::vector<QColor> m_colors;

  // The tool of the current stroke, which can differ from the selected tool
  std::optional<PaintTool> m_strokeTool;
  bool m_strokeUsedColor = false;
  QColor m_colorBeforeStroke;

  // The eyedropper gives way to this tool after picking a colour
  PaintTool m_previousTool = PaintTool::Pencil;

  QWidget* m_header = nullptr;
  QLabel* m_nameLabel = nullptr;
  QToolButton* m_forkButton = nullptr;
  PaintToolBar* m_toolBar = nullptr;
  ColorButton* m_colorButton = nullptr;
  QToolButton* m_zoomButton = nullptr;
  NewTextureForm* m_newTextureForm = nullptr;
  SlidePanel* m_newTexturePanel = nullptr;
  PaintCanvas* m_canvas = nullptr;
  QWidget* m_messagePanel = nullptr;
  QLabel* m_messageLabel = nullptr;
  ColorTable* m_colorTable = nullptr;
  QScrollArea* m_palettePanel = nullptr;
  QStackedLayout* m_contentLayout = nullptr;

  NotifierConnection m_notifierConnection;

public:
  /** The map document and the paint session must outlive this pane. */
  TextureEditor(
    MapDocument& document, PaintSession& paintSession, QWidget* parent = nullptr);

  const std::string& materialName() const;
  PaintCanvas& canvas();

  const QColor& color() const;
  void setColor(const QColor& color);

  PaintTool tool() const;
  void setTool(PaintTool tool);

  bool canUndo() const;
  bool canRedo() const;

  /** Undoes the last step, or cancels the current stroke. */
  void undo();
  void redo();

  bool canFork() const;

  /** Asks for the name of a copy of the texture. */
  void startFork();

  /** Asks for the name and the size of a new texture. */
  void startNew();

  QByteArray saveState() const;
  bool restoreState(const QByteArray& state);

signals:
  void undoStateChanged();

protected:
  void showEvent(QShowEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;

private:
  void createGui();
  void connectObservers();

  const paint::PaintDocument* paintDocument() const;

  void updateMaterial();
  void closeMaterial();
  void showMessage(const QString& message);
  void updateName();
  void updateZoom();
  void updatePalette();
  void updatePaletteSelection();

  bool materialExists(const std::string& materialName) const;

  void startForm(NewTextureForm::Mode mode, const std::string& materialName);
  void updateFormFaces();
  void updateFormMessage();
  void createTexture();
  void closeForm();

  void startStroke(const QPoint& pixel);
  void continueStroke(const QPoint& from, const QPoint& to);
  void finishStroke();
  void cancelStroke();

  RgbaB strokeColor() const;
  bool pickColor(const QPoint& pixel);
};

} // namespace tb::ui
