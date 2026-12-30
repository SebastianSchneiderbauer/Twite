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

#include "ui/TextureEditor.h"

#include <QClipboard>
#include <QCursor>
#include <QDataStream>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIODevice>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPainter>
#include <QPushButton>
#include <QRandomGenerator>
#include <QScrollArea>
#include <QScrollBar>
#include <QStackedLayout>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>

#include "base/Logger.h"
#include "base/PreferenceManager.h"
#include "gl/Material.h"
#include "mdl/AssetManager.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushFaceHandle.h"
#include "mdl/BrushNode.h"
#include "mdl/Map.h"
#include "mdl/Map_FaceTexture.h"
#include "mdl/Map_ReplaceMaterial.h"
#include "mdl/MaterialManager.h"
#include "mdl/SelectionChange.h"
#include "paint/BrushEffects.h"
#include "paint/ColorRamp.h"
#include "paint/PaintDocument.h"
#include "paint/PaintPalette.h"
#include "prefs/Preferences.h"
#include "ui/AnimationPanel.h"
#include "ui/ColorButton.h"
#include "ui/ColorRampPanel.h"
#include "ui/ColorTable.h"
#include "ui/CopiedPixels.h"
#include "ui/CrossFade.h"
#include "ui/ElidedLabel.h"
#include "ui/GodotMaterial.h"
#include "ui/ImportPreview.h"
#include "ui/MapDocument.h"
#include "ui/NewTextureForm.h"
#include "ui/PaintCanvas.h"
#include "ui/PaintFrameList.h"
#include "ui/PaintLayerList.h"
#include "ui/PaintLayerPanel.h"
#include "ui/PaintSession.h"
#include "ui/PaintToggleButton.h"
#include "ui/PaintToolOptions.h"
#include "ui/ReadImage.h"
#include "ui/ResizePanel.h"
#include "ui/SlidePanel.h"
#include "ui/TextureFileActions.h"
#include "ui/TextureTabBar.h"
#include "ui/ViewConstants.h"

#include "kd/ranges/contains.h"
#include "kd/result.h"
#include "kd/string_compare.h"

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <ranges>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>

