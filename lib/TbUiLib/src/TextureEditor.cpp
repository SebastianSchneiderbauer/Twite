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
#include <QMimeData>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QStackedLayout>
#include <QToolButton>
#include <QToolTip>
#include <QVBoxLayout>

#include "base/Logger.h"
#include "gl/Material.h"
#include "mdl/AssetManager.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushFaceHandle.h"
#include "mdl/Map.h"
#include "mdl/Map_Assets.h"
#include "mdl/Map_ReplaceMaterial.h"
#include "mdl/MaterialManager.h"
#include "paint/PaintDocument.h"
#include "paint/PaintPalette.h"
#include "ui/ColorButton.h"
#include "ui/ColorTable.h"
#include "ui/CrossFade.h"
#include "ui/ElidedLabel.h"
#include "ui/ImportPreview.h"
#include "ui/MapDocument.h"
#include "ui/NewTextureForm.h"
#include "ui/PaintCanvas.h"
#include "ui/PaintLayerList.h"
#include "ui/PaintLayerPanel.h"
#include "ui/PaintSession.h"
#include "ui/PaintToggleButton.h"
#include "ui/ReadImage.h"
#include "ui/SlidePanel.h"
#include "ui/ViewConstants.h"

#include "kd/ranges/contains.h"
#include "kd/result.h"

#include <algorithm>
#include <filesystem>
#include <string>
#include <utility>

