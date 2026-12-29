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

#include <QDataStream>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QIODevice>
#include <QKeyEvent>
#include <QLabel>
#include <QScrollArea>
#include <QStackedLayout>
#include <QToolButton>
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
#include "ui/ForkTextureForm.h"
#include "ui/MapDocument.h"
#include "ui/PaintCanvas.h"
#include "ui/PaintSession.h"
#include "ui/SlidePanel.h"
#include "ui/ViewConstants.h"

#include "kd/ranges/contains.h"
#include "kd/result.h"

#include <filesystem>
#include <utility>

namespace tb::ui
{
namespace
{

constexpr auto MaxPaletteSize = size_t(256);
constexpr auto PaletteCellSize = 14;
constexpr auto PaletteHeight = 82;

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

paint::PaintRect drawLine(
  paint::PaintDocument& document,
  const QPoint& from,
  const QPoint& to,
  const RgbaB& color)
{
  return document.draw([&](auto& image) {
    return image.drawLine(from.x(), from.y(), to.x(), to.y(), color);
  });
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
  if (tool != PaintTool::Eyedropper)
  {
    m_previousTool = tool;
  }
}

bool TextureEditor::canUndo() const
{
  const auto* document = paintDocument();
  return document && (document->canUndo() || document->strokeActive());
}

bool TextureEditor::canRedo() const
{
  const auto* document = paintDocument();
  return document && document->canRedo() && !document->strokeActive();
}

void TextureEditor::undo()
{
  if (m_canvas->strokeActive())
  {
    m_canvas->cancelStroke();
  }
  else if (canUndo())
  {
    m_paintSession.edit(m_materialName, [](auto& document) { return document.undo(); });
  }
}

void TextureEditor::redo()
{
  if (canRedo())
  {
    m_paintSession.edit(m_materialName, [](auto& document) { return document.redo(); });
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
    const auto& materialManager = m_document.map().assetManager().materialManager();
    m_forkPanel->setOpen(true);
    m_forkForm->start(suggestForkName(m_materialName, [&](const auto& name) {
      return materialManager.material(name) != nullptr;
    }));
    updateForkFaces();
    updateForkMessage();
  }
}

QByteArray TextureEditor::saveState() const
{
  auto result = QByteArray{};
  auto stream = QDataStream{&result, QIODevice::WriteOnly};
  stream << isVisible();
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
  // The canvas passes on the keys that it doesn't use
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
    default:
      break;
    }
  }
  QWidget::keyPressEvent(event);
}