namespace tb::ui
{
namespace
{

constexpr auto MaxPaletteSize = size_t(256);
constexpr auto PaletteCellSize = 14;
constexpr auto PaletteHeight = 4 * PaletteCellSize;

// Selecting the whole map shouldn't open hundreds of tabs
constexpr auto MaxSelectedMaterials = size_t(12);

RgbaB toRgba(const QColor& color)
{
  return RgbaB{
    uint8_t(color.red()),
    uint8_t(color.green()),
    uint8_t(color.blue()),
    uint8_t(color.alpha())};
}

QColor toQColor(const RgbaB& color)
{
  return {
    color.get<ColorChannel::r>(),
    color.get<ColorChannel::g>(),
    color.get<ColorChannel::b>(),
    color.get<ColorChannel::a>()};
}

QColor opaque(const QColor& color)
{
  return QColor{color.rgb()};
}

/** The largest width that lets all frames fit into one image. */
int maxFrameWidth(const paint::PaintDocument& document)
{
  return MaxStripWidth / int(document.frameCount());
}

/** The topmost visible layer, so that strokes can be seen. */
size_t initialLayer(const paint::PaintDocument& document)
{
  const auto& layers = document.layers();
  for (auto i = layers.size(); i > 0; --i)
  {
    if (layers[i - 1].visible())
    {
      return i - 1;
    }
  }
  return layers.size() - 1;
}

std::string newLayerName(const paint::PaintDocument& document)
{
  for (size_t i = 1;; ++i)
  {
    auto name = "Layer " + std::to_string(i);
    if (std::ranges::none_of(
          document.layers(), [&](const auto& layer) { return layer.name() == name; }))
    {
      return name;
    }
  }
}

/** Shows that an image can be dropped here. */
class DropHint : public QWidget
{
public:
  explicit DropHint(QWidget* parent)
    : QWidget{parent}
  {
    setObjectName("TextureEditor_DropHint");
    setAttribute(Qt::WA_TransparentForMouseEvents);
    hide();
  }

protected:
  void paintEvent(QPaintEvent*) override
  {
    auto fill = palette().color(QPalette::Highlight);
    auto painter = QPainter{this};
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(QPen{fill, 2.0});
    fill.setAlpha(48);
    painter.setBrush(fill);
    painter.drawRoundedRect(QRectF{rect()}.adjusted(4.0, 4.0, -4.0, -4.0), 6.0, 6.0);
  }
};

/** The rectangle with the given pixels in two opposite corners. */
paint::PaintRect rectBetween(const QPoint& start, const QPoint& end)
{
  return {
    std::min(start.x(), end.x()),
    std::min(start.y(), end.y()),
    std::abs(end.x() - start.x()) + 1,
    std::abs(end.y() - start.y()) + 1};
}

/** Returns false if the name isn't in the list. */
bool moveToEnd(std::vector<std::string>& names, const std::string& name)
{
  const auto it = std::ranges::find_if(
    names, [&](const auto& other) { return kdl::ci::str_is_equal(name, other); });
  if (it != names.end())
  {
    std::rotate(it, std::next(it), names.end());
    return true;
  }
  return false;
}

} // namespace

TextureEditor::TextureEditor(
  MapDocument& document, PaintSession& paintSession, QWidget* parent)
  : QWidget{parent}
  , m_document{document}
  , m_paintSession{paintSession}
  , m_fileActions{std::make_unique<TextureFileActions>(document, paintSession, this)}
{
  createGui();
  connectObservers();
  showCurrentTab();
}

TextureEditor::~TextureEditor() = default;

TextureFileActions& TextureEditor::fileActions()
{
  return *m_fileActions;
}

const std::string& TextureEditor::materialName() const
{
  return m_materialName;
}

std::vector<std::string> TextureEditor::openMaterials() const
{
  auto result = std::vector<std::string>{};
  for (const auto& tab : m_tabs)
  {
    result.push_back(tab.materialName);
  }
  return result;
}

void TextureEditor::openMaterial(const std::string& materialName)
{
  auto index = findTab(materialName);
  if (!index)
  {
    m_tabs.push_back({materialName});
    index = m_tabs.size() - 1;
  }
  m_tabs[*index].keep = true;
  setCurrentTab(index);
}

bool TextureEditor::locked() const
{
  return m_tabBar->locked();
}

void TextureEditor::setLocked(const bool locked)
{
  m_tabBar->setLocked(locked);
}

PaintCanvas& TextureEditor::canvas()
{
  return *m_canvas;
}

const QColor& TextureEditor::color() const
{
  return m_color;
}

void TextureEditor::setColor(const QColor& color)
{
  m_colorButton->setColor(color);
}

PaintTool TextureEditor::tool() const
{
  return m_toolBar->tool();
}

void TextureEditor::setTool(const PaintTool tool)
{
  stopResizing();
  m_toolBar->setTool(tool);
  if (tool != PaintTool::Eyedropper)
  {
    m_previousTool = tool;
  }
  m_toolOptions->setTool(tool);
  m_canvas->setSelectionHandlesVisible(tool == PaintTool::Select);
  updateBrushPreview();
}

bool TextureEditor::canUndo() const
{
  const auto* document = paintDocument();
  return document && !isImporting()
         && (document->canUndo() || document->strokeActive() || isResizing());
}

bool TextureEditor::canRedo() const
{
  const auto* document = paintDocument();
  return document && !isImporting() && document->canRedo() && !document->strokeActive()
         && !isResizing();
}

void TextureEditor::undo()
{
  m_replaceableStep = std::nullopt;
  if (m_canvas->strokeActive())
  {
    m_canvas->cancelStroke();
  }
  else if (isResizing())
  {
    stopResizing();
  }
  else if (canUndo())
  {
    // So that the user sees what is undone
    if (const auto frame = paintDocument()->undoFrame())
    {
      setCurrentFrame(*frame);
    }
    editSelection([](auto& document) { return document.undo(); });
    m_selection.undoMove();
    updateSelection();
  }
}

void TextureEditor::redo()
{
  m_replaceableStep = std::nullopt;
  if (canRedo())
  {
    if (const auto frame = paintDocument()->redoFrame())
    {
      setCurrentFrame(*frame);
    }
    editSelection([](auto& document) { return document.redo(); });
    m_selection.redoMove();
    updateSelection();
  }
}

size_t TextureEditor::activeLayer() const
{
  return m_activeLayer;
}

void TextureEditor::setActiveLayer(const size_t layer)
{
  if (const auto* document = paintDocument();
      document && layer < document->layers().size() && layer != m_activeLayer)
  {
    m_canvas->finishStroke();
    m_replaceableStep = std::nullopt;
    m_selection.release();
    updateSelection();
    m_activeLayer = layer;
    m_activeImage = &document->layers()[layer].image(m_currentFrame);
    updateLayers();
  }
}

size_t TextureEditor::currentFrame() const
{
  return m_currentFrame;
}

void TextureEditor::setCurrentFrame(const size_t frame)
{
  setPlaying(false);
  if (const auto* document = paintDocument();
      document && frame < document->frameCount() && frame != m_currentFrame)
  {
    m_canvas->finishStroke();
    m_replaceableStep = std::nullopt;
    m_selection.release();
    updateSelection();
    m_currentFrame = frame;
    m_activeImage = &document->layers()[m_activeLayer].image(frame);
    showFrame();
    updateLayers();
  }
}

bool TextureEditor::isPlaying() const
{
  return m_playback.has_value();
}

void TextureEditor::setPlaying(const bool playing)
{
  if (playing == isPlaying())
  {
    return;
  }
  if (const auto* document = paintDocument();
      playing && (!document || isImporting() || !AnimationPanel::canPlay(*document)))
  {
    return;
  }

  if (playing)
  {
    stopResizing();
    m_canvas->finishStroke();
    m_playback = Playback{double(m_currentFrame)};
    m_playbackClock.start();
    m_playbackTimer->start();
  }
  else
  {
    m_playback = std::nullopt;
    m_playbackTimer->stop();
  }
  m_animationPanel->setPlaying(playing);
  showFrame();
}

paint::PaintRect TextureEditor::selection() const
{
  return m_selection.rect();
}

void TextureEditor::selectAll()
{
  if (const auto* document = paintDocument(); document && !isImporting())
  {
    m_canvas->finishStroke();
    setTool(PaintTool::Select);
    setSelection(paint::PaintMask{document->bounds()});
  }
}

bool TextureEditor::canCopy() const
{
  return paintDocument() && !isImporting() && !isResizing() && !m_selection.mask().empty()
         && !hasTextFocus();
}

void TextureEditor::copy()
{
  if (canCopy())
  {
    m_canvas->finishStroke();
    const auto& image = paintDocument()->layers()[m_activeLayer].image(m_currentFrame);
    if (const auto pixels = m_selection.copy(image, m_tilesButton->isChecked()))
    {
      QGuiApplication::clipboard()->setMimeData(createMimeData(*pixels).release());
    }
  }
}

void TextureEditor::cut()
{
  if (canCopy())
  {
    m_canvas->finishStroke();
    setPlaying(false);
    if (canDrawOnActiveLayer())
    {
      copy();
      eraseSelection();
    }
  }
}

bool TextureEditor::isResizing() const
{
  return m_canvas->resizing();
}

void TextureEditor::startResizing()
{
  if (const auto* document = paintDocument(); document && !isImporting() && !isResizing())
  {
    setPlaying(false);

    // All frames side by side must fit into one image
    const auto maxWidth = document->animation()
                            ? std::min(MaxTextureSize, maxFrameWidth(*document))
                            : MaxTextureSize;
    const auto maxSize = QSize{
      std::max(document->width(), maxWidth),
      std::max(document->height(), MaxTextureSize)};
    m_resizePanel->setMaxTextureSize(maxSize);
    m_resizePanel->setTextureSize({document->width(), document->height()});
    m_canvas->startResizing(maxSize);
    updateResizing();
  }
}

void TextureEditor::stopResizing()
{
  m_canvas->stopResizing();
  updateResizing();
}

void TextureEditor::applyResizing()
{
  if (isResizing())
  {
    const auto rect = m_canvas->resizeRect();
    editLayers([&](auto& document) { return document.resize(rect); });
    // If the size is still the same
    stopResizing();
  }
}

bool TextureEditor::canFork() const
{
  return !m_materialName.empty();
}

void TextureEditor::fork()
{
  fork(ForkTarget::Automatic);
}

void TextureEditor::fork(const ForkTarget target)
{
  if (canFork())
  {
    m_canvas->finishStroke();
    setPlaying(false);
    m_fileActions->fork(m_materialName, target)
      | kdl::transform([&](const auto& draftName) {
          openMaterial(draftName);
          m_canvas->setFocus();
        })
      | kdl::transform_error(
        [&](const auto& e) { emit forkFailed(QString::fromStdString(e.msg)); });
  }
}

void TextureEditor::startNew()
{
  m_newTexturePanel->setOpen(true);
  m_newTextureForm->startBlank();
  updateForm();
}

void TextureEditor::startImport(NamedImage image)
{
  stopResizing();
  m_canvas->finishStroke();
  setPlaying(false);

  auto palette = std::vector<RgbaB>{};
  if (!m_lastMaterialName.empty())
  {
    // These are still the colours of the last texture if an empty tab is shown
    for (const auto& color : m_colors)
    {
      palette.push_back(toRgba(color));
    }
  }
  m_newTexturePanel->setOpen(true);
  m_importName = image.name;
  m_newTextureForm->startImport(
    {image.image.width(), image.image.height()}, std::move(palette), m_lastMaterialName);
  m_importPreview->setImage(std::move(image.image), *m_newTextureForm->importOptions());
  updateForm();
}

void TextureEditor::startImport(const std::filesystem::path& path)
{
  readImage(path)
    | kdl::transform([&](NamedImage image) { startImport(std::move(image)); })
    | kdl::transform_error(
      [&](const auto& e) { emit importFailed(QString::fromStdString(e.msg)); });
}

bool TextureEditor::canPaste() const
{
  const auto* mimeData = QGuiApplication::clipboard()->mimeData();
  return mimeData && (hasCopiedPixels(*mimeData) || hasImage(*mimeData)) && !isResizing()
         && !hasTextFocus();
}

void TextureEditor::paste()
{
  if (canPaste())
  {
    if (paintDocument() && !isImporting())
    {
      if (auto pixels = readCopiedPixels(*QGuiApplication::clipboard()->mimeData()))
      {
        pastePixels(std::move(*pixels));
        return;
      }
    }

    readImage(*QGuiApplication::clipboard()->mimeData())
      | kdl::transform([&](NamedImage image) { startImport(std::move(image)); })
      | kdl::transform_error(
        [&](const auto& e) { emit importFailed(QString::fromStdString(e.msg)); });
  }
}

QByteArray TextureEditor::saveState() const
{
  auto result = QByteArray{};
  auto stream = QDataStream{&result, QIODevice::WriteOnly};
  stream << isVisible() << m_layersButton->isChecked() << m_tilesButton->isChecked()
         << m_pixelPerfectButton->isChecked() << locked();
  for (const auto tool : {PaintTool::Pencil, PaintTool::Eraser})
  {
    const auto brush = m_toolOptions->brush(tool);
    stream << qint32(brush.size) << qint32(brush.opacity);
  }
  stream << m_animateButton->isChecked();
  for (const auto tool : {PaintTool::Noise, PaintTool::Shade, PaintTool::Blur})
  {
    const auto brush = m_toolOptions->brush(tool);
    stream << qint32(brush.size) << qint32(brush.opacity);
  }
  const auto& ramp = m_rampPanel->settings();
  stream << qint32(m_toolOptions->noiseDensity()) << m_toolOptions->noiseVaries()
         << m_toolOptions->shadesLighter() << toQColor(ramp.from) << toQColor(ramp.to)
         << qint32(ramp.count) << qint32(ramp.hueShift);
  return result;
}

bool TextureEditor::restoreState(const QByteArray& state)
{
  auto stream = QDataStream{state};
  auto visible = false;
  stream >> visible;

  if (stream.status() == QDataStream::Ok)
  {
    setVisible(visible);

    // Older versions didn't save this
    auto layersVisible = false;
    auto tiled = false;
    stream >> layersVisible >> tiled;
    m_layersButton->setChecked(layersVisible);
    m_tilesButton->setChecked(tiled);

    auto pixelPerfect = true;
    stream >> pixelPerfect;
    m_pixelPerfectButton->setChecked(pixelPerfect || stream.status() != QDataStream::Ok);

    auto locked = false;
    stream >> locked;
    setLocked(locked && stream.status() == QDataStream::Ok);
    for (const auto tool : {PaintTool::Pencil, PaintTool::Eraser})
    {
      auto size = qint32(0);
      auto opacity = qint32(0);
      stream >> size >> opacity;
      if (stream.status() == QDataStream::Ok)
      {
        m_toolOptions->setBrush(tool, {size, opacity});
      }
    }
    auto animationVisible = false;
    stream >> animationVisible;
    m_animateButton->setChecked(
      animationVisible && stream.status() == QDataStream::Ok
      && pref(Preferences::AnimatedTextures));

    for (const auto tool : {PaintTool::Noise, PaintTool::Shade, PaintTool::Blur})
    {
      auto size = qint32(0);
      auto opacity = qint32(0);
      stream >> size >> opacity;
      if (stream.status() == QDataStream::Ok)
      {
        m_toolOptions->setBrush(tool, {size, opacity});
      }
    }
    auto noiseDensity = qint32(0);
    auto noiseVaries = false;
    auto shadesLighter = false;
    auto rampFrom = QColor{};
    auto rampTo = QColor{};
    auto rampCount = qint32(0);
    auto rampHueShift = qint32(0);
    stream >> noiseDensity >> noiseVaries >> shadesLighter >> rampFrom >> rampTo
      >> rampCount >> rampHueShift;
    if (stream.status() == QDataStream::Ok)
    {
      m_toolOptions->setNoiseDensity(noiseDensity);
      m_toolOptions->setNoiseVaries(noiseVaries);
      m_toolOptions->setShadesLighter(shadesLighter);
      m_rampPanel->setSettings(
        {toRgba(rampFrom), toRgba(rampTo), rampCount, rampHueShift});
    }
    updateBrushPreview();
    return true;
  }

  return false;
}

void TextureEditor::showEvent(QShowEvent* event)
{
  QWidget::showEvent(event);
  if (!m_currentTab || !locked())
  {
    followMap();
  }
  showCurrentTab();
}

void TextureEditor::hideEvent(QHideEvent* event)
{
  setPlaying(false);
  QWidget::hideEvent(event);
}

void TextureEditor::keyPressEvent(QKeyEvent* event)
{
  if (isImporting())
  {
    // The preview passes on the keys that it doesn't use
    if (event->key() == Qt::Key_Escape)
    {
      closeForm();
    }
    return;
  }

  // The canvas passes on the keys that it doesn't use
  if (
    isResizing() ? handleResizeKey(event)
                 : handleSelectionKey(event) || handleFrameKey(event))
  {
    return;
  }
  if (
    event->modifiers() == Qt::NoModifier && !m_canvas->strokeActive()
    && !m_materialName.empty())
  {
    switch (event->key())
    {
    case Qt::Key_B:
      setTool(PaintTool::Pencil);
      return;
    case Qt::Key_E:
      setTool(PaintTool::Eraser);
      return;
    case Qt::Key_I:
      setTool(PaintTool::Eyedropper);
      return;
    case Qt::Key_G:
      setTool(PaintTool::Fill);
      return;
    case Qt::Key_D:
      setTool(PaintTool::Noise);
      return;
    case Qt::Key_H:
      if (tool() == PaintTool::Shade)
      {
        m_toolOptions->setShadesLighter(!m_toolOptions->shadesLighter());
      }
      setTool(PaintTool::Shade);
      return;
    case Qt::Key_U:
      setTool(PaintTool::Blur);
      return;
    case Qt::Key_C:
      startResizing();
      return;
    case Qt::Key_K:
      m_rampButton->toggle();
      return;
    case Qt::Key_N:
      setTool(PaintTool::Line);
      return;
    case Qt::Key_R:
    case Qt::Key_O: {
      const auto shape =
        event->key() == Qt::Key_O ? PaintTool::Ellipse : PaintTool::Rectangle;
      if (tool() == shape)
      {
        m_toolBar->setShapeFilled(shape, !m_toolBar->shapeFilled(shape));
      }
      setTool(shape);
      return;
    }
    case Qt::Key_S:
      setTool(PaintTool::Select);
      return;
    case Qt::Key_P:
      m_pixelPerfectButton->toggle();
      return;
    case Qt::Key_Comma:
    case Qt::Key_BracketLeft:
      m_toolOptions->changeSize(-1);
      return;
    case Qt::Key_Period:
    case Qt::Key_BracketRight:
      m_toolOptions->changeSize(1);
      return;
    case Qt::Key_L:
      m_layersButton->toggle();
      return;
    case Qt::Key_A:
      m_animateButton->click();
      return;
    case Qt::Key_T:
      m_tilesButton->toggle();
      return;
    case Qt::Key_X:
      m_mirrorXButton->toggle();
      return;
    case Qt::Key_Y:
      m_mirrorYButton->toggle();
      return;
    default:
      break;
    }
  }
  QWidget::keyPressEvent(event);
}

void TextureEditor::dragEnterEvent(QDragEnterEvent* event)
{
  if (hasImage(*event->mimeData()))
  {
    event->setDropAction(Qt::CopyAction);
    event->accept();
    crossFade(*this, rect());
    m_dropHint->setGeometry(rect());
    m_dropHint->raise();
    m_dropHint->show();
  }
}

void TextureEditor::dragLeaveEvent(QDragLeaveEvent*)
{
  crossFade(*this, rect());
  m_dropHint->hide();
}

void TextureEditor::dropEvent(QDropEvent* event)
{
  m_dropHint->hide();
  if (hasImage(*event->mimeData()))
  {
    event->setDropAction(Qt::CopyAction);
    event->accept();
    readImage(*event->mimeData()) | kdl::transform([&](NamedImage image) {
      startImport(std::move(image));
      activateWindow();
    }) | kdl::transform_error([&](const auto& e) {
      emit importFailed(QString::fromStdString(e.msg));
    });
  }
}

void TextureEditor::createGui()
{
  setAcceptDrops(true);
  m_dropHint = new DropHint{this};

  m_tabBar = new TextureTabBar{};
  m_tabBar->setObjectName("TextureEditor_Tabs");

  m_nameLabel = new ElidedLabel{Qt::ElideRight};
  m_nameLabel->setObjectName("TextureEditor_Name");

  m_forkButton = new QToolButton{};
  m_forkButton->setObjectName("TextureEditor_Fork");
  m_forkButton->setText(tr("Fork"));
  m_forkButton->setToolTip(tr(
    "Copy this texture, or only its part on the selected face. The copy isn't saved "
    "until you choose a name for it."));
  m_forkButton->setAutoRaise(true);
  m_forkButton->setFocusPolicy(Qt::NoFocus);
  m_forkMenu = new QMenu{this};

  // A button of its own, because the arrow inside of a button is cut off on macOS
  auto* forkMenuButton = new QToolButton{};
  forkMenuButton->setObjectName("TextureEditor_ForkMenu");
  forkMenuButton->setText(QString{QChar{0x25BE}});
  forkMenuButton->setToolTip(tr("Choose what is copied, and which faces get the copy"));
  forkMenuButton->setAccessibleName(tr("Fork options"));
  forkMenuButton->setAutoRaise(true);
  forkMenuButton->setFocusPolicy(Qt::NoFocus);
  forkMenuButton->setMenu(m_forkMenu);
  forkMenuButton->setPopupMode(QToolButton::InstantPopup);
  forkMenuButton->setStyleSheet("QToolButton::menu-indicator { image: none; }");

  auto* forkLayout = new QHBoxLayout{};
  forkLayout->setContentsMargins(0, 0, 0, 0);
  forkLayout->setSpacing(1);
  forkLayout->addWidget(m_forkButton);
  forkLayout->addWidget(forkMenuButton);
  connect(m_forkMenu, &QMenu::aboutToShow, this, &TextureEditor::updateForkMenu);

  m_layersButton = new QToolButton{};
  m_layersButton->setObjectName("TextureEditor_Layers");
  m_layersButton->setText(tr("Layers"));
  m_layersButton->setCheckable(true);
  m_layersButton->setAutoRaise(true);
  m_layersButton->setFocusPolicy(Qt::NoFocus);

  m_layerPanel = new PaintLayerPanel{};
  m_layerSlidePanel = new SlidePanel{m_layerPanel};

  m_animateButton = new QToolButton{};
  m_animateButton->setObjectName("TextureEditor_Animate");
  m_animateButton->setText(tr("Animate"));
  m_animateButton->setCheckable(true);
  m_animateButton->setAutoRaise(true);
  m_animateButton->setFocusPolicy(Qt::NoFocus);

  m_animationPanel = new AnimationPanel{};
  m_animationSlidePanel = new SlidePanel{m_animationPanel};

  m_playbackTimer = new QTimer{this};
  m_playbackTimer->setInterval(8);
  m_playbackTimer->setTimerType(Qt::PreciseTimer);
  connect(m_playbackTimer, &QTimer::timeout, this, &TextureEditor::continuePlaying);

  m_newTextureForm = new NewTextureForm{};
  m_newTexturePanel = new SlidePanel{m_newTextureForm};

  m_toolBar = new PaintToolBar{};
  m_toolOptions = new PaintToolOptions{};

  m_resizePanel = new ResizePanel{};

  // Resizing isn't about the tool, so its fields can take the place of the options
  // without moving anything
  m_optionsLayout = new QStackedLayout{};
  m_optionsLayout->addWidget(m_toolOptions);
  m_optionsLayout->addWidget(m_resizePanel);

  m_colorButton = new ColorButton{};
  m_colorButton->setToolTip(tr("Color"));
  m_colorButton->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Preferred);