namespace tb::ui
{
namespace
{

constexpr auto MaxPaletteSize = size_t(256);
constexpr auto PaletteCellSize = 14;
constexpr auto PaletteHeight = 4 * PaletteCellSize;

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

/** Makes sure that the material is listed in the material browser. */
void enableMaterialCollection(mdl::Map& map, const std::string& materialName)
{
  if (const auto* material = map.assetManager().materialManager().material(materialName))
  {
    const auto collection = std::filesystem::path{material->collectionName()};
    if (auto collections = mdl::enabledMaterialCollections(map);
        !kdl::ranges::contains(collections, collection))
    {
      collections.push_back(collection);
      mdl::setEnabledMaterialCollections(map, collections);
    }
  }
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

} // namespace

TextureEditor::TextureEditor(
  MapDocument& document, PaintSession& paintSession, QWidget* parent)
  : QWidget{parent}
  , m_document{document}
  , m_paintSession{paintSession}
{
  createGui();
  connectObservers();
  updateMaterial();
}

const std::string& TextureEditor::materialName() const
{
  return m_materialName;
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
  m_toolBar->setTool(tool);
  if (tool != PaintTool::Select)
  {
    setSelection({});
  }
  if (tool != PaintTool::Eyedropper)
  {
    m_previousTool = tool;
  }
}

bool TextureEditor::canUndo() const
{
  const auto* document = paintDocument();
  return document && !isImporting() && (document->canUndo() || document->strokeActive());
}

bool TextureEditor::canRedo() const
{
  const auto* document = paintDocument();
  return document && !isImporting() && document->canRedo() && !document->strokeActive();
}

void TextureEditor::undo()
{
  m_canReplaceOpacity = false;
  if (m_canvas->strokeActive())
  {
    m_canvas->cancelStroke();
  }
  else if (canUndo())
  {
    editSelection([](auto& document) { return document.undo(); });
    m_selection.undoMove();
    updateSelection();
  }
}

void TextureEditor::redo()
{
  m_canReplaceOpacity = false;
  if (canRedo())
  {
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
    m_canReplaceOpacity = false;
    m_selection.release();
    m_activeLayer = layer;
    m_activeImage = &document->layers()[layer].image();
    updateLayers();
  }
}

const paint::PaintRect& TextureEditor::selection() const
{
  return m_selection.rect();
}

void TextureEditor::selectAll()
{
  if (const auto* document = paintDocument(); document && !isImporting())
  {
    m_canvas->finishStroke();
    setTool(PaintTool::Select);
    setSelection(document->bounds());
  }
}

bool TextureEditor::canFork() const
{
  return !m_materialName.empty();
}

void TextureEditor::startFork()
{
  if (canFork())
  {
    // The form can take the focus only when it's open
    m_newTexturePanel->setOpen(true);
    m_newTextureForm->start(
      NewTextureForm::Mode::Copy, suggestCopyName(m_materialName, [&](const auto& name) {
        return materialExists(name);
      }));
    updateForm();
  }
}

void TextureEditor::startNew()
{
  m_newTexturePanel->setOpen(true);
  m_newTextureForm->start(NewTextureForm::Mode::Blank, suggestNewName("new"));
  updateForm();
}

void TextureEditor::startImport(NamedImage image)
{
  m_canvas->finishStroke();

  auto palette = std::vector<RgbaB>{};
  if (!m_materialName.empty())
  {
    for (const auto& color : m_colors)
    {
      palette.push_back(toRgba(color));
    }
  }
  m_newTexturePanel->setOpen(true);
  m_newTextureForm->startImport(
    suggestNewName(image.name),
    {image.image.width(), image.image.height()},
    std::move(palette),
    m_materialName);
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
  return mimeData && hasImage(*mimeData) && !m_newTextureForm->isAncestorOf(focusWidget())
         && !qobject_cast<QLineEdit*>(focusWidget());
}

void TextureEditor::paste()
{
  if (canPaste())
  {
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
         << m_pixelPerfectButton->isChecked();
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
    return true;
  }

  return false;
}

void TextureEditor::showEvent(QShowEvent* event)
{
  QWidget::showEvent(event);
  updateMaterial();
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
  if (handleSelectionKey(event))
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
    case Qt::Key_N:
      setTool(PaintTool::Line);
      return;
    case Qt::Key_R:
      if (tool() == PaintTool::Rectangle)
      {
        m_toolBar->setRectangleFilled(!m_toolBar->rectangleFilled());
      }
      setTool(PaintTool::Rectangle);
      return;
    case Qt::Key_S:
      setTool(PaintTool::Select);
      return;
    case Qt::Key_P:
      m_pixelPerfectButton->toggle();
      return;
    case Qt::Key_L:
      m_layersButton->toggle();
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

  m_nameLabel = new ElidedLabel{Qt::ElideRight};
  m_nameLabel->setObjectName("TextureEditor_Name");

  m_forkButton = new QToolButton{};
  m_forkButton->setObjectName("TextureEditor_Fork");
  m_forkButton->setText(tr("Fork"));
  m_forkButton->setToolTip(tr("Copy this texture under a new name"));
  m_forkButton->setAutoRaise(true);
  m_forkButton->setFocusPolicy(Qt::NoFocus);

  m_layersButton = new QToolButton{};
  m_layersButton->setObjectName("TextureEditor_Layers");
  m_layersButton->setText(tr("Layers"));
  m_layersButton->setCheckable(true);
  m_layersButton->setAutoRaise(true);
  m_layersButton->setFocusPolicy(Qt::NoFocus);

  m_layerPanel = new PaintLayerPanel{};
  m_layerSlidePanel = new SlidePanel{m_layerPanel};

  m_newTextureForm = new NewTextureForm{};
  m_newTexturePanel = new SlidePanel{m_newTextureForm};

  m_toolBar = new PaintToolBar{};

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
  auto* palettePanel = new QScrollArea{};
  palettePanel->setWidget(m_colorTable);
  palettePanel->setWidgetResizable(true);
  palettePanel->setFrameShape(QFrame::NoFrame);
  palettePanel->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  palettePanel->setFocusPolicy(Qt::NoFocus);
  palettePanel->setFixedHeight(PaletteHeight);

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

  auto* toolLayout = new QHBoxLayout{};
  toolLayout->setContentsMargins(
    LayoutConstants::MediumHMargin,
    LayoutConstants::NarrowVMargin,
    LayoutConstants::MediumHMargin,
    LayoutConstants::NarrowVMargin);
  toolLayout->setSpacing(0);
  toolLayout->addWidget(m_toolBar);
  toolLayout->addSpacing(LayoutConstants::WideHMargin);
  toolLayout->addWidget(m_colorButton);
  toolLayout->addStretch(1);
  toolLayout->addWidget(m_pixelPerfectButton);
  toolLayout->addWidget(m_tilesButton);
  toolLayout->addWidget(m_mirrorXButton);
  toolLayout->addWidget(m_mirrorYButton);

  auto* footerLayout = new QVBoxLayout{};
  footerLayout->setContentsMargins(0, 0, 0, 0);
  footerLayout->setSpacing(0);
  footerLayout->addLayout(toolLayout);
  footerLayout->addWidget(palettePanel);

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
  headerLayout->addWidget(m_forkButton);
  headerLayout->addWidget(m_layersButton);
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
  layout->addWidget(m_header);
  layout->addWidget(m_newTexturePanel);
  layout->addWidget(m_layerSlidePanel);
  layout->addLayout(m_contentLayout, 1);
  layout->addWidget(m_footer);
  setLayout(layout);

  connect(m_colorButton, &ColorButton::colorChanged, this, [&](const auto& color) {
    m_color = color;
    updatePaletteSelection();
  });
  m_colorButton->setColor(m_color);

  connect(m_colorTable, &ColorTable::colorTableSelected, this, [&](const auto& color) {
    setColor(color);
    m_canvas->setFocus();
  });
  connect(m_toolBar, &PaintToolBar::toolClicked, this, [&]() {
    setTool(m_toolBar->tool());
    // So that the shortcuts of the canvas work from now on
    m_canvas->setFocus();
  });

  connect(m_forkButton, &QToolButton::clicked, this, [&]() {
    if (
      m_newTexturePanel->isOpen()
      && m_newTextureForm->mode() == NewTextureForm::Mode::Copy)
    {
      closeForm();
    }
    else
    {
      startFork();
    }
  });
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
    setSelection({});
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
       {m_pixelPerfectButton, m_tilesButton, m_mirrorXButton, m_mirrorYButton})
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

