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
#include <QElapsedTimer>
#include <QWidget>

#include "base/Color.h"
#include "base/NotifierConnection.h"
#include "paint/FreehandStroke.h"
#include "paint/PaintImage.h"
#include "paint/PaintRect.h"
#include "paint/PaintSelection.h"
#include "ui/NewTextureForm.h"
#include "ui/PaintCanvas.h"
#include "ui/PaintToolBar.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

class QLabel;
class QMenu;
class QPoint;
class QScrollArea;
class QStackedLayout;
class QTimer;
class QToolButton;

namespace tb::mdl
{
struct SelectionChange;
} // namespace tb::mdl

namespace tb::paint
{
struct AnimationSettings;
class PaintDocument;
} // namespace tb::paint

namespace tb::ui
{
class AnimationPanel;
class ColorButton;
class ColorRampPanel;
class ColorTable;
class MapDocument;
class ElidedLabel;
class ImportPreview;
class PaintLayerPanel;
class PaintSession;
class PaintToolOptions;
class ResizePanel;
class SlidePanel;
class TextureFileActions;
class TextureTabBar;
enum class ForkTarget;
struct NamedImage;

/**
 * The pane in which textures are edited, one per tab.
 *
 * The pane opens the textures of the selected faces and the current material. Their tabs
 * are temporary, that is, the next selection replaces them unless they were edited or the
 * user keeps them. While the pane is locked, this happens in the background and the same
 * texture stays visible.
 *
 * Reading a texture takes time, so the pane only does this while it's visible, and only
 * reads the texture that it shows.
 */
class TextureEditor : public QWidget
{
  Q_OBJECT
private:
  struct Tab
  {
    // Empty for a tab in which a texture can be created
    std::string materialName;

    // Whether the tab stays open when something else is selected
    bool keep = false;

    // What to return to when the tab is shown again
    std::optional<size_t> activeLayer = std::nullopt;
    size_t currentFrame = 0;
    std::optional<PaintCanvas::ViewState> view = std::nullopt;
  };

  MapDocument& m_document;
  PaintSession& m_paintSession;
  std::unique_ptr<TextureFileActions> m_fileActions;

  std::vector<Tab> m_tabs;
  std::optional<size_t> m_currentTab;

  // Kept if an empty tab is shown. New textures go into the same folder as this one.
  std::string m_lastMaterialName;

  // Empty if no texture is shown
  std::string m_materialName;

  // The suggested name of the image that is being imported
  std::string m_importName;

  // Says why the texture can't be saved, or empty if it can be
  QString m_saveError;

  // The layer and the frame on which strokes are drawn, and their image to find them
  // again after a change
  size_t m_activeLayer = 0;
  size_t m_currentFrame = 0;
  const paint::PaintImage* m_activeImage = nullptr;

  /** Where the animation is while it plays. */
  struct Playback
  {
    double frame = 0.0;
    double scrollX = 0.0;
    double scrollY = 0.0;
  };
  std::optional<Playback> m_playback;
  QTimer* m_playbackTimer = nullptr;
  QElapsedTimer m_playbackClock;

  // Says why the texture can't be animated, or empty if it can be
  QString m_animationError;

  /** A kind of change that is one undo step while the user is still making it. */
  enum class ReplaceableStep
  {
    Opacity,
    Animation,
  };

  // What the last undo step is, if it can be replaced
  std::optional<ReplaceableStep> m_replaceableStep;

  QColor m_color = Qt::white;

  // The colours of the texture when it was opened, and those that were used since
  std::vector<QColor> m_colors;

  // The tool of the current stroke, which can differ from the selected tool. Empty if the
  // stroke doesn't draw because the active layer is hidden.
  std::optional<PaintTool> m_strokeTool;
  bool m_strokeUsedColor = false;
  QPoint m_strokeStart;
  std::optional<paint::FreehandStroke> m_freehandStroke;

  // The other tools only draw within the selection, if there is one
  paint::PaintSelection m_selection;
  paint::PaintMask m_selectionBeforeStroke;
  bool m_hasSelection = false;
  bool m_movesSelection = false;

  // The shift key adds to the selection if it's held when the stroke starts. It only
  // makes the new rectangle a square if it's pressed later.
  bool m_addsToSelection = false;
  bool m_shiftWasReleased = false;

  // Any other change of the document ends moving the selected pixels
  bool m_isEditingSelection = false;

  // To notice when it changes
  paint::PaintRect m_documentBounds;

  QColor m_colorBeforeStroke;

  // The eyedropper gives way to this tool after picking a colour
  PaintTool m_previousTool = PaintTool::Pencil;