  m_zoomButton = new QToolButton{};
  m_zoomButton->setToolTip(tr("Fit the texture in the pane (0)"));
  m_zoomButton->setAutoRaise(true);
  m_zoomButton->setFocusPolicy(Qt::NoFocus);

  m_canvas = new PaintCanvas{};
  m_canvas->setObjectName("TextureEditor_Canvas");

  m_importPreview = new ImportPreview{};

  m_messageLabel = new QLabel{};
  m_messageLabel->setObjectName("TextureEditor_Message");
  m_messageLabel->setAlignment(Qt::AlignCenter);
  m_messageLabel->setWordWrap(true);
  m_messageLabel->setTextFormat(Qt::PlainText);
  m_messageLabel->setMargin(LayoutConstants::DialogOuterMargin);

  auto* newButton = new QPushButton{tr("New Texture...")};
  newButton->setObjectName("TextureEditor_New");
  connect(newButton, &QPushButton::clicked, this, &TextureEditor::startNew);

  auto* importButton = new QPushButton{tr("Import Image...")};
  importButton->setObjectName("TextureEditor_Import");
  importButton->setToolTip(tr("You can also drop or paste an image here"));
  connect(importButton, &QPushButton::clicked, this, &TextureEditor::importRequested);

  auto* buttonLayout = new QHBoxLayout{};
  buttonLayout->setSpacing(LayoutConstants::WideHMargin);
  buttonLayout->addStretch(1);
  buttonLayout->addWidget(newButton);
  buttonLayout->addWidget(importButton);
  buttonLayout->addStretch(1);

  auto* messageLayout = new QVBoxLayout{};
  messageLayout->setContentsMargins(0, 0, 0, 0);
  messageLayout->setSpacing(0);
  messageLayout->addStretch(1);
  messageLayout->addWidget(m_messageLabel);
  messageLayout->addLayout(buttonLayout);
  messageLayout->addStretch(1);

  m_messagePanel = new QWidget{};
  m_messagePanel->setLayout(messageLayout);

  m_colorTable = new ColorTable{PaletteCellSize};
  m_colorTable->setObjectName("TextureEditor_Palette");

  // The height is fixed so that the canvas doesn't move when a colour is added
  m_palettePanel = new QScrollArea{};
  m_palettePanel->setWidget(m_colorTable);
  m_palettePanel->setWidgetResizable(true);
  m_palettePanel->setFrameShape(QFrame::NoFrame);
  m_palettePanel->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  m_palettePanel->setFocusPolicy(Qt::NoFocus);
  m_palettePanel->setFixedHeight(PaletteHeight);

  const auto createOptionButton =
    [](const char* objectName, const char* iconName, const QString& toolTip) {
      auto* button = new PaintToggleButton{iconName, toolTip};
      button->setObjectName(objectName);
      return button;
    };
  m_pixelPerfectButton = createOptionButton(
    "TextureEditor_PixelPerfect",
    "PaintPixelPerfect.svg",
    tr("Draw thin lines without doubled corners (P)"));
  m_pixelPerfectButton->setChecked(true);
  m_tilesButton = createOptionButton(
    "TextureEditor_Tiles",
    "PaintTiles.svg",
    tr("Repeat the texture and draw over its edges (T)"));
  m_mirrorXButton = createOptionButton(
    "TextureEditor_MirrorX",
    "PaintMirrorX.svg",
    tr("Mirror strokes from left to right (X)"));
  m_mirrorYButton = createOptionButton(
    "TextureEditor_MirrorY",
    "PaintMirrorY.svg",
    tr("Mirror strokes from top to bottom (Y)"));

  m_resizeButton = createOptionButton("TextureEditor_Resize", "PaintResize.svg", {});

  m_rampButton = createOptionButton(
    "TextureEditor_Ramp", "PaintRamp.svg", tr("Make shades of a color (K)"));
  m_rampPanel = new ColorRampPanel{};
  m_rampSlidePanel = new SlidePanel{m_rampPanel};

  const auto createToolLayout = []() {
    auto* result = new QHBoxLayout{};
    result->setContentsMargins(
      LayoutConstants::MediumHMargin,
      LayoutConstants::NarrowVMargin,
      LayoutConstants::MediumHMargin,
      LayoutConstants::NarrowVMargin);
    result->setSpacing(0);
    return result;
  };
  auto* toolLayout = createToolLayout();
  toolLayout->addWidget(m_toolBar);
  toolLayout->addStretch(1);

  // In a row of their own, so that the pane can stay narrow
  auto* colorLayout = createToolLayout();
  colorLayout->addWidget(m_colorButton);
  colorLayout->addSpacing(LayoutConstants::MediumHMargin);
  colorLayout->addWidget(m_rampButton);
  colorLayout->addWidget(m_resizeButton);
  colorLayout->addStretch(1);
  colorLayout->addWidget(m_pixelPerfectButton);
  colorLayout->addWidget(m_tilesButton);
  colorLayout->addWidget(m_mirrorXButton);
  colorLayout->addWidget(m_mirrorYButton);

  auto* footerLayout = new QVBoxLayout{};
  footerLayout->setContentsMargins(0, 0, 0, 0);
  footerLayout->setSpacing(0);
  footerLayout->addLayout(m_optionsLayout);
  footerLayout->addLayout(toolLayout);
  footerLayout->addLayout(colorLayout);
  footerLayout->addWidget(m_rampSlidePanel);
  footerLayout->addWidget(m_palettePanel);

  m_footer = new QWidget{};
  m_footer->setLayout(footerLayout);

  auto* headerLayout = new QHBoxLayout{};
  headerLayout->setContentsMargins(
    LayoutConstants::WideHMargin,
    LayoutConstants::MediumVMargin,
    LayoutConstants::WideHMargin,
    LayoutConstants::MediumVMargin);
  headerLayout->setSpacing(LayoutConstants::WideHMargin);
  headerLayout->addWidget(m_nameLabel, 1);
  headerLayout->addLayout(forkLayout);
  headerLayout->addWidget(m_layersButton);
  headerLayout->addWidget(m_animateButton);
  headerLayout->addWidget(m_zoomButton);

  m_header = new QWidget{};
  m_header->setLayout(headerLayout);

  m_contentLayout = new QStackedLayout{};
  m_contentLayout->addWidget(m_canvas);
  m_contentLayout->addWidget(m_messagePanel);
  m_contentLayout->addWidget(m_importPreview);