void TextureEditor::createGui()
{
  m_nameLabel = new QLabel{};
  m_nameLabel->setObjectName("TextureEditor_Name");
  // A long name must not widen the pane
  m_nameLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  m_nameLabel->setTextFormat(Qt::PlainText);

  m_forkButton = new QToolButton{};
  m_forkButton->setObjectName("TextureEditor_Fork");
  m_forkButton->setText(tr("Fork"));
  m_forkButton->setToolTip(tr("Copy this texture under a new name"));
  m_forkButton->setAutoRaise(true);
  m_forkButton->setFocusPolicy(Qt::NoFocus);

  m_forkForm = new ForkTextureForm{};
  m_forkPanel = new SlidePanel{m_forkForm};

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

  m_messageLabel = new QLabel{};
  m_messageLabel->setObjectName("TextureEditor_Message");
  m_messageLabel->setAlignment(Qt::AlignCenter);
  m_messageLabel->setWordWrap(true);
  m_messageLabel->setTextFormat(Qt::PlainText);
  m_messageLabel->setMargin(LayoutConstants::DialogOuterMargin);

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

  auto* headerLayout = new QHBoxLayout{};
  headerLayout->setContentsMargins(
    LayoutConstants::WideHMargin,
    LayoutConstants::MediumVMargin,
    LayoutConstants::WideHMargin,
    LayoutConstants::MediumVMargin);
  headerLayout->setSpacing(LayoutConstants::WideHMargin);
  headerLayout->addWidget(m_nameLabel, 1);
  headerLayout->addWidget(m_forkButton);
  headerLayout->addWidget(m_toolBar);
  headerLayout->addWidget(m_colorButton);
  headerLayout->addWidget(m_zoomButton);

  m_header = new QWidget{};
  m_header->setLayout(headerLayout);

  m_contentLayout = new QStackedLayout{};
  m_contentLayout->addWidget(m_canvas);
  m_contentLayout->addWidget(m_messageLabel);

  auto* layout = new QVBoxLayout{};
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);
  layout->addWidget(m_header);
  layout->addWidget(m_forkPanel);
  layout->addLayout(m_contentLayout, 1);
  layout->addWidget(m_palettePanel);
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
    if (m_forkPanel->isOpen())
    {
      closeForkForm();
    }
    else
    {
      startFork();
    }
  });
  connect(
    m_forkForm, &ForkTextureForm::nameChanged, this, &TextureEditor::updateForkMessage);
  connect(m_forkForm, &ForkTextureForm::accepted, this, &TextureEditor::fork);
  connect(m_forkForm, &ForkTextureForm::cancelled, this, &TextureEditor::closeForkForm);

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
    [&](const auto&) { updateForkFaces(); });

  m_notifierConnection += m_paintSession.paintDocumentDidChangeNotifier.connect(
    [&](const auto& changedDocument, const auto& rect) {
      if (&changedDocument == paintDocument())
      {
        m_canvas->documentDidChange(rect);
        updateName();
        updateForkMessage();
        emit undoStateChanged();

        if (
          rect == changedDocument.bounds() && !changedDocument.canUndo()
          && !changedDocument.canRedo() && !changedDocument.strokeActive())
        {
          // The document was loaded again
          updatePalette();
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
    m_header->show();
    m_palettePanel->show();
    m_contentLayout->setCurrentWidget(m_canvas);
    updateName();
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
    m_forkPanel->setOpen(false);
    m_canvas->setDocument(nullptr);
    m_paintSession.close(m_materialName);
    m_materialName.clear();
    emit undoStateChanged();
  }
}

void TextureEditor::showMessage(const QString& message)
{
  m_header->hide();
  m_palettePanel->hide();
  m_messageLabel->setText(message);
  m_contentLayout->setCurrentWidget(m_messageLabel);
}

void TextureEditor::updateName()
{
  const auto name = QString::fromStdString(m_materialName);
  m_nameLabel->setText(
    !m_saveError.isEmpty()                      ? tr("%1 (cannot be saved)").arg(name)
    : m_paintSession.isModified(m_materialName) ? tr("%1 (unsaved)").arg(name)
                                                : name);
  m_nameLabel->setToolTip(
    m_saveError.isEmpty() ? name : tr("%1\nFork it to save a copy.").arg(m_saveError));
}

void TextureEditor::updateForkFaces()
{
  if (m_forkPanel->isOpen())
  {
    auto& map = m_document.map();
    m_forkForm->setFaceCounts(
      mdl::selectedFacesWithMaterial(map, m_materialName).size(),
      mdl::facesWithMaterial(map, m_materialName).size());
  }
}

void TextureEditor::updateForkMessage()
{
  if (m_forkPanel->isOpen())
  {
    m_document.map().assetManager().newTextureFilePath(m_forkForm->name())
      | kdl::transform([&](const auto&) {
          m_forkForm->setHint(
            m_paintSession.isModified(m_materialName)
              ? tr("Your unsaved strokes move to the copy.")
              : QString{});
        })
      | kdl::transform_error(
        [&](const auto& e) { m_forkForm->setError(QString::fromStdString(e.msg)); });
  }
}

void TextureEditor::fork()
{
  m_canvas->finishStroke();

  const auto oldName = m_materialName;
  const auto newName = m_forkForm->name();
  const auto faces = m_forkForm->faces();

  m_paintSession.fork(oldName, newName) | kdl::transform([&]() {
    auto& map = m_document.map();
    const auto facesToChange =
      faces == ForkFaces::All        ? mdl::facesWithMaterial(map, oldName)
      : faces == ForkFaces::Selected ? mdl::selectedFacesWithMaterial(map, oldName)
                                     : std::vector<mdl::BrushFaceHandle>{};

    enableMaterialCollection(map, newName);
    if (mdl::replaceMaterial(map, facesToChange, newName))
    {
      m_document.logger().info() << "Forked texture " << oldName << " to " << newName;
    }
    else
    {
      m_document.logger().error()
        << "Forked texture " << oldName << " to " << newName
        << ", but the faces that should use it could not be changed";
    }

    // This closes the form and shows the new texture
    map.setCurrentMaterialName(newName);
    m_canvas->setFocus();
  }) | kdl::transform_error([&](const auto& e) {
    m_forkForm->setError(QString::fromStdString(e.msg));
  });
}

void TextureEditor::closeForkForm()
{
  m_forkPanel->setOpen(false);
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

  const auto rect = m_paintSession.edit(m_materialName, [&](auto& document) {
    document.beginStroke(document.layers().size() - 1);
    if (m_strokeTool == PaintTool::Fill)
    {
      return document.draw([&](auto& image) {
        return image.floodFill(pixel.x(), pixel.y(), toRgba(m_color));
      });
    }
    return drawLine(document, pixel, pixel, strokeColor());
  });
  m_strokeUsedColor = !rect.empty();
}

void TextureEditor::continueStroke(const QPoint& from, const QPoint& to)
{
  if (m_strokeTool == PaintTool::Eyedropper)
  {
    m_strokeUsedColor = pickColor(to) || m_strokeUsedColor;
  }
  else if (m_strokeTool != PaintTool::Fill)
  {
    const auto rect = m_paintSession.edit(m_materialName, [&](auto& document) {
      return drawLine(document, from, to, strokeColor());
    });
    m_strokeUsedColor = m_strokeUsedColor || !rect.empty();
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

  m_paintSession.edit(m_materialName, [](auto& document) {
    document.endStroke();
    return paint::PaintRect{};
  });

  const auto color = opaque(m_color);
  if (
    tool != PaintTool::Eraser && m_strokeUsedColor && m_color.alpha() > 0
    && !kdl::ranges::contains(m_colors, color))
  {
    m_colors.push_back(color);
    m_colorTable->setColors(m_colors);
    updatePaletteSelection();
  }
}

void TextureEditor::cancelStroke()
{
  if (std::exchange(m_strokeTool, std::nullopt) == PaintTool::Eyedropper)
  {
    setColor(m_colorBeforeStroke);
    return;
  }

  m_paintSession.edit(
    m_materialName, [](auto& document) { return document.cancelStroke(); });
}

RgbaB TextureEditor::strokeColor() const
{
  return m_strokeTool == PaintTool::Eraser ? RgbaB{0, 0, 0, 0} : toRgba(m_color);
}

/** Returns false if there is no colour at the given pixel. */
bool TextureEditor::pickColor(const QPoint& pixel)
{
  const auto* document = paintDocument();
  if (!document->bounds().contains(pixel.x(), pixel.y()))
  {
    return false;
  }

  const auto pixels = document->flatten({pixel.x(), pixel.y(), 1, 1});
  if (pixels[3] == 0)
  {
    return false;
  }

  setColor(QColor{pixels[0], pixels[1], pixels[2], pixels[3]});
  return true;
}

} // namespace tb::ui
