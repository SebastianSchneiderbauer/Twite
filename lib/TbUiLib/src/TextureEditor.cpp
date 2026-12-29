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
#include <QHBoxLayout>
#include <QIODevice>
#include <QLabel>
#include <QStackedLayout>
#include <QToolButton>
#include <QVBoxLayout>

#include "mdl/AssetManager.h"
#include "mdl/BrushFace.h"
#include "mdl/Map.h"
#include "mdl/MaterialManager.h"
#include "paint/PaintDocument.h"
#include "ui/ColorButton.h"
#include "ui/MapDocument.h"
#include "ui/PaintCanvas.h"
#include "ui/PaintSession.h"
#include "ui/ViewConstants.h"

#include "kd/result.h"

namespace tb::ui
{
namespace
{

paint::PaintRect drawLine(
  paint::PaintDocument& document,
  const QPoint& from,
  const QPoint& to,
  const QColor& color)
{
  const auto rgba = RgbaB{
    uint8_t(color.red()),
    uint8_t(color.green()),
    uint8_t(color.blue()),
    uint8_t(color.alpha())};
  return document.draw([&](auto& image) {
    return image.drawLine(from.x(), from.y(), to.x(), to.y(), rgba);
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

void TextureEditor::setColor(const QColor& color)
{
  m_colorButton->setColor(color);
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

void TextureEditor::createGui()
{
  m_nameLabel = new QLabel{};
  m_nameLabel->setObjectName("TextureEditor_Name");
  // A long name must not widen the pane
  m_nameLabel->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
  m_nameLabel->setTextFormat(Qt::PlainText);

  m_colorButton = new ColorButton{};
  m_colorButton->setToolTip(tr("Pencil color"));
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

  auto* headerLayout = new QHBoxLayout{};
  headerLayout->setContentsMargins(
    LayoutConstants::WideHMargin,
    LayoutConstants::MediumVMargin,
    LayoutConstants::WideHMargin,
    LayoutConstants::MediumVMargin);
  headerLayout->setSpacing(LayoutConstants::WideHMargin);
  headerLayout->addWidget(m_nameLabel, 1);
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
  layout->addLayout(m_contentLayout, 1);
  setLayout(layout);

  connect(m_colorButton, &ColorButton::colorChanged, this, [&](const auto& color) {
    m_color = color;
  });
  m_colorButton->setColor(m_color);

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

  m_notifierConnection += m_paintSession.paintDocumentDidChangeNotifier.connect(
    [&](const auto& changedDocument, const auto& rect) {
      if (&changedDocument == paintDocument())
      {
        m_canvas->documentDidChange(rect);
        updateName();
        emit undoStateChanged();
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

  if (materialExists && materialName == m_materialName)
  {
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
    m_contentLayout->setCurrentWidget(m_canvas);
    updateName();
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
    m_canvas->setDocument(nullptr);
    m_paintSession.close(m_materialName);
    m_materialName.clear();
    emit undoStateChanged();
  }
}

void TextureEditor::showMessage(const QString& message)
{
  m_header->hide();
  m_messageLabel->setText(message);
  m_contentLayout->setCurrentWidget(m_messageLabel);
}

void TextureEditor::updateName()
{
  const auto name = QString::fromStdString(m_materialName);
  m_nameLabel->setText(
    m_paintSession.isModified(m_materialName) ? tr("%1 (unsaved)").arg(name) : name);
  m_nameLabel->setToolTip(name);
}

void TextureEditor::updateZoom()
{
  m_zoomButton->setText(tr("%1%").arg(qRound(m_canvas->zoom() * 100.0)));
}

void TextureEditor::startStroke(const QPoint& pixel)
{
  m_paintSession.edit(m_materialName, [&](auto& document) {
    document.beginStroke(document.layers().size() - 1);
    return drawLine(document, pixel, pixel, m_color);
  });
}

void TextureEditor::continueStroke(const QPoint& from, const QPoint& to)
{
  m_paintSession.edit(m_materialName, [&](auto& document) {
    return drawLine(document, from, to, m_color);
  });
}

void TextureEditor::finishStroke()
{
  m_paintSession.edit(m_materialName, [](auto& document) {
    document.endStroke();
    return paint::PaintRect{};
  });
}

void TextureEditor::cancelStroke()
{
  m_paintSession.edit(
    m_materialName, [](auto& document) { return document.cancelStroke(); });
}

} // namespace tb::ui