  auto* layout = new QVBoxLayout{};
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);
  layout->addWidget(m_tabBar);
  layout->addWidget(m_header);
  layout->addWidget(m_newTexturePanel);
  layout->addWidget(m_layerSlidePanel);
  layout->addWidget(m_animationSlidePanel);
  layout->addLayout(m_contentLayout, 1);
  layout->addWidget(m_footer);
  setLayout(layout);

  connect(m_colorButton, &ColorButton::colorChanged, this, [&](const auto& color) {
    m_color = color;
    updatePaletteSelection();
    updateBrushPreview();
  });
  m_colorButton->setColor(m_color);

  connect(m_tabBar, &TextureTabBar::tabClicked, this, &TextureEditor::setCurrentTab);
  connect(m_tabBar, &TextureTabBar::tabKept, this, [&](const auto index) {
    m_tabs[index].keep = true;
    updateTabs();
  });
  connect(m_tabBar, &TextureTabBar::tabCloseRequested, this, &TextureEditor::closeTab);
  connect(m_tabBar, &TextureTabBar::newTabClicked, this, &TextureEditor::openNewTab);
  connect(m_tabBar, &TextureTabBar::lockToggled, this, [&](const auto isLocked) {
    if (!isLocked)
    {
      followMap();
    }
    else if (m_currentTab)
    {
      m_tabs[*m_currentTab].keep = true;
      updateTabs();
    }
  });

  connect(
    m_toolOptions,
    &PaintToolOptions::brushChanged,
    this,
    &TextureEditor::updateBrushPreview);
  connect(m_toolOptions, &PaintToolOptions::turnClicked, this, [&](const auto clockwise) {
    changeSelection([&](auto& document) {
      return m_selection.turn(document, clockwise, m_tilesButton->isChecked());
    });
  });
  connect(
    m_toolOptions, &PaintToolOptions::flipClicked, this, [&](const auto horizontally) {
      changeSelection([&](auto& document) {
        return m_selection.flip(document, horizontally, m_tilesButton->isChecked());
      });
    });
  connect(
    m_toolOptions, &PaintToolOptions::finished, this, [&]() { m_canvas->setFocus(); });

  connect(m_resizeButton, &QToolButton::clicked, this, [&](const bool checked) {
    if (checked)
    {
      startResizing();
    }
    else
    {
      stopResizing();
    }
  });
  connect(m_resizePanel, &ResizePanel::textureSizeChanged, this, [&](const auto& size) {
    // The top left corner stays where it was dragged
    const auto& rect = m_canvas->resizeRect();
    m_canvas->setResizeRect({rect.x, rect.y, size.width(), size.height()});
  });
  connect(m_resizePanel, &ResizePanel::accepted, this, [&]() {
    applyResizing();
    m_canvas->setFocus();
  });
  connect(m_resizePanel, &ResizePanel::cancelled, this, [&]() {
    stopResizing();
    m_canvas->setFocus();
  });
  connect(m_canvas, &PaintCanvas::resizeRectChanged, this, [&](const auto& rect) {
    m_resizePanel->setTextureSize({rect.width, rect.height});
  });

  connect(m_colorTable, &ColorTable::colorTableSelected, this, [&](const auto& color) {
    setColor(color);
    m_canvas->setFocus();
  });
  connect(m_rampButton, &QToolButton::toggled, this, [&](const bool checked) {
    if (checked && m_rampPanel->settings() == paint::RampSettings{})
    {
      // The first time, the shades of the current colour are a good example
      m_rampPanel->setMiddle(m_color);
    }
    m_rampSlidePanel->setOpen(checked);
  });
  connect(m_rampPanel, &ColorRampPanel::colorClicked, this, [&](const auto& color) {
    setColor(color);
    m_canvas->setFocus();
  });
  connect(m_rampPanel, &ColorRampPanel::middleRequested, this, [&]() {
    m_rampPanel->setMiddle(m_color);
    m_canvas->setFocus();
  });
  connect(m_rampPanel, &ColorRampPanel::addClicked, this, [&]() {
    auto colors = std::vector<QColor>{};
    for (const auto& color : paint::makeRamp(m_rampPanel->settings()))
    {
      colors.push_back(toQColor(color));
    }
    addToPalette(colors);
    m_canvas->setFocus();
  });
  connect(m_toolBar, &PaintToolBar::toolClicked, this, [&]() {
    setTool(m_toolBar->tool());
    // So that the shortcuts of the canvas work from now on
    m_canvas->setFocus();
  });

  connect(m_forkButton, &QToolButton::clicked, this, [&]() { fork(); });
  connect(
    m_newTextureForm,
    &NewTextureForm::textureChanged,
    this,
    &TextureEditor::updateFormMessage);
  connect(m_newTextureForm, &NewTextureForm::importOptionsChanged, this, [&]() {
    if (const auto options = m_newTextureForm->importOptions(); options && isImporting())
    {
      m_importPreview->setOptions(*options);
    }
    updateFormMessage();
  });
  connect(
    m_newTextureForm, &NewTextureForm::accepted, this, &TextureEditor::createTexture);
  connect(m_newTextureForm, &NewTextureForm::cancelled, this, &TextureEditor::closeForm);

  connect(m_tilesButton, &QToolButton::toggled, this, [&](const bool checked) {
    m_canvas->finishStroke();
    if (const auto* paintDocument = this->paintDocument())
    {
      // It can cross the edges only while the texture is repeated
      setSelection(clampMask(m_selection.mask(), paintDocument->bounds(), !checked));
    }
    m_canvas->setTiled(checked);
  });
  for (auto* button : {m_mirrorXButton, m_mirrorYButton})
  {
    connect(button, &QToolButton::toggled, this, [&]() {
      m_canvas->finishStroke();
      m_canvas->setMirrorLines(
        m_mirrorXButton->isChecked(), m_mirrorYButton->isChecked());
    });
  }
  for (auto* button :
       {m_resizeButton,
        m_rampButton,
        m_pixelPerfectButton,
        m_tilesButton,
        m_mirrorXButton,
        m_mirrorYButton})
  {
    // So that the shortcuts of the canvas work from now on
    connect(button, &QToolButton::clicked, this, [&]() { m_canvas->setFocus(); });
  }
  connect(
    m_layersButton, &QToolButton::toggled, this, &TextureEditor::updateLayerPanelOpen);
  connect(m_layerPanel, &PaintLayerPanel::layerAdded, this, &TextureEditor::addLayer);
  connect(
    m_layerPanel,
    &PaintLayerPanel::opacityChanged,
    this,
    &TextureEditor::setLayerOpacity);

  auto* layerList = &m_layerPanel->list();
  connect(
    layerList, &PaintLayerList::layerSelected, this, &TextureEditor::setActiveLayer);
  connect(layerList, &PaintLayerList::layerRemoved, this, &TextureEditor::removeLayer);
  connect(
    layerList,
    &PaintLayerList::layerHidden,
    this,
    [&](const auto layer, const auto hidden) {
      editLayers(
        [&](auto& document) { return document.setLayerVisible(layer, !hidden); });
    });
  connect(
    layerList,
    &PaintLayerList::layerRenamed,
    this,
    [&](const auto layer, const auto& name) {
      editLayers(
        [&](auto& document) { return document.setLayerName(layer, name.toStdString()); });
    });
  connect(
    layerList,
    &PaintLayerList::layerMoved,
    this,
    [&](const auto layer, const auto newIndex) {
      editLayers([&](auto& document) { return document.moveLayer(layer, newIndex); });
    });
  connect(layerList, &PaintLayerList::layerMergedDown, this, [&](const auto layer) {
    editLayers([&](auto& document) { return document.mergeLayerDown(layer); });
    setActiveLayer(layer - 1);
  });
  connect(layerList, &PaintLayerList::finished, this, [&]() { m_canvas->setFocus(); });

  connect(
    m_animateButton, &QToolButton::clicked, this, &TextureEditor::toggleAnimationPanel);
  connect(
    m_animateButton,
    &QToolButton::toggled,
    this,
    &TextureEditor::updateAnimationPanelOpen);
  connect(m_animationPanel, &AnimationPanel::playClicked, this, [&]() {
    setPlaying(!isPlaying());
    m_canvas->setFocus();
  });
  connect(m_animationPanel, &AnimationPanel::frameAdded, this, [&]() {
    const auto newFrame = m_currentFrame + 1;
    editLayers([&](auto& document) { return document.addFrame(newFrame); });
    setCurrentFrame(newFrame);
  });
  connect(m_animationPanel, &AnimationPanel::animationRemoved, this, [&]() {
    setCurrentFrame(0);
    editLayers([](auto& document) { return document.removeAnimation(); });
    m_canvas->setFocus();
  });
  connect(
    m_animationPanel,
    &AnimationPanel::settingsChanged,
    this,
    &TextureEditor::setAnimation);

  auto* frameList = &m_animationPanel->list();
  connect(
    frameList, &PaintFrameList::frameSelected, this, &TextureEditor::setCurrentFrame);
  connect(frameList, &PaintFrameList::frameDuplicated, this, [&](const auto frame) {
    if (paintDocument()->frameCount() < AnimationPanel::maxFrameCount(*paintDocument()))
    {
      editLayers([&](auto& document) { return document.duplicateFrame(frame); });
      setCurrentFrame(frame + 1);
    }
  });
  connect(frameList, &PaintFrameList::frameRemoved, this, [&](const auto frame) {
    setPlaying(false);
    editLayers([&](auto& document) { return document.removeFrame(frame); });
  });
  connect(
    frameList,
    &PaintFrameList::frameMoved,
    this,
    [&](const auto frame, const auto newIndex) {
      setPlaying(false);
      editLayers([&](auto& document) { return document.moveFrame(frame, newIndex); });
    });
  connect(frameList, &PaintFrameList::finished, this, [&]() { m_canvas->setFocus(); });

  connect(m_zoomButton, &QToolButton::clicked, m_canvas, &PaintCanvas::zoomToFit);
  connect(m_canvas, &PaintCanvas::zoomChanged, this, &TextureEditor::updateZoom);
  connect(m_canvas, &PaintCanvas::reshapeStarted, this, &TextureEditor::startReshape);
  connect(m_canvas, &PaintCanvas::reshaped, this, &TextureEditor::continueReshape);
  connect(m_canvas, &PaintCanvas::strokeStarted, this, &TextureEditor::startStroke);
  connect(m_canvas, &PaintCanvas::strokeContinued, this, &TextureEditor::continueStroke);
  connect(m_canvas, &PaintCanvas::strokeFinished, this, &TextureEditor::finishStroke);
  connect(m_canvas, &PaintCanvas::strokeCancelled, this, &TextureEditor::cancelStroke);
  updateZoom();
  updateBrushPreview();
}

void TextureEditor::connectObservers()
{
  m_notifierConnection += m_document.currentMaterialNameDidChangeNotifier.connect(
    [&]() { followCurrentMaterial(); });
  m_notifierConnection += m_document.documentWasLoadedNotifier.connect([&]() {
    removeTabs([](const auto) { return true; });
    followMap();
  });
  m_notifierConnection +=
    m_document.assetsDidChangeNotifier.connect([&]() { updateTabsAfterReload(); });
  m_notifierConnection +=
    m_document.selectionDidChangeNotifier.connect([&](const auto& change) {
      followSelection(change);
      updateFormFaces();
      updateFormMessage();
      updateFaceOutline();
    });
  for (auto* notifier :
       {&m_document.nodesWereAddedNotifier,
        &m_document.nodesWereRemovedNotifier,
        &m_document.nodesDidChangeNotifier})
  {
    m_notifierConnection += notifier->connect([&](const auto&) { updateFaceOutline(); });
  }

  m_notifierConnection +=
    PreferenceManager::instance().preferenceDidChangeNotifier.connect(
      [&](const auto& path) {
        if (path == Preferences::AnimatedTextures.path)
        {
          animatedTexturesPreferenceDidChange();
        }
      });

  m_notifierConnection += m_paintSession.materialWasRenamedNotifier.connect(
    [&](const auto& oldName, const auto& newName) {
      for (auto* name : {&m_materialName, &m_lastMaterialName})
      {
        if (kdl::ci::str_is_equal(*name, oldName))
        {
          *name = newName;
        }
      }
      if (const auto index = findTab(oldName))
      {
        m_tabs[*index].materialName = newName;
      }
    });
  m_notifierConnection +=
    m_paintSession.materialWillBeRemovedNotifier.connect([&](const auto& name) {
      if (const auto index = findTab(name))
      {
        if (index == m_currentTab)
        {
          m_canvas->finishStroke();
        }
        removeTabs([&](const auto i) { return i == *index; });
      }
    });

  m_notifierConnection += m_paintSession.paintDocumentDidChangeNotifier.connect(
    [&](const auto& changedDocument, const auto& rect) {
      updateTabs();
      if (&changedDocument == paintDocument())
      {
        if (!m_isEditingSelection && !changedDocument.strokeActive())
        {
          m_selection.release();
          updateSelection();
        }
        if (!changedDocument.strokeActive())
        {
          findActiveImage();
          showFrame();
        }
        m_canvas->documentDidChange(rect);
        updateDocumentSize();
        updateName();
        updateLayers();
        updateFormMessage();
        emit undoStateChanged();

        if (
          rect == changedDocument.bounds() && !changedDocument.canUndo()
          && !changedDocument.canRedo() && !changedDocument.strokeActive())
        {
          // The document was loaded again
          updatePalette();
          setSelection({});
        }
      }
    });
}

const paint::PaintDocument* TextureEditor::paintDocument() const
{
  return m_materialName.empty() ? nullptr : m_paintSession.document(m_materialName);
}

void TextureEditor::followMap()
{
  followCurrentMaterial();
  followSelection({});
}

/** Finds the materials in the order in which their last faces were selected. */
std::vector<std::string> TextureEditor::selectedMaterials() const
{
  const auto faces = m_document.map().selection().allBrushFaces();

  auto result = std::vector<std::string>{};
  auto seen = std::unordered_set<std::string_view>{};
  for (const auto& handle : faces | std::views::reverse)
  {
    const auto& name = handle.face().materialName();
    if (
      seen.insert(name).second && canShow(name)
      && std::ranges::none_of(
        result, [&](const auto& other) { return kdl::ci::str_is_equal(name, other); }))
    {
      result.push_back(name);
      if (result.size() == MaxSelectedMaterials)
      {
        break;
      }
    }
  }
  std::ranges::reverse(result);
  return result;
}