  connect(m_zoomButton, &QToolButton::clicked, m_canvas, &PaintCanvas::zoomToFit);
  connect(m_canvas, &PaintCanvas::zoomChanged, this, &TextureEditor::updateZoom);
  connect(m_canvas, &PaintCanvas::strokeStarted, this, &TextureEditor::startStroke);
  connect(m_canvas, &PaintCanvas::strokeContinued, this, &TextureEditor::continueStroke);
  connect(m_canvas, &PaintCanvas::strokeFinished, this, &TextureEditor::finishStroke);
  connect(m_canvas, &PaintCanvas::strokeCancelled, this, &TextureEditor::cancelStroke);
  updateZoom();
}

void TextureEditor::connectObservers()
{
  m_notifierConnection +=
    m_document.currentMaterialNameDidChangeNotifier.connect([&]() { updateMaterial(); });
  m_notifierConnection +=
    m_document.documentWasLoadedNotifier.connect([&]() { updateMaterial(); });
  m_notifierConnection +=
    m_document.assetsDidChangeNotifier.connect([&]() { updateMaterial(); });
  m_notifierConnection += m_document.selectionDidChangeNotifier.connect(
    [&](const auto&) { updateFormFaces(); });

  m_notifierConnection += m_paintSession.paintDocumentDidChangeNotifier.connect(
    [&](const auto& changedDocument, const auto& rect) {
      if (&changedDocument == paintDocument())
      {
        if (!m_isEditingSelection)
        {
          m_selection.release();
        }
        m_canvas->documentDidChange(rect);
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

void TextureEditor::updateMaterial()
{
  if (!isVisible())
  {
    return;
  }

  const auto& map = m_document.map();
  const auto& materialName = map.currentMaterialName();
  const auto materialExists =
    materialName != mdl::BrushFace::NoMaterialName
    && map.assetManager().materialManager().material(materialName) != nullptr;

  m_saveError = !materialExists ? QString{}
                                : m_paintSession.checkSavable(materialName)
                                    | kdl::transform([]() { return QString{}; })
                                    | kdl::transform_error([](const auto& e) {
                                        return QString::fromStdString(e.msg);
                                      })
                                    | kdl::value();

  if (materialExists && materialName == m_materialName)
  {
    updateName();
    return;
  }

  closeMaterial();
  if (!materialExists)
  {
    showMessage(tr("Select a face in the map or a texture in the browser to edit it."));
    return;
  }

  m_paintSession.open(materialName) | kdl::transform([&](const auto* document) {
    m_materialName = materialName;
    m_canvas->setDocument(document);
    m_activeLayer = initialLayer(*document);
    m_activeImage = nullptr;
    m_canReplaceOpacity = false;
    updateName();
    updateLayers();
    updateContent();
    updatePalette();
    emit undoStateChanged();
  }) | kdl::transform_error([&](const auto& e) {
    showMessage(
      tr("\"%1\" cannot be edited.\n%2")
        .arg(QString::fromStdString(materialName), QString::fromStdString(e.msg)));
  });
}

void TextureEditor::closeMaterial()
{
  if (!m_materialName.empty())
  {
    if (m_newTextureForm->mode() == NewTextureForm::Mode::Copy)
    {
      m_newTexturePanel->setOpen(false);
    }
    m_canvas->setDocument(nullptr);
    setSelection({});
    m_layerPanel->setDocument(nullptr, 0);
    m_paintSession.close(m_materialName);
    m_materialName.clear();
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

  // There isn't much space, so the mark comes first
  m_nameLabel->setToolTip(
    !m_saveError.isEmpty() ? tr("%1\n%2\nFork it to save a copy.").arg(name, m_saveError)
    : isModified           ? tr("%1\nThis texture has unsaved changes.").arg(name)
                           : name);
  m_nameLabel->setText(
    !m_saveError.isEmpty() ? tr("%1 (cannot be saved)").arg(name)
    : isModified           ? tr("\u2022 %1").arg(name)
                           : name);
}

void TextureEditor::updateLayers()
{
  const auto* document = paintDocument();
  if (!document || document->strokeActive())
  {
    // The thumbnails can wait until the end of the stroke
    return;
  }

  const auto& layers = document->layers();
  const auto it = std::ranges::find_if(
    layers, [&](const auto& layer) { return &layer.image() == m_activeImage; });
  m_activeLayer = it != layers.end() ? size_t(it - layers.begin())
                                     : std::min(m_activeLayer, layers.size() - 1);
  m_activeImage = &layers[m_activeLayer].image();

  m_layerPanel->setDocument(document, m_activeLayer);
  m_layersButton->setText(
    layers.size() > 1 ? tr("Layers (%1)").arg(layers.size()) : tr("Layers"));
  m_layersButton->setToolTip(
    tr("Show the layers (L)\nStrokes go to \"%1\"")
      .arg(QString::fromStdString(layers[m_activeLayer].name())));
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

void TextureEditor::editLayers(
  const std::function<paint::PaintRect(paint::PaintDocument&)>& edit)
{
  m_canvas->finishStroke();
  m_canReplaceOpacity = false;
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
  const auto undoPrevious = replacesPrevious && m_canReplaceOpacity;
  m_paintSession.edit(m_materialName, [&](auto& document) {
    const auto undoRect = undoPrevious ? document.undo() : paint::PaintRect{};
    const auto rect = document.setLayerOpacity(m_activeLayer, opacity);
    m_canReplaceOpacity = !rect.empty();
    return merge(undoRect, rect);
  });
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

std::string TextureEditor::suggestNewName(const std::string& name) const
{
  // Textures that belong together are usually in the same folder
  const auto folderLength = m_materialName.rfind('/') + 1;
  const auto fullName = m_materialName.substr(0, folderLength) + name;
  return materialExists(fullName)
           ? suggestCopyName(
               fullName, [&](const auto& copyName) { return materialExists(copyName); })
           : fullName;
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
    auto& map = m_document.map();
    if (m_newTextureForm->mode() == NewTextureForm::Mode::Copy)
    {
      m_newTextureForm->setFaceCounts(
        mdl::selectedFacesWithMaterial(map, m_materialName).size(),
        mdl::facesWithMaterial(map, m_materialName).size());
    }
    else
    {
      m_newTextureForm->setFaceCounts(map.selection().allBrushFaces().size(), 0);
    }
  }
}

void TextureEditor::updateFormMessage()
{
  if (m_newTexturePanel->isOpen())
  {
    const auto isCopy = m_newTextureForm->mode() == NewTextureForm::Mode::Copy;
    m_document.map().assetManager().newTextureFilePath(m_newTextureForm->name())
      | kdl::transform([&](const auto&) {
          if (!isCopy && !m_newTextureForm->textureSize())
          {
            m_newTextureForm->setError(
              tr("Enter a size like 64 x 128, up to 4096 x 4096."));
          }
          else
          {
            m_newTextureForm->setHint(
              isCopy && m_paintSession.isModified(m_materialName)
                ? tr("Your unsaved strokes move to the copy.")
              : m_newTextureForm->cropsImage()
                ? tr("Drag the image to choose the part that is used.")
                : QString{});
          }
        })
      | kdl::transform_error([&](const auto& e) {
          m_newTextureForm->setError(QString::fromStdString(e.msg));
        });
  }
}

void TextureEditor::createTexture()
{
  m_canvas->finishStroke();

  const auto isCopy = m_newTextureForm->mode() == NewTextureForm::Mode::Copy;
  const auto oldName = m_materialName;
  const auto newName = m_newTextureForm->name();
  const auto size = m_newTextureForm->textureSize();
  const auto faces = m_newTextureForm->faces();

  (isCopy          ? m_paintSession.fork(oldName, newName)
   : isImporting() ? m_paintSession.create(newName, m_importPreview->result())
                   : m_paintSession.create(newName, size->width, size->height))
    | kdl::transform([&]() {
        auto& map = m_document.map();
        const auto facesToChange =
          faces == TextureFaces::None  ? std::vector<mdl::BrushFaceHandle>{}
          : faces == TextureFaces::All ? mdl::facesWithMaterial(map, oldName)
          : isCopy                     ? mdl::selectedFacesWithMaterial(map, oldName)
                                       : map.selection().allBrushFaces();

        enableMaterialCollection(map, newName);

        const auto description = isCopy ? "Forked texture " + oldName + " to " + newName
                                 : isImporting() ? "Imported texture " + newName
                                                 : "Created texture " + newName;
        if (mdl::replaceMaterial(map, facesToChange, newName))
        {
          m_document.logger().info() << description;
        }
        else
        {
          m_document.logger().error()
            << description << ", but the faces that should use it could not be changed";
        }

        m_newTexturePanel->setOpen(false);
        map.setCurrentMaterialName(newName);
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
    const auto pixels = document->flatten(document->bounds());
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
    return document.redraw([&](auto& image) {
      if (m_strokeTool == PaintTool::Line)
      {
        return image.drawLine(
          m_strokeStart.x(),
          m_strokeStart.y(),
          end.x(),
          end.y(),
          strokeColor(),
          strokeOptions());
      }
      const auto shape = rectBetween(m_strokeStart, end);
      return m_toolBar->rectangleFilled()
               ? image.fillRect(shape, strokeColor(), strokeOptions())
               : image.drawRect(shape, strokeColor(), strokeOptions());
    });
  });
  return !rect.empty();
}

void TextureEditor::setSelection(const paint::PaintRect& selection)
{
  m_selection.select(selection);
  updateSelection();
}

void TextureEditor::updateSelection()
{
  const auto& rect = m_selection.rect();
  m_canvas->setSelection({rect.x, rect.y, rect.width, rect.height});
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

void TextureEditor::moveSelection(const int x, const int y)
{
  if (canDrawOnActiveLayer())
  {
    m_canReplaceOpacity = false;
    editSelection([&](auto& document) {
      document.beginStroke(m_activeLayer);
      const auto rect = m_selection.move(document, x, y, m_tilesButton->isChecked());
      m_selection.finishMove(document.endStroke());
      return rect;
    });
    updateSelection();
  }
}

void TextureEditor::eraseSelection()
{
  if (canDrawOnActiveLayer())
  {
    m_canReplaceOpacity = false;
    editSelection([&](auto& document) {
      document.beginStroke(m_activeLayer);
      const auto rect = m_selection.erase(document);
      document.endStroke();
      return rect;
    });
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
  case Qt::Key_Delete:
  case Qt::Key_Backspace:
    eraseSelection();
    return true;
  case Qt::Key_Escape:
    setSelection({});
    return true;
  default:
    return false;
  }
}

void TextureEditor::startStroke(const QPoint& pixel)
{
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
    m_selectionBeforeStroke = m_selection.rect();
    m_movesSelection = m_selection.contains(pixel.x(), pixel.y(), bounds, wrap);
    if (!m_movesSelection)
    {
      // A click that doesn't become a drag only removes the selection
      setSelection({});
      return;
    }
  }

  if (!canDrawOnActiveLayer())
  {
    m_strokeTool = std::nullopt;
    return;
  }

  m_canReplaceOpacity = false;
  editSelection([&](auto& document) {
    document.beginStroke(m_activeLayer);
    return paint::PaintRect{};
  });

  switch (*m_strokeTool)
  {
  case PaintTool::Pencil:
  case PaintTool::Eraser:
    m_freehandStroke = paint::FreehandStroke{
      strokeColor(), strokeOptions(), m_pixelPerfectButton->isChecked()};
    continueStroke(pixel, pixel);
    break;
  case PaintTool::Line:
  case PaintTool::Rectangle:
    m_strokeUsedColor = drawShape(pixel);
    break;
  case PaintTool::Fill:
    m_strokeUsedColor =
      !m_paintSession
         .edit(
           m_materialName,
           [&](auto& document) {
             return document.draw([&](auto& image) {
               return image.floodFill(
                 pixel.x(), pixel.y(), toRgba(m_color), 0, strokeOptions());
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
  case PaintTool::Eraser: {
    const auto rect = m_paintSession.edit(m_materialName, [&](auto& document) {
      return m_freehandStroke->lineTo(document, to.x(), to.y());
    });
    m_strokeUsedColor = m_strokeUsedColor || !rect.empty();
    break;
  }
  case PaintTool::Line:
  case PaintTool::Rectangle:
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
      const auto* document = paintDocument();
      auto rect = rectBetween(m_strokeStart, shapeEnd(to));
      if (m_tilesButton->isChecked())
      {
        // The drag can start on a copy, but the selection belongs to the texture itself
        rect.x +=
          paint::wrapPosition(m_strokeStart.x(), document->width()) - m_strokeStart.x();
        rect.y +=
          paint::wrapPosition(m_strokeStart.y(), document->height()) - m_strokeStart.y();
      }
      setSelection(paint::intersect(rect, document->bounds()));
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

  const auto color = opaque(m_color);
  if (
    tool != PaintTool::Eraser && tool != PaintTool::Select && m_strokeUsedColor
    && m_color.alpha() > 0 && !kdl::ranges::contains(m_colors, color))
  {
    m_colors.push_back(color);
    m_colorTable->setColors(m_colors);
    updatePaletteSelection();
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

  const auto pixels = document->flatten({x, y, 1, 1});
  if (pixels[3] == 0)
  {
    return false;
  }

  setColor(QColor{pixels[0], pixels[1], pixels[2], pixels[3]});
  return true;
}

} // namespace tb::ui