  TextureTabBar* m_tabBar = nullptr;
  QWidget* m_header = nullptr;
  ElidedLabel* m_nameLabel = nullptr;
  QToolButton* m_forkButton = nullptr;
  QMenu* m_forkMenu = nullptr;
  QToolButton* m_layersButton = nullptr;
  QToolButton* m_animateButton = nullptr;
  PaintToolBar* m_toolBar = nullptr;
  PaintToolOptions* m_toolOptions = nullptr;
  ResizePanel* m_resizePanel = nullptr;
  QStackedLayout* m_optionsLayout = nullptr;
  ColorButton* m_colorButton = nullptr;
  QToolButton* m_zoomButton = nullptr;
  NewTextureForm* m_newTextureForm = nullptr;
  SlidePanel* m_newTexturePanel = nullptr;
  PaintLayerPanel* m_layerPanel = nullptr;
  SlidePanel* m_layerSlidePanel = nullptr;
  AnimationPanel* m_animationPanel = nullptr;
  SlidePanel* m_animationSlidePanel = nullptr;
  PaintCanvas* m_canvas = nullptr;
  ImportPreview* m_importPreview = nullptr;
  QWidget* m_dropHint = nullptr;
  QWidget* m_messagePanel = nullptr;
  QLabel* m_messageLabel = nullptr;
  ColorTable* m_colorTable = nullptr;
  QScrollArea* m_palettePanel = nullptr;
  QToolButton* m_resizeButton = nullptr;
  QToolButton* m_rampButton = nullptr;
  ColorRampPanel* m_rampPanel = nullptr;
  SlidePanel* m_rampSlidePanel = nullptr;
  QToolButton* m_pixelPerfectButton = nullptr;
  QToolButton* m_tilesButton = nullptr;
  QToolButton* m_mirrorXButton = nullptr;
  QToolButton* m_mirrorYButton = nullptr;
  QWidget* m_footer = nullptr;
  QStackedLayout* m_contentLayout = nullptr;

  NotifierConnection m_notifierConnection;

public:
  /** The map document and the paint session must outlive this pane. */
  TextureEditor(
    MapDocument& document, PaintSession& paintSession, QWidget* parent = nullptr);
  ~TextureEditor() override;

  TextureFileActions& fileActions();

  /** The material whose texture is shown, or an empty string. */
  const std::string& materialName() const;

  /** The names of the materials in all tabs, an empty one for a new tab. */
  std::vector<std::string> openMaterials() const;

  /** Shows the texture of the given material in a tab that stays open. */
  void openMaterial(const std::string& materialName);

  /** Whether the shown texture stays when something else is selected. */
  bool locked() const;
  void setLocked(bool locked);

  PaintCanvas& canvas();

  const QColor& color() const;
  void setColor(const QColor& color);

  PaintTool tool() const;
  void setTool(PaintTool tool);

  bool canUndo() const;
  bool canRedo() const;

  /** Undoes the last step, or cancels the current stroke or resizing. */
  void undo();
  void redo();

  /** The index of the layer on which strokes are drawn. */
  size_t activeLayer() const;
  void setActiveLayer(size_t layer);

  /** The index of the frame that is edited, which is 0 unless the texture is animated. */
  size_t currentFrame() const;

  /** Also stops the animation. */
  void setCurrentFrame(size_t frame);

  /** Whether the animation plays, here and in the map views. */
  bool isPlaying() const;
  void setPlaying(bool playing);

  /** The selected pixels, or an empty rectangle. */
  paint::PaintRect selection() const;
  void selectAll();

  /** Whether there are selected pixels and the focus isn't in a text field. */
  bool canCopy() const;
  void copy();
  void cut();

  /** Whether the user is choosing a new size for the texture. */
  bool isResizing() const;
  void startResizing();
  void stopResizing();

  /** Gives all layers and frames the size that the user has chosen. */
  void applyResizing();

  bool canFork() const;

  /**
   * Creates a copy of the texture and shows it. It's a draft, that is, it only gets a
   * file when the user saves it, and it's gone when its tab is closed.
   */
  void fork();
  void fork(ForkTarget target);

  /** Asks for the size of a new texture, which is a draft, too. */
  void startNew();

  /** Asks how to turn the image into a new texture, and shows a preview. */
  void startImport(NamedImage image);

  /** Reads an image file and starts the import. */
  void startImport(const std::filesystem::path& path);

  /**
   * Whether there is an image on the clipboard and the focus isn't in a text field.
   *
   * Pixels that were copied from a texture are pasted into the active layer, and selected
   * so that they can be moved. Any other image becomes a new texture.
   */
  bool canPaste() const;
  void paste();