bool TextureEditor::canShow(const std::string& materialName) const
{
  return materialName != mdl::BrushFace::NoMaterialName && materialExists(materialName);
}

void TextureEditor::followSelection(const mdl::SelectionChange& change)
{
  if (isVisible())
  {
    auto materialNames = selectedMaterials();

    // The selection isn't in the order in which it was made
    if (!change.selectedBrushFaces.empty())
    {
      moveToEnd(materialNames, change.selectedBrushFaces.back().face().materialName());
    }
    else if (!change.selectedNodes.empty())
    {
      if (
        const auto* brushNode =
          dynamic_cast<const mdl::BrushNode*>(change.selectedNodes.back()))
      {
        moveToEnd(materialNames, brushNode->brush().faces().back().materialName());
      }
    }
    showMaterials(materialNames);
  }
}

void TextureEditor::followCurrentMaterial()
{
  if (isVisible())
  {
    // Selecting faces also changes the current material, and that must not close the tabs
    // of the other selected faces
    const auto& name = m_document.map().currentMaterialName();
    auto materialNames = selectedMaterials();
    if (moveToEnd(materialNames, name))
    {
      showMaterials(materialNames);
    }
    else if (canShow(name))
    {
      showMaterials({name});
    }
  }
}

void TextureEditor::showMaterials(const std::vector<std::string>& names)
{
  if (names.empty())
  {
    return;
  }

  const auto stays = [&](const auto& name) {
    return std::ranges::any_of(
      names, [&](const auto& other) { return kdl::ci::str_is_equal(name, other); });
  };

  for (const auto& name : names)
  {
    if (!findTab(name))
    {
      m_tabs.push_back({name});
    }
  }

  if (!m_currentTab || !locked())
  {
    setCurrentTab(findTab(names.back()));
  }
  removeTabs([&](const auto index) {
    return index != m_currentTab && isTemporary(m_tabs[index])
           && !stays(m_tabs[index].materialName);
  });
}

std::optional<size_t> TextureEditor::findTab(const std::string& materialName) const
{
  const auto it = std::ranges::find_if(m_tabs, [&](const auto& tab) {
    return kdl::ci::str_is_equal(tab.materialName, materialName);
  });
  return it != m_tabs.end() ? std::optional{size_t(it - m_tabs.begin())} : std::nullopt;
}

bool TextureEditor::isTemporary(const Tab& tab) const
{
  const auto* document = m_paintSession.document(tab.materialName);
  return !tab.keep
         && !(
           document
           && (m_paintSession.isModified(tab.materialName) || document->canUndo()
               || document->canRedo()));
}

/** If the current tab is removed, the one that takes its place is shown. */
void TextureEditor::removeTabs(const std::function<bool(size_t)>& shouldRemove)
{
  auto tabs = std::vector<Tab>{};
  auto currentTab = std::optional<size_t>{};
  auto currentRemoved = false;
  for (size_t i = 0; i < m_tabs.size(); ++i)
  {
    if (i == m_currentTab)
    {
      currentTab = tabs.size();
      currentRemoved = shouldRemove(i);
    }
    if (!shouldRemove(i))
    {
      tabs.push_back(std::move(m_tabs[i]));
    }
  }

  if (currentRemoved)
  {
    closeMaterial();
    currentTab =
      tabs.empty() ? std::nullopt : std::optional{std::min(*currentTab, tabs.size() - 1)};
  }
  m_tabs = std::move(tabs);
  m_currentTab = currentTab;
  if (currentRemoved)
  {
    showCurrentTab();
  }
  updateTabs();
}

void TextureEditor::setCurrentTab(const std::optional<size_t> index)
{
  if (index != m_currentTab)
  {
    const auto oldTab = m_currentTab;
    if (oldTab && !m_materialName.empty())
    {
      m_canvas->finishStroke();
      m_tabs[*oldTab].activeLayer = m_activeLayer;
      m_tabs[*oldTab].currentFrame = m_currentFrame;
      m_tabs[*oldTab].view = m_canvas->viewState();
    }
    closeMaterial();
    m_currentTab = index;
    showCurrentTab();

    if (oldTab && m_tabs[*oldTab].materialName.empty())
    {
      removeTabs([&](const auto i) { return i == *oldTab; });
    }
  }
  updateTabs();
}

void TextureEditor::closeTab(const size_t index)
{
  const auto name = m_tabs[index].materialName;
  const auto isCurrent = index == m_currentTab;
  if (isCurrent)
  {
    m_canvas->finishStroke();
  }
  if (m_paintSession.isDraft(name))
  {
    // Also closes the tab
    m_fileActions->discardDraft(name);
    return;
  }
  if (m_paintSession.isModified(name))
  {
    m_document.logger().info()
      << "The unsaved changes to texture " << name
      << " are kept until the map is closed. Select the texture to see them again.";
  }
  removeTabs([&](const auto i) { return i == index; });
}

void TextureEditor::openNewTab()
{
  if (m_newTexturePanel->isOpen())
  {
    closeForm();
  }
  auto index = findTab("");
  if (!index)
  {
    m_tabs.push_back({});
    index = m_tabs.size() - 1;
  }
  setCurrentTab(index);
}

void TextureEditor::updateTabs()
{
  auto tabs = std::vector<TextureTab>{};
  for (const auto& tab : m_tabs)
  {
    tabs.push_back(
      {tab.materialName,
       m_paintSession.isModified(tab.materialName),
       !tab.materialName.empty() && isTemporary(tab),
       m_paintSession.isDraft(tab.materialName)});
  }
  m_tabBar->setTabs(std::move(tabs), m_currentTab);
}

void TextureEditor::updateTabsAfterReload()
{
  if (!isVisible())
  {
    return;
  }

  removeTabs([&](const auto index) {
    const auto& name = m_tabs[index].materialName;
    return !name.empty() && !materialExists(name) && !m_paintSession.isModified(name);
  });
  if (!m_currentTab)
  {
    followMap();
  }
  showCurrentTab();
}

void TextureEditor::showCurrentTab()
{
  if (!isVisible())
  {
    return;
  }

  const auto materialName =
    m_currentTab ? m_tabs[*m_currentTab].materialName : std::string{};
  updateSaveError();
  if (!materialName.empty() && materialName == m_materialName)
  {
    updateName();
    updateAnimation();
    return;
  }

  closeMaterial();
  if (!m_currentTab)
  {
    showMessage(tr("Select a face in the map or a texture in the browser to edit it."));
    return;
  }
  if (materialName.empty())
  {
    showMessage(tr("Create a blank texture, or make one from an image."));
    return;
  }

  m_paintSession.open(materialName) | kdl::transform([&](const auto* document) {
    const auto& tab = m_tabs[*m_currentTab];
    m_materialName = materialName;
    m_lastMaterialName = materialName;
    m_canvas->setDocument(document);
    updateDocumentSize();
    m_activeLayer = tab.activeLayer && *tab.activeLayer < document->layers().size()
                      ? *tab.activeLayer
                      : initialLayer(*document);
    m_currentFrame = std::min(tab.currentFrame, document->frameCount() - 1);
    m_activeImage = nullptr;
    m_replaceableStep = std::nullopt;
    showFrame();
    updateName();
    updateLayers();
    updateContent();
    updatePalette();
    if (tab.view)
    {
      m_canvas->setViewState(*tab.view);
    }
    emit undoStateChanged();
  }) | kdl::transform_error([&](const auto& e) {
    showMessage(
      tr("\"%1\" cannot be edited.\n%2")
        .arg(QString::fromStdString(materialName), QString::fromStdString(e.msg)));
  });
}

void TextureEditor::updateSaveError()
{
  const auto materialName =
    m_currentTab ? m_tabs[*m_currentTab].materialName : std::string{};
  m_saveError = !materialExists(materialName)
                  ? QString{}
                  : m_paintSession.checkSavable(materialName) | kdl::transform([]() {
                      return QString{};
                    }) | kdl::transform_error([](const auto& e) {
                      return QString::fromStdString(e.msg);
                    }) | kdl::value();
  m_animationError = !materialExists(materialName)
                       ? QString{}
                       : m_paintSession.checkAnimatable(materialName)
                           | kdl::transform([]() { return QString{}; })
                           | kdl::transform_error(
                             [](const auto& e) { return QString::fromStdString(e.msg); })
                           | kdl::value();
}

void TextureEditor::closeMaterial()
{
  if (!m_materialName.empty())
  {
    setPlaying(false);
    if (paintDocument())
    {
      // The map views only show other frames while the texture is edited
      m_paintSession.show(m_materialName, {});
    }
    m_canvas->setDocument(nullptr);
    updateResizing();
    setSelection({});
    m_layerPanel->setDocument(nullptr, 0);
    m_animationPanel->setDocument(nullptr, 0);
    const auto materialName = std::exchange(m_materialName, std::string{});
    m_paintSession.close(materialName);
    emit undoStateChanged();
  }
}

void TextureEditor::updateContent()
{
  const auto hasMaterial = !m_materialName.empty();
  auto* content = isImporting() ? static_cast<QWidget*>(m_importPreview)
                  : hasMaterial ? static_cast<QWidget*>(m_canvas)
                                : m_messagePanel;
  if (content != m_contentLayout->currentWidget())
  {
    crossFade(*this, m_contentLayout->geometry());
    m_contentLayout->setCurrentWidget(content);
    if (content != m_importPreview)
    {
      m_importPreview->clear();
    }
    emit undoStateChanged();
  }

  m_header->setVisible(hasMaterial);
  m_footer->setVisible(hasMaterial);
  // They belong to the texture, which cannot be seen during an import
  m_header->setEnabled(!isImporting());
  m_footer->setEnabled(!isImporting());
  updateLayerPanelOpen();
  updateAnimationPanelOpen();
  updateFaceOutline();
}

void TextureEditor::showMessage(const QString& message)
{
  m_messageLabel->setText(message);
  updateContent();
}

void TextureEditor::updateName()
{
  const auto name = QString::fromStdString(m_materialName);
  const auto isModified = m_paintSession.isModified(m_materialName);
  const auto isDraft = m_paintSession.isDraft(m_materialName);

  // There isn't much space, so the mark comes first
  m_nameLabel->setToolTip(
    !m_saveError.isEmpty() ? tr("%1\n%2\nFork it to save a copy.").arg(name, m_saveError)
    : isDraft
      ? tr("%1\nThis new texture isn't saved yet. Closing its tab discards it.").arg(name)
    : isModified ? tr("%1\nThis texture has unsaved changes.").arg(name)
                 : name);
  m_nameLabel->setText(
    !m_saveError.isEmpty() ? tr("%1 (cannot be saved)").arg(name)
    : isDraft              ? tr("\u2022 %1 (not saved yet)").arg(name)
    : isModified           ? tr("\u2022 %1").arg(name)
                           : name);
}

void TextureEditor::findActiveImage()
{
  const auto& layers = paintDocument()->layers();
  const auto frameCount = paintDocument()->frameCount();
  for (size_t layer = 0; layer < layers.size(); ++layer)
  {
    for (size_t frame = 0; frame < frameCount; ++frame)
    {
      if (&layers[layer].image(frame) == m_activeImage)
      {
        m_activeLayer = layer;
        m_currentFrame = frame;
        return;
      }
    }
  }

  m_activeLayer = std::min(m_activeLayer, layers.size() - 1);
  m_currentFrame = std::min(m_currentFrame, frameCount - 1);
  m_activeImage = &layers[m_activeLayer].image(m_currentFrame);
}

void TextureEditor::updateLayers()
{
  const auto* document = paintDocument();
  if (!document || document->strokeActive())
  {
    // The thumbnails can wait until the end of the stroke
    return;
  }

  findActiveImage();
  const auto& layers = document->layers();
  m_layerPanel->setDocument(document, m_activeLayer, m_currentFrame);
  m_layersButton->setText(
    layers.size() > 1 ? tr("Layers (%1)").arg(layers.size()) : tr("Layers"));
  m_layersButton->setToolTip(
    tr("Show the layers (L)\nStrokes go to \"%1\"")
      .arg(QString::fromStdString(layers[m_activeLayer].name())));
  updateAnimation();
}

void TextureEditor::updateLayerPanelOpen()
{
  m_layerSlidePanel->setOpen(
    m_layersButton->isChecked() && !m_materialName.empty() && !isImporting());
  if (!m_layerSlidePanel->isOpen() && m_layerSlidePanel->isAncestorOf(focusWidget()))
  {
    m_canvas->setFocus();
  }
}

void TextureEditor::showFrame()
{
  if (const auto* document = paintDocument())
  {
    auto shownFrame = ShownFrame{m_currentFrame};
    if (m_playback)
    {
      shownFrame.frame = std::min(size_t(m_playback->frame), document->frameCount() - 1);
      shownFrame.scrollX =
        paint::wrapPosition(int(std::lround(m_playback->scrollX)), document->width());
      shownFrame.scrollY =
        paint::wrapPosition(int(std::lround(m_playback->scrollY)), document->height());
    }
    m_canvas->setShownFrame(shownFrame);
    m_paintSession.show(m_materialName, shownFrame);
    m_animationPanel->list().setPlayingFrame(
      m_playback ? std::optional{shownFrame.frame} : std::nullopt);
  }
}

void TextureEditor::continuePlaying()
{
  const auto* document = paintDocument();
  if (!document || !AnimationPanel::canPlay(*document))
  {
    setPlaying(false);
    return;
  }

  // Continues from the current position, so that nothing jumps when a value changes
  const auto seconds = double(m_playbackClock.nsecsElapsed()) / 1e9;
  m_playbackClock.restart();
  const auto& settings = *document->animation();
  m_playback->frame = std::fmod(
    m_playback->frame + settings.framesPerSecond * seconds,
    double(document->frameCount()));
  m_playback->scrollX =
    std::fmod(m_playback->scrollX + settings.scrollX * seconds, document->width());
  m_playback->scrollY =
    std::fmod(m_playback->scrollY + settings.scrollY * seconds, document->height());
  showFrame();
}

void TextureEditor::updateAnimation()
{
  if (const auto* document = paintDocument(); document && !document->strokeActive())
  {
    if (m_animationSlidePanel->isOpen())
    {
      m_animationPanel->setDocument(document, m_currentFrame);
    }

    const auto frameCount = document->frameCount();
    const auto canAnimate = m_animationError.isEmpty() || document->animation();
    m_animateButton->setText(
      frameCount > 1 ? tr("Animate (%1/%2)").arg(m_currentFrame + 1).arg(frameCount)
                     : tr("Animate"));
    m_animateButton->setEnabled(canAnimate);
    m_animateButton->setToolTip(
      canAnimate ? tr("Make this texture move (A)") : m_animationError);
    updateAnimationPanelOpen();
  }
}

void TextureEditor::updateAnimationPanelOpen()
{
  const auto wasOpen = m_animationSlidePanel->isOpen();
  const auto isOpen =
    m_animateButton->isChecked() && m_animateButton->isEnabledTo(m_header)
    && pref(Preferences::AnimatedTextures) && !m_materialName.empty() && !isImporting();
  m_animationSlidePanel->setOpen(isOpen);
  if (isOpen && !wasOpen)
  {
    m_animationPanel->setDocument(paintDocument(), m_currentFrame);
  }
  if (!isOpen)
  {
    // Nothing would show how to stop it
    setPlaying(false);
    if (m_animationSlidePanel->isAncestorOf(focusWidget()))
    {
      m_canvas->setFocus();
    }
  }
}

/** The button was clicked, so it already has its new state. */
void TextureEditor::toggleAnimationPanel()
{
  if (m_animateButton->isChecked() && !pref(Preferences::AnimatedTextures))
  {
    m_animateButton->setChecked(false);
    askToTurnOnAnimations();
  }
}

void TextureEditor::askToTurnOnAnimations()
{
  auto* messageBox = new QMessageBox{this};
  messageBox->setObjectName("TextureEditor_TurnOnAnimations");
  messageBox->setAttribute(Qt::WA_DeleteOnClose);
  messageBox->setText(tr("Turn on animated textures?"));
  messageBox->setInformativeText(tr(
    "They only move in Godot, with Qodot or another map loader that uses a Godot "
    "material (.tres) with the same name as the texture. Everywhere else, the texture "
    "stays still and shows its first frame."));
  auto* turnOnButton = messageBox->addButton(tr("Turn On"), QMessageBox::AcceptRole);
  messageBox->addButton(QMessageBox::Cancel);
  messageBox->setDefaultButton(turnOnButton);
  connect(turnOnButton, &QPushButton::clicked, this, [&]() {
    auto& prefs = PreferenceManager::instance();
    prefs.set(Preferences::AnimatedTextures, true);
    prefs.saveChanges();
    m_animateButton->setChecked(true);
    m_canvas->setFocus();
  });
  messageBox->open();
}

void TextureEditor::animatedTexturesPreferenceDidChange()
{
  if (!pref(Preferences::AnimatedTextures))
  {
    // Without the controls, only the first frame can be edited
    m_animateButton->setChecked(false);
    setCurrentFrame(0);
  }
}

void TextureEditor::setAnimation(
  const paint::AnimationSettings& settings, const bool replacesPrevious)
{
  m_canvas->finishStroke();

  // Several clicks on the arrows of a field are one undo step
  const auto undoPrevious =
    replacesPrevious && m_replaceableStep == ReplaceableStep::Animation;
  m_paintSession.edit(m_materialName, [&](auto& document) {
    if (undoPrevious)
    {
      document.undo();
    }
    m_replaceableStep = document.animation() != settings
                          ? std::optional{ReplaceableStep::Animation}
                          : std::nullopt;
    return document.setAnimation(settings);
  });
}

/** Returns false if the key does nothing with the frames. */
bool TextureEditor::handleFrameKey(QKeyEvent* event)
{
  const auto* document = paintDocument();
  if (
    !document || !pref(Preferences::AnimatedTextures) || m_canvas->strokeActive()
    || (event->modifiers() & ~Qt::KeypadModifier) != Qt::NoModifier)
  {
    return false;
  }

  const auto frameCount = document->frameCount();
  switch (event->key())
  {
  case Qt::Key_Return:
  case Qt::Key_Enter:
    if (!isPlaying() && AnimationPanel::canPlay(*document))
    {
      // It must be visible how to stop it
      m_animateButton->setChecked(true);
    }
    setPlaying(!isPlaying());
    return true;
  case Qt::Key_Left:
    setCurrentFrame((m_currentFrame + frameCount - 1) % frameCount);
    return true;
  case Qt::Key_Right:
    setCurrentFrame((m_currentFrame + 1) % frameCount);
    return true;
  default:
    return false;
  }
}

void TextureEditor::editLayers(
  const std::function<paint::PaintRect(paint::PaintDocument&)>& edit)
{
  m_canvas->finishStroke();
  m_replaceableStep = std::nullopt;
  m_paintSession.edit(m_materialName, edit);
}

void TextureEditor::addLayer()
{
  const auto newLayer = m_activeLayer + 1;
  editLayers(
    [&](auto& document) { return document.addLayer(newLayer, newLayerName(document)); });
  setActiveLayer(newLayer);
}

void TextureEditor::removeLayer(const size_t layer)
{
  const auto isActive = layer == m_activeLayer;
  editLayers([&](auto& document) { return document.removeLayer(layer); });
  if (isActive && layer > 0)
  {
    setActiveLayer(layer - 1);
  }
}

void TextureEditor::setLayerOpacity(const uint8_t opacity, const bool replacesPrevious)
{
  m_canvas->finishStroke();

  // One drag of the slider is one undo step
  const auto undoPrevious =
    replacesPrevious && m_replaceableStep == ReplaceableStep::Opacity;
  m_paintSession.edit(m_materialName, [&](auto& document) {
    const auto undoRect = undoPrevious ? document.undo() : paint::PaintRect{};
    const auto rect = document.setLayerOpacity(m_activeLayer, opacity);
    m_replaceableStep =
      rect.empty() ? std::nullopt : std::optional{ReplaceableStep::Opacity};
    return merge(undoRect, rect);
  });
}

/** Shows the fields for the size instead of the options of the tool, or the options. */
void TextureEditor::updateResizing()
{
  auto* page = isResizing() ? static_cast<QWidget*>(m_resizePanel)
                            : static_cast<QWidget*>(m_toolOptions);
  m_resizeButton->setChecked(isResizing());
  if (page != m_optionsLayout->currentWidget())
  {
    if (m_resizePanel->isAncestorOf(focusWidget()))
    {
      m_canvas->setFocus();
    }
    crossFade(*m_footer, m_optionsLayout->geometry());
    m_optionsLayout->setCurrentWidget(page);
    emit undoStateChanged();
  }
}

/** Updates everything that belongs to the old size if the document has a new one. */
void TextureEditor::updateDocumentSize()
{
  const auto bounds = paintDocument()->bounds();
  if (bounds != m_documentBounds)
  {
    m_documentBounds = bounds;
    m_resizeButton->setToolTip(
      tr("Change the size of the texture (C)\nIt has %1 \u00d7 %2 pixels")
        .arg(bounds.width)
        .arg(bounds.height));
    setSelection({});
    updateResizing();
    updateFaceOutline();
  }
}

/** Returns false if the key does something else. */
bool TextureEditor::handleResizeKey(QKeyEvent* event)
{
  if ((event->modifiers() & ~Qt::KeypadModifier) != Qt::NoModifier)
  {
    return false;
  }

  switch (event->key())
  {
  case Qt::Key_Return:
  case Qt::Key_Enter:
    applyResizing();
    return true;
  case Qt::Key_Escape:
  case Qt::Key_C:
    stopResizing();
    return true;
  default:
    return false;
  }
}

bool TextureEditor::isImporting() const
{
  return m_newTexturePanel->isOpen()
         && m_newTextureForm->mode() == NewTextureForm::Mode::Import;
}

bool TextureEditor::materialExists(const std::string& materialName) const
{
  return m_document.map().assetManager().materialManager().material(materialName)
         != nullptr;
}

void TextureEditor::updateForm()
{
  updateFormFaces();
  updateFormMessage();
  updateContent();
}

void TextureEditor::updateFormFaces()
{
  if (m_newTexturePanel->isOpen())
  {
    m_newTextureForm->setSelectedFaceCount(
      m_document.map().selection().allBrushFaces().size());
  }
}

void TextureEditor::updateFormMessage()
{
  if (m_newTexturePanel->isOpen())
  {
    if (!m_newTextureForm->textureSize())
    {
      m_newTextureForm->setError(tr("Enter a size like 64 x 128, up to 4096 x 4096."));
    }
    else
    {
      m_newTextureForm->setHint(
        m_newTextureForm->cropsImage()
          ? tr("Drag the image to choose the part that is used.")
          : QString{});
    }
  }
}