  QByteArray saveState() const;
  bool restoreState(const QByteArray& state);

signals:
  void undoStateChanged();

  /** The user wants to choose an image file. */
  void importRequested();
  void importFailed(const QString& message);
  void forkFailed(const QString& message);

protected:
  void showEvent(QShowEvent* event) override;
  void hideEvent(QHideEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;
  void dragEnterEvent(QDragEnterEvent* event) override;
  void dragLeaveEvent(QDragLeaveEvent* event) override;
  void dropEvent(QDropEvent* event) override;

private:
  void createGui();
  void connectObservers();

  const paint::PaintDocument* paintDocument() const;

  /** Opens the textures of the selected faces, or the current material. */
  void followMap();
  void followSelection(const mdl::SelectionChange& change);
  void followCurrentMaterial();
  std::vector<std::string> selectedMaterials() const;
  bool canShow(const std::string& materialName) const;
  void showMaterials(const std::vector<std::string>& names);

  std::optional<size_t> findTab(const std::string& materialName) const;
  bool isTemporary(const Tab& tab) const;
  void removeTabs(const std::function<bool(size_t)>& shouldRemove);
  void setCurrentTab(std::optional<size_t> index);
  void closeTab(size_t index);
  void openNewTab();
  void updateTabs();
  void updateTabsAfterReload();

  /** Shows the texture of the current tab. */
  void showCurrentTab();
  void updateSaveError();
  void closeMaterial();
  /** Shows the canvas, the preview of an import, or a message. */
  void updateContent();
  void showMessage(const QString& message);
  void updateName();
  void updateZoom();
  void updatePalette();
  void updatePaletteSelection();
  void addToPalette(const std::vector<QColor>& colors);

  /** Finds the active layer and the current frame again after a change. */
  void findActiveImage();
  void updateLayers();
  void updateLayerPanelOpen();

  /** Shows the current frame, or what is visible at this point of the animation. */
  void showFrame();
  void continuePlaying();
  void updateAnimation();
  void updateAnimationPanelOpen();
  void toggleAnimationPanel();
  void askToTurnOnAnimations();
  void animatedTexturesPreferenceDidChange();
  void setAnimation(const paint::AnimationSettings& settings, bool replacesPrevious);
  bool handleFrameKey(QKeyEvent* event);
  void editLayers(const std::function<paint::PaintRect(paint::PaintDocument&)>& edit);
  void addLayer();
  void removeLayer(size_t layer);
  void setLayerOpacity(uint8_t opacity, bool replacesPrevious);

  void updateResizing();
  void updateDocumentSize();
  bool handleResizeKey(QKeyEvent* event);

  bool isImporting() const;
  bool materialExists(const std::string& materialName) const;
  void updateForkMenu();
  void updateForm();
  void updateFormFaces();
  void updateFormMessage();

  /**
   * Outlines the pixels that can be seen in the map, as long as only one face is selected
   * or uses the texture.
   */
  void updateFaceOutline();
  void createTexture();
  void closeForm();

  /** Tells the user why not if the active layer is hidden. */
  bool canDrawOnActiveLayer();

  /** The second corner or end of a shape, which the shift key makes regular. */
  QPoint shapeEnd(const QPoint& pixel) const;

  /** Returns whether anything was drawn. */
  bool drawShape(const QPoint& pixel);

  void pastePixels(paint::CopiedPixels pixels);
  bool hasTextFocus() const;

  void setSelection(const paint::PaintMask& selection);
  void updateSelection();

  /** The selected pixels of the texture, or nothing if strokes can go anywhere. */
  std::optional<paint::PaintMask> strokeClip() const;
  paint::PaintRect editSelection(
    const std::function<paint::PaintRect(paint::PaintDocument&)>& edit);
  void updateBrushPreview();
  void changeSelection(
    const std::function<paint::PaintRect(paint::PaintDocument&)>& change);
  void moveSelection(int x, int y);
  void eraseSelection();
  bool handleSelectionKey(QKeyEvent* event);

  void startReshape();
  void continueReshape(const paint::SelectionShape& shape);

  void startStroke(const QPoint& pixel);
  void continueStroke(const QPoint& from, const QPoint& to);
  void finishStroke();
  void cancelStroke();

  paint::StrokeOptions strokeOptions() const;
  RgbaB strokeColor() const;

  /** The current colour, and the shades next to it if the user wants to use them. */
  std::vector<RgbaB> noiseColors() const;
  paint::FreehandStroke createFreehandStroke() const;
  bool pickColor(const QPoint& pixel);
};

} // namespace tb::ui