void TextureEditor::updateForkMenu()
{
  auto& map = m_document.map();
  const auto selectedFaces = mdl::selectedFacesWithMaterial(map, m_materialName).size();
  const auto allFaces = mdl::facesWithMaterial(map, m_materialName).size();
  const auto addAction = [&](const QString& text, const ForkTarget target) {
    return m_forkMenu->addAction(text, this, [this, target]() { fork(target); });
  };

  m_forkMenu->clear();
  addAction(tr("Only the Part on the Selected Face"), ForkTarget::SelectedFace)
    ->setEnabled(m_fileActions->selectedFace(m_materialName).has_value());
  m_forkMenu->addSeparator();
  addAction(
    tr("Whole Texture, for Selected Faces (%1)").arg(selectedFaces),
    ForkTarget::SelectedFaces)
    ->setEnabled(selectedFaces > 0);
  addAction(tr("Whole Texture, for All Faces (%1)").arg(allFaces), ForkTarget::AllFaces)
    ->setEnabled(allFaces > 0);
  addAction(tr("Whole Texture, for No Faces"), ForkTarget::NoFaces);
}

void TextureEditor::updateFaceOutline()
{
  const auto* document = paintDocument();
  if (!document || !isVisible())
  {
    return;
  }

  auto face = m_fileActions->selectedFace(m_materialName);
  if (!face)
  {
    const auto faces = mdl::facesWithMaterial(m_document.map(), m_materialName);
    if (faces.size() == 1)
    {
      face = faces.front();
    }
  }

  auto outline = QPolygonF{};
  if (face)
  {
    mdl::faceTextureArea(face->face()) | kdl::transform([&](const auto& area) {
      // The copy of the texture in which the face starts
      const auto x = paint::wrapPosition(area.x, document->width());
      const auto y = paint::wrapPosition(area.y, document->height());
      if (x + area.width <= document->width() && y + area.height <= document->height())
      {
        for (const auto& vertex : mdl::faceTextureVertices(face->face()))
        {
          outline << QPointF{vertex.x() - area.x + x, vertex.y() - area.y + y};
        }
      }
    }) | kdl::transform_error([](const auto&) {
      // Such a face has no part of the texture that could be outlined
    });
  }
  m_canvas->setFaceOutline(outline);
}

void TextureEditor::createTexture()
{
  m_canvas->finishStroke();

  const auto isImport = isImporting();
  m_fileActions->create(
    isImport ? m_importName : "new",
    m_lastMaterialName,
    m_newTextureForm->useOnSelectedFaces(),
    [&](const auto& draftName) {
      const auto size = m_newTextureForm->textureSize();
      return isImport ? m_paintSession.create(draftName, m_importPreview->result())
                      : m_paintSession.create(draftName, size->width, size->height);
    })
    | kdl::transform([&](const auto& draftName) {
        m_newTexturePanel->setOpen(false);
        openMaterial(draftName);
        updateContent();
        m_canvas->setFocus();
      })
    | kdl::transform_error(
      [&](const auto& e) { m_newTextureForm->setError(QString::fromStdString(e.msg)); });
}

void TextureEditor::closeForm()
{
  m_newTexturePanel->setOpen(false);
  updateContent();
  m_canvas->setFocus();
}

void TextureEditor::updateZoom()
{
  m_zoomButton->setText(tr("%1%").arg(qRound(m_canvas->zoom() * 100.0)));
}

void TextureEditor::updatePalette()
{
  m_colors.clear();
  if (const auto* document = paintDocument())
  {
    auto pixels = std::vector<unsigned char>{};
    for (size_t frame = 0; frame < document->frameCount(); ++frame)
    {
      const auto framePixels = document->flatten(document->bounds(), frame);
      pixels.insert(pixels.end(), framePixels.begin(), framePixels.end());
    }
    for (const auto& color : paint::makePalette(pixels, MaxPaletteSize))
    {
      m_colors.push_back(toQColor(color));
    }
  }
  m_colorTable->setColors(m_colors);
  updatePaletteSelection();
}

void TextureEditor::updatePaletteSelection()
{
  m_colorTable->setSelection({opaque(m_color)});
}

void TextureEditor::addToPalette(const std::vector<QColor>& colors)
{
  const auto count = m_colors.size();
  for (const auto& color : colors)
  {
    if (!kdl::ranges::contains(m_colors, color))
    {
      m_colors.push_back(color);
    }
  }
  if (m_colors.size() != count)
  {
    m_colorTable->setColors(m_colors);
    updatePaletteSelection();

    // Shows the new colours, once the table has its new height
    QTimer::singleShot(0, this, [&]() {
      auto* scrollBar = m_palettePanel->verticalScrollBar();
      scrollBar->setValue(scrollBar->maximum());
    });
  }
}

bool TextureEditor::canDrawOnActiveLayer()
{
  const auto& layer = paintDocument()->layers()[m_activeLayer];
  if (!layer.visible())
  {
    m_layerPanel->list().shake(m_activeLayer);
    QToolTip::showText(
      QCursor::pos(),
      tr("The layer \"%1\" is hidden. Show it to draw on it.")
        .arg(QString::fromStdString(layer.name()).toHtmlEscaped()),
      m_canvas);
  }
  return layer.visible();
}

QPoint TextureEditor::shapeEnd(const QPoint& pixel) const
{
  const auto offset = pixel - m_strokeStart;
  const auto width = std::abs(offset.x());
  const auto height = std::abs(offset.y());
  if (!(QGuiApplication::keyboardModifiers() & Qt::ShiftModifier))
  {
    return pixel;
  }
  if (m_strokeTool == PaintTool::Line && width >= 2 * height)
  {
    return {pixel.x(), m_strokeStart.y()};
  }
  if (m_strokeTool == PaintTool::Line && height >= 2 * width)
  {
    return {m_strokeStart.x(), pixel.y()};
  }

  const auto size = std::max(width, height);
  return m_strokeStart
         + QPoint{offset.x() < 0 ? -size : size, offset.y() < 0 ? -size : size};
}

bool TextureEditor::drawShape(const QPoint& pixel)
{
  const auto end = shapeEnd(pixel);
  const auto rect = m_paintSession.edit(m_materialName, [&](auto& document) {
    if (m_strokeTool == PaintTool::Line)
    {
      const auto restored = document.redraw([](auto&) { return paint::PaintRect{}; });
      auto line = paint::FreehandStroke{
        strokeColor(), strokeOptions(), false, m_toolOptions->brush(PaintTool::Line)};
      const auto start = line.lineTo(document, m_strokeStart.x(), m_strokeStart.y());
      const auto rest = line.lineTo(document, end.x(), end.y());
      return merge(restored, merge(start, rest));
    }
    return document.redraw([&](auto& image) {
      const auto shape = rectBetween(m_strokeStart, end);
      return paint::drawTranslucent(
        image,
        strokeColor(),
        m_toolOptions->brush(*m_strokeTool).opacity,
        [&](auto& target, const auto& color) {
          const auto options = strokeOptions();
          const auto filled = m_toolBar->shapeFilled(*m_strokeTool);
          if (m_strokeTool == PaintTool::Ellipse)
          {
            return filled ? target.fillEllipse(shape, color, options)
                          : target.drawEllipse(shape, color, options);
          }
          return filled ? target.fillRect(shape, color, options)
                        : target.drawRect(shape, color, options);
        });
    });
  });
  return !rect.empty();
}

bool TextureEditor::hasTextFocus() const
{
  return m_newTextureForm->isAncestorOf(focusWidget())
         || qobject_cast<QLineEdit*>(focusWidget());
}

void TextureEditor::pastePixels(paint::CopiedPixels pixels)
{
  m_canvas->finishStroke();
  setPlaying(false);
  if (canDrawOnActiveLayer())
  {
    // At the same position, but within the texture, which can be smaller
    const auto* document = paintDocument();
    pixels.x =
      std::clamp(pixels.x, 0, std::max(0, document->width() - pixels.image.width()));
    pixels.y =
      std::clamp(pixels.y, 0, std::max(0, document->height() - pixels.image.height()));

    m_replaceableStep = std::nullopt;
    setTool(PaintTool::Select);
    editSelection([&](auto& doc) {
      doc.beginStroke(m_activeLayer, m_currentFrame);
      const auto rect = m_selection.paste(doc, pixels, m_tilesButton->isChecked());
      doc.endStroke();
      return rect;
    });
    updateSelection();
    m_canvas->setFocus();
  }
}

void TextureEditor::setSelection(const paint::PaintMask& selection)
{
  m_selection.select(selection);
  updateSelection();
}

void TextureEditor::updateSelection()
{
  const auto hadSelection = m_hasSelection;
  m_hasSelection = !m_selection.shape().empty();
  m_canvas->setSelection(
    m_selection.shape(),
    m_selection.isBox() ? std::nullopt : std::optional{m_selection.mask()});
  m_toolOptions->setHasSelection(m_hasSelection);
  if (m_hasSelection != hadSelection)
  {
    // The user can copy now, or not anymore
    emit undoStateChanged();
  }
}

std::optional<paint::PaintMask> TextureEditor::strokeClip() const
{
  return m_selection.shape().empty() ? std::nullopt
                                     : std::optional{clampMask(
                                         m_selection.mask(),
                                         paintDocument()->bounds(),
                                         m_tilesButton->isChecked())};
}

void TextureEditor::updateBrushPreview()
{
  const auto tool = m_toolBar->tool();
  if (tool == PaintTool::Pencil || tool == PaintTool::Line || tool == PaintTool::Eraser)
  {
    const auto brush = m_toolOptions->brush(tool);
    auto color = tool == PaintTool::Eraser ? QColor{Qt::transparent} : m_color;
    color.setAlpha(color.alpha() * brush.opacity / 100);
    m_canvas->setBrushPreview(BrushPreview{brush.size, color});
  }
  else if (
    tool == PaintTool::Noise || tool == PaintTool::Shade || tool == PaintTool::Blur)
  {
    // Only the outline, since the result depends on what is below
    m_canvas->setBrushPreview(
      BrushPreview{m_toolOptions->brush(tool).size, Qt::transparent});
  }
  else
  {
    m_canvas->setBrushPreview(std::nullopt);
  }
}

/** Changes the document without releasing the pixels that were moved. */
paint::PaintRect TextureEditor::editSelection(
  const std::function<paint::PaintRect(paint::PaintDocument&)>& edit)
{
  m_isEditingSelection = true;
  const auto rect = m_paintSession.edit(m_materialName, edit);
  m_isEditingSelection = false;
  return rect;
}

/** Changes the selected pixels in one undo step. */
void TextureEditor::changeSelection(
  const std::function<paint::PaintRect(paint::PaintDocument&)>& change)
{
  m_canvas->finishStroke();
  setPlaying(false);
  if (!m_selection.shape().empty() && canDrawOnActiveLayer())
  {
    m_replaceableStep = std::nullopt;
    editSelection([&](auto& document) {
      document.beginStroke(m_activeLayer, m_currentFrame);
      const auto rect = change(document);
      m_selection.finishMove(document.endStroke());
      return rect;
    });
    updateSelection();
  }
}

void TextureEditor::moveSelection(const int x, const int y)
{
  changeSelection([&](auto& document) {
    return m_selection.move(document, x, y, m_tilesButton->isChecked());
  });
}

void TextureEditor::eraseSelection()
{
  setPlaying(false);
  if (canDrawOnActiveLayer())
  {
    m_replaceableStep = std::nullopt;
    editSelection([&](auto& document) {
      document.beginStroke(m_activeLayer, m_currentFrame);
      const auto rect = m_selection.erase(document, m_tilesButton->isChecked());
      document.endStroke();
      return rect;
    });
    updateSelection();
  }
}

/** Returns false if the key does nothing with the selection. */
bool TextureEditor::handleSelectionKey(QKeyEvent* event)
{
  // The arrow keys belong to the keypad on macOS
  const auto modifiers = event->modifiers() & ~Qt::KeypadModifier;
  if (
    m_selection.rect().empty() || m_canvas->strokeActive()
    || (modifiers != Qt::NoModifier && modifiers != Qt::ShiftModifier))
  {
    return false;
  }

  switch (event->key())
  {
  case Qt::Key_Delete:
  case Qt::Key_Backspace:
    eraseSelection();
    return true;
  case Qt::Key_Escape:
    setSelection({});
    return true;
  default:
    break;
  }

  if (tool() != PaintTool::Select)
  {
    // The other tools only draw within the selection
    return false;
  }

  const auto distance = modifiers == Qt::ShiftModifier ? 8 : 1;
  switch (event->key())
  {
  case Qt::Key_Left:
    moveSelection(-distance, 0);
    return true;
  case Qt::Key_Right:
    moveSelection(distance, 0);
    return true;
  case Qt::Key_Up:
    moveSelection(0, -distance);
    return true;
  case Qt::Key_Down:
    moveSelection(0, distance);
    return true;
  default:
    return false;
  }
}

/** Dragging a handle of the selection works like moving it. */
void TextureEditor::startReshape()
{
  m_strokeTool = std::nullopt;
  if (isPlaying())
  {
    // The user sees another frame than the one that would change
    m_strokeTool = std::nullopt;
    setPlaying(false);
    return;
  }
  if (canDrawOnActiveLayer())
  {
    m_strokeTool = PaintTool::Select;
    m_strokeUsedColor = false;
    m_movesSelection = true;
    m_replaceableStep = std::nullopt;
    editSelection([&](auto& document) {
      document.beginStroke(m_activeLayer, m_currentFrame);
      return paint::PaintRect{};
    });
  }
}

void TextureEditor::continueReshape(const paint::SelectionShape& shape)
{
  if (m_strokeTool == PaintTool::Select)
  {
    editSelection([&](auto& document) {
      return m_selection.reshape(document, shape, m_tilesButton->isChecked());
    });
    updateSelection();
  }
}

void TextureEditor::startStroke(const QPoint& pixel)
{
  if (isPlaying())
  {
    // The user sees another frame than the one that would change
    m_strokeTool = std::nullopt;
    setPlaying(false);
    return;
  }

  m_colorBeforeStroke = m_color;
  m_strokeUsedColor = false;
  m_strokeTool = QGuiApplication::keyboardModifiers() & Qt::AltModifier
                   ? PaintTool::Eyedropper
                   : m_toolBar->tool();

  if (m_strokeTool == PaintTool::Eyedropper)
  {
    m_strokeUsedColor = pickColor(pixel);
    return;
  }

  m_strokeStart = pixel;
  if (m_strokeTool == PaintTool::Select)
  {
    const auto bounds = paintDocument()->bounds();
    const auto wrap = m_tilesButton->isChecked();
    m_selectionBeforeStroke = m_selection.mask();
    m_addsToSelection = bool(QGuiApplication::keyboardModifiers() & Qt::ShiftModifier);
    m_shiftWasReleased = !m_addsToSelection;
    m_movesSelection =
      !m_addsToSelection && m_selection.contains(pixel.x(), pixel.y(), bounds, wrap);
    if (!m_movesSelection)
    {
      if (!m_addsToSelection)
      {
        // A click that doesn't become a drag only removes the selection
        setSelection({});
      }
      return;
    }
  }

  if (!canDrawOnActiveLayer())
  {
    m_strokeTool = std::nullopt;
    return;
  }

  m_replaceableStep = std::nullopt;
  if (m_strokeTool != PaintTool::Select)
  {
    m_selection.release();
    updateSelection();
  }
  const auto clip = m_strokeTool != PaintTool::Select ? strokeClip() : std::nullopt;
  editSelection([&](auto& document) {
    document.beginStroke(m_activeLayer, m_currentFrame, clip);
    return paint::PaintRect{};
  });

  switch (*m_strokeTool)
  {
  case PaintTool::Pencil:
  case PaintTool::Eraser:
  case PaintTool::Noise:
  case PaintTool::Shade:
  case PaintTool::Blur:
    m_freehandStroke = createFreehandStroke();
    continueStroke(pixel, pixel);
    break;
  case PaintTool::Line:
  case PaintTool::Rectangle:
  case PaintTool::Ellipse:
    m_strokeUsedColor = drawShape(pixel);
    break;
  case PaintTool::Fill:
    m_strokeUsedColor = !m_paintSession
                           .edit(
                             m_materialName,
                             [&](auto& document) {
                               return document.draw([&](auto& image) {
                                 return image.floodFill(
                                   pixel.x(),
                                   pixel.y(),
                                   toRgba(m_color),
                                   0,
                                   strokeOptions(),
                                   clip ? &*clip : nullptr);
                               });
                             })
                           .empty();
    break;
  case PaintTool::Select:
  case PaintTool::Eyedropper:
    break;
  }
}

void TextureEditor::continueStroke(const QPoint&, const QPoint& to)
{
  if (!m_strokeTool)
  {
    return;
  }

  switch (*m_strokeTool)
  {
  case PaintTool::Pencil:
  case PaintTool::Eraser:
  case PaintTool::Noise:
  case PaintTool::Shade:
  case PaintTool::Blur: {
    const auto rect = m_paintSession.edit(m_materialName, [&](auto& document) {
      return m_freehandStroke->lineTo(document, to.x(), to.y());
    });
    m_strokeUsedColor = m_strokeUsedColor || !rect.empty();
    break;
  }
  case PaintTool::Line:
  case PaintTool::Rectangle:
  case PaintTool::Ellipse:
    m_strokeUsedColor = drawShape(to) || m_strokeUsedColor;
    break;
  case PaintTool::Select:
    if (m_movesSelection)
    {
      const auto distance = to - m_strokeStart;
      editSelection([&](auto& document) {
        return m_selection.move(
          document, distance.x(), distance.y(), m_tilesButton->isChecked());
      });
      updateSelection();
    }
    else
    {
      m_shiftWasReleased =
        m_shiftWasReleased || !(QGuiApplication::keyboardModifiers() & Qt::ShiftModifier);
      const auto* document = paintDocument();
      auto rect = rectBetween(m_strokeStart, m_shiftWasReleased ? shapeEnd(to) : to);
      if (m_tilesButton->isChecked())
      {
        // The drag can start on a copy, but the selection belongs to the texture itself
        rect.x +=
          paint::wrapPosition(m_strokeStart.x(), document->width()) - m_strokeStart.x();
        rect.y +=
          paint::wrapPosition(m_strokeStart.y(), document->height()) - m_strokeStart.y();
      }
      const auto added = paint::PaintMask{paint::intersect(rect, document->bounds())};
      setSelection(
        m_addsToSelection
          ? merge(
              clampMask(
                m_selectionBeforeStroke, document->bounds(), m_tilesButton->isChecked()),
              added)
          : added);
    }
    break;
  case PaintTool::Eyedropper:
    m_strokeUsedColor = pickColor(to) || m_strokeUsedColor;
    break;
  case PaintTool::Fill:
    break;
  }
}

void TextureEditor::finishStroke()
{
  const auto tool = std::exchange(m_strokeTool, std::nullopt);
  if (tool == PaintTool::Eyedropper)
  {
    if (m_strokeUsedColor && m_toolBar->tool() == PaintTool::Eyedropper)
    {
      setTool(m_previousTool);
    }
    return;
  }

  if (!tool || (tool == PaintTool::Select && !m_movesSelection))
  {
    return;
  }

  m_freehandStroke = std::nullopt;
  editSelection([&](auto& document) {
    const auto isUndoStep = document.endStroke();
    if (tool == PaintTool::Select)
    {
      m_selection.finishMove(isUndoStep);
    }
    return paint::PaintRect{};
  });

  // The others only change the colours that are there
  const auto usesColor = tool != PaintTool::Eraser && tool != PaintTool::Select
                         && tool != PaintTool::Shade && tool != PaintTool::Blur;
  if (usesColor && m_strokeUsedColor && m_color.alpha() > 0)
  {
    auto colors = std::vector{opaque(m_color)};
    if (tool == PaintTool::Noise)
    {
      for (const auto& color : noiseColors())
      {
        colors.push_back(opaque(toQColor(color)));
      }
    }
    addToPalette(colors);
  }
}

void TextureEditor::cancelStroke()
{
  const auto tool = std::exchange(m_strokeTool, std::nullopt);
  if (tool == PaintTool::Eyedropper)
  {
    setColor(m_colorBeforeStroke);
  }
  else if (tool == PaintTool::Select && !m_movesSelection)
  {
    setSelection(m_selectionBeforeStroke);
  }
  else if (tool)
  {
    m_freehandStroke = std::nullopt;
    editSelection([](auto& document) { return document.cancelStroke(); });
    if (tool == PaintTool::Select)
    {
      m_selection.cancelMove();
      updateSelection();
    }
  }
}

paint::StrokeOptions TextureEditor::strokeOptions() const
{
  return {
    m_tilesButton->isChecked(),
    m_mirrorXButton->isChecked(),
    m_mirrorYButton->isChecked()};
}

RgbaB TextureEditor::strokeColor() const
{
  return m_strokeTool == PaintTool::Eraser ? RgbaB{0, 0, 0, 0} : toRgba(m_color);
}

std::vector<RgbaB> TextureEditor::noiseColors() const
{
  const auto color = toRgba(m_color);
  if (!m_toolOptions->noiseVaries())
  {
    return {color};
  }

  const auto ramp = paint::makeRamp(m_rampPanel->settings());
  return {
    color, paint::shadeColor(color, ramp, false), paint::shadeColor(color, ramp, true)};
}

paint::FreehandStroke TextureEditor::createFreehandStroke() const
{
  const auto brush = m_toolOptions->brush(*m_strokeTool);
  const auto pixelPerfect = m_pixelPerfectButton->isChecked();
  switch (*m_strokeTool)
  {
  case PaintTool::Noise:
    return {
      paint::makeNoise(
        noiseColors(),
        m_toolOptions->noiseDensity(),
        QRandomGenerator::global()->generate()),
      strokeOptions(),
      pixelPerfect,
      brush};
  case PaintTool::Shade: {
    const auto reversed = bool(QGuiApplication::keyboardModifiers() & Qt::ShiftModifier);
    return {
      paint::makeShading(
        paint::makeRamp(m_rampPanel->settings()),
        m_toolOptions->shadesLighter() != reversed),
      strokeOptions(),
      pixelPerfect,
      brush};
  }
  case PaintTool::Blur:
    return {
      paint::makeBlur(
        paintDocument()->layers()[m_activeLayer].image(m_currentFrame),
        m_tilesButton->isChecked()),
      strokeOptions(),
      pixelPerfect,
      brush};
  default:
    return {strokeColor(), strokeOptions(), pixelPerfect, brush};
  }
}

/** Returns false if there is no colour at the given pixel. */
bool TextureEditor::pickColor(const QPoint& pixel)
{
  const auto* document = paintDocument();
  const auto wrap = m_tilesButton->isChecked();
  const auto x = wrap ? paint::wrapPosition(pixel.x(), document->width()) : pixel.x();
  const auto y = wrap ? paint::wrapPosition(pixel.y(), document->height()) : pixel.y();
  if (!document->bounds().contains(x, y))
  {
    return false;
  }

  const auto pixels = document->flatten({x, y, 1, 1}, m_currentFrame);
  if (pixels[3] == 0)
  {
    return false;
  }

  setColor(QColor{pixels[0], pixels[1], pixels[2], pixels[3]});
  return true;
}

} // namespace tb::ui
