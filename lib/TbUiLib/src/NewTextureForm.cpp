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

#include "ui/NewTextureForm.h"

#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
#include <QRegularExpression>
#include <QVBoxLayout>

#include "ui/ViewConstants.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <initializer_list>
#include <utility>

namespace tb::ui
{
namespace
{

constexpr auto MaxFormWidth = 420;
constexpr auto MaxTextureSize = 4096;
constexpr auto SuggestedSizes = std::array{16, 32, 64, 128, 256};
constexpr auto DefaultSize = TextureSize{64, 64};
constexpr auto SuggestedImportSizes = std::array{32, 64, 128, 256, 512};
constexpr auto DefaultImportSize = 128;
constexpr auto MaxUnchangedSize = 256;
constexpr auto SuggestedColorCounts = std::array{256, 64, 32, 16, 8, 4};

// The items of the combo box for the colours that aren't numbers of colours
constexpr auto AllColors = 0;
constexpr auto PaletteColors = -1;

/** Keeps the proportions as well as powers of two can do it. */
TextureSize powerOfTwoSize(const TextureSize& size, const int longSide)
{
  const auto shortSide = [&](const int longSource, const int shortSource) {
    const auto exponent =
      std::log2(double(longSide) * double(shortSource) / double(longSource));
    return 1 << std::max(0, int(std::lround(exponent)));
  };
  return size.width >= size.height
           ? TextureSize{longSide, shortSide(size.width, size.height)}
           : TextureSize{shortSide(size.height, size.width), longSide};
}

QString formatSize(const TextureSize& size)
{
  return QObject::tr("%1 x %2").arg(size.width).arg(size.height);
}

QComboBox* createOptionBox(const QString& objectName, const QString& toolTip)
{
  auto* result = new QComboBox{};
  result->setObjectName(objectName);
  result->setToolTip(toolTip);
  // The texts must not widen the pane
  result->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  result->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  return result;
}

QWidget* createRow(const std::initializer_list<QWidget*> widgets)
{
  auto* layout = new QHBoxLayout{};
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(LayoutConstants::WideHMargin);
  for (auto* widget : widgets)
  {
    layout->addWidget(widget, 1);
  }

  auto* result = new QWidget{};
  result->setLayout(layout);
  return result;
}

} // namespace

std::optional<TextureSize> parseTextureSize(const QString& str)
{
  static const auto pattern = QRegularExpression{
    QString::fromUtf8("^\\s*(\\d{1,5})\\s*(?:[xX*\u00d7]\\s*(\\d{1,5})\\s*)?$")};

  const auto match = pattern.match(str);
  if (!match.hasMatch())
  {
    return std::nullopt;
  }

  const auto width = match.captured(1).toInt();
  const auto height = match.hasCaptured(2) ? match.captured(2).toInt() : width;
  const auto isValid = [](const auto size) { return size > 0 && size <= MaxTextureSize; };
  return isValid(width) && isValid(height) ? std::optional{TextureSize{width, height}}
                                           : std::nullopt;
}


std::vector<TextureSize> suggestImportSizes(const TextureSize& size)
{
  auto result = std::vector<TextureSize>{};
  for (const auto longSide : SuggestedImportSizes)
  {
    result.push_back(powerOfTwoSize(size, longSide));
  }
  if (
    size.width <= MaxTextureSize && size.height <= MaxTextureSize
    && std::ranges::find(result, size) == result.end())
  {
    result.push_back(size);
  }
  std::ranges::sort(
    result, {}, [](const auto& s) { return std::max(s.width, s.height); });
  return result;
}

TextureSize defaultImportSize(const TextureSize& size)
{
  return std::max(size.width, size.height) <= MaxUnchangedSize
           ? size
           : powerOfTwoSize(size, DefaultImportSize);
}

NewTextureForm::NewTextureForm(QWidget* parent)
  : QWidget{parent}
{
  createGui();
}

NewTextureForm::Mode NewTextureForm::mode() const
{
  return m_mode;
}

std::optional<TextureSize> NewTextureForm::textureSize() const
{
  return parseTextureSize(m_sizeComboBox->currentText());
}

bool NewTextureForm::useOnSelectedFaces() const
{
  return m_facesComboBox->currentData().toBool();
}

void NewTextureForm::startBlank()
{
  if (std::exchange(m_mode, Mode::Blank) == Mode::Import)
  {
    auto sizes = std::vector<TextureSize>{};
    for (const auto size : SuggestedSizes)
    {
      sizes.push_back({size, size});
    }
    setSizes(sizes, DefaultSize);
  }
  start(Mode::Blank);
}

void NewTextureForm::start(const Mode mode)
{
  m_mode = mode;
  m_cropComboBox->setVisible(m_mode == Mode::Import);
  m_scalingComboBox->setVisible(m_mode == Mode::Import);
  m_fieldLayout->setRowVisible(m_colorsRow, m_mode == Mode::Import);
  m_acceptButton->setText(m_mode == Mode::Blank ? tr("Create") : tr("Import"));
  m_facesChosen = false;
  m_sizeComboBox->setFocus();
  emit textureChanged();
}

void NewTextureForm::startImport(
  const TextureSize& imageSize,
  std::vector<RgbaB> palette,
  const std::string& paletteName)
{
  m_imageSize = imageSize;
  m_palette = std::move(palette);
  start(Mode::Import);

  setSizes(suggestImportSizes(imageSize), defaultImportSize(imageSize));
  m_cropComboBox->setCurrentIndex(0);

  // Blending would blur pixel art
  const auto isSmall = std::max(imageSize.width, imageSize.height) <= MaxUnchangedSize;
  m_scalingComboBox->setCurrentIndex(isSmall ? 1 : 0);

  m_colorsComboBox->clear();
  m_colorsComboBox->addItem(tr("All colors"), AllColors);
  if (!m_palette.empty())
  {
    m_colorsComboBox->addItem(
      tr("Colors of %1").arg(QString::fromStdString(paletteName)), PaletteColors);
  }
  for (const auto count : SuggestedColorCounts)
  {
    m_colorsComboBox->addItem(tr("%1 colors").arg(count), count);
  }
  m_ditheringComboBox->setCurrentIndex(0);
  updateImportOptions();
}

std::optional<paint::ImportOptions> NewTextureForm::importOptions() const
{
  const auto size = textureSize();
  if (!size)
  {
    return std::nullopt;
  }

  const auto colors = m_colorsComboBox->currentData().toInt();
  auto result = paint::ImportOptions{};
  result.width = size->width;
  result.height = size->height;
  result.crop = m_cropComboBox->currentData().toBool();
  result.smooth = m_scalingComboBox->currentData().toBool();
  result.maxColors = size_t(std::max(colors, 0));
  result.dithering = paint::Dithering(m_ditheringComboBox->currentData().toInt());
  if (colors == PaletteColors)
  {
    result.palette = m_palette;
  }
  return result;
}

bool NewTextureForm::cropsImage() const
{
  const auto options = importOptions();
  if (m_mode != Mode::Import || !options)
  {
    return false;
  }
  const auto rect = paint::importedRect(m_imageSize.width, m_imageSize.height, *options);
  return rect.width < m_imageSize.width || rect.height < m_imageSize.height;
}

void NewTextureForm::setSizes(
  const std::vector<TextureSize>& sizes, const TextureSize& size)
{
  m_sizeComboBox->clear();
  for (const auto& suggestedSize : sizes)
  {
    m_sizeComboBox->addItem(formatSize(suggestedSize));
  }
  m_sizeComboBox->setCurrentIndex(m_sizeComboBox->findText(formatSize(size)));
}

void NewTextureForm::updateImportOptions()
{
  if (m_mode == Mode::Import)
  {
    // Choices without any effect stay visible, so that the form doesn't jump around
    if (const auto size = textureSize())
    {
      m_cropComboBox->setEnabled(
        size->width * m_imageSize.height != size->height * m_imageSize.width);
      m_scalingComboBox->setEnabled(*size != m_imageSize);
    }
    m_ditheringComboBox->setEnabled(m_colorsComboBox->currentData().toInt() != AllColors);
    emit importOptionsChanged();
  }
}

void NewTextureForm::setSelectedFaceCount(const size_t count)
{
  const auto chosenFaces = m_facesComboBox->currentData();

  m_facesComboBox->clear();
  if (count > 0)
  {
    m_facesComboBox->addItem(tr("Selected faces (%1)").arg(count), true);
  }
  m_facesComboBox->addItem(tr("No faces"), false);
  m_facesComboBox->setCurrentIndex(
    m_facesChosen ? std::max(0, m_facesComboBox->findData(chosenFaces)) : 0);
}

void NewTextureForm::setHint(const QString& hint)
{
  m_messageLabel->setText(hint);
  m_messageLabel->setVisible(!hint.isEmpty());
  m_acceptButton->setEnabled(true);
}

void NewTextureForm::setError(const QString& error)
{
  m_messageLabel->setText(error);
  m_messageLabel->setVisible(true);
  m_acceptButton->setEnabled(false);
}

bool NewTextureForm::event(QEvent* event)
{
  if (event->type() == QEvent::ShortcutOverride)
  {
    // Otherwise, the map window uses these keys for its menu
    const auto key = static_cast<QKeyEvent*>(event)->key();
    if (key == Qt::Key_Escape || key == Qt::Key_Return || key == Qt::Key_Enter)
    {
      event->accept();
      return true;
    }
  }
  return QWidget::event(event);
}

void NewTextureForm::keyPressEvent(QKeyEvent* event)
{
  switch (event->key())
  {
  case Qt::Key_Escape:
    emit cancelled();
    break;
  case Qt::Key_Return:
  case Qt::Key_Enter:
    accept();
    break;
  default:
    // The texture editor must not use this as a shortcut
    event->accept();
    break;
  }
}

void NewTextureForm::createGui()
{
  m_sizeComboBox = new QComboBox{};
  m_sizeComboBox->setObjectName("NewTextureForm_Size");
  m_sizeComboBox->setEditable(true);
  m_sizeComboBox->setInsertPolicy(QComboBox::NoInsert);
  m_sizeComboBox->setCompleter(nullptr);
  m_sizeComboBox->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  for (const auto size : SuggestedSizes)
  {
    m_sizeComboBox->addItem(formatSize({size, size}));
  }
  m_sizeComboBox->setCurrentText(formatSize(DefaultSize));

  m_cropComboBox = createOptionBox(
    "NewTextureForm_Crop", tr("What to do if the image has other proportions"));
  m_cropComboBox->addItem(tr("Crop"), true);
  m_cropComboBox->addItem(tr("Stretch"), false);

  m_scalingComboBox = createOptionBox(
    "NewTextureForm_Scaling", tr("Smooth blends pixels, sharp is better for pixel art"));
  m_scalingComboBox->addItem(tr("Smooth"), true);
  m_scalingComboBox->addItem(tr("Sharp"), false);
  m_sizeRow = createRow({m_sizeComboBox, m_cropComboBox, m_scalingComboBox});

  m_colorsComboBox =
    createOptionBox("NewTextureForm_Colors", tr("The colors that the texture can have"));
  m_ditheringComboBox = createOptionBox(
    "NewTextureForm_Dithering", tr("How to imitate the colors that are missing"));
  m_ditheringComboBox->addItem(tr("No dithering"), int(paint::Dithering::None));
  m_ditheringComboBox->addItem(tr("Pattern"), int(paint::Dithering::Pattern));
  m_ditheringComboBox->addItem(tr("Noise"), int(paint::Dithering::Diffusion));
  m_colorsRow = createRow({m_colorsComboBox, m_ditheringComboBox});

  m_facesComboBox = createOptionBox("NewTextureForm_Faces", {});

  m_messageLabel = new QLabel{};
  m_messageLabel->setObjectName("NewTextureForm_Message");
  m_messageLabel->setWordWrap(true);
  m_messageLabel->setTextFormat(Qt::PlainText);
  m_messageLabel->hide();

  auto* cancelButton = new QPushButton{tr("Cancel")};
  m_acceptButton = new QPushButton{tr("Create")};
  m_acceptButton->setObjectName("NewTextureForm_Accept");
  m_acceptButton->setDefault(true);

  m_fieldLayout = new QFormLayout{};
  m_fieldLayout->setContentsMargins(0, 0, 0, 0);
  m_fieldLayout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
  m_fieldLayout->addRow(tr("Size"), m_sizeRow);
  m_fieldLayout->addRow(tr("Colors"), m_colorsRow);
  m_fieldLayout->addRow(tr("Use on"), m_facesComboBox);

  auto* buttonLayout = new QHBoxLayout{};
  buttonLayout->setContentsMargins(0, 0, 0, 0);
  buttonLayout->addStretch(1);
  buttonLayout->addWidget(cancelButton);
  buttonLayout->addWidget(m_acceptButton);

  auto* columnLayout = new QVBoxLayout{};
  columnLayout->setContentsMargins(0, 0, 0, 0);
  columnLayout->addLayout(m_fieldLayout);
  columnLayout->addWidget(m_messageLabel);
  columnLayout->addLayout(buttonLayout);

  // The pane can be much wider than the fields need
  auto* column = new QWidget{};
  column->setLayout(columnLayout);
  column->setMaximumWidth(MaxFormWidth);

  auto* layout = new QHBoxLayout{};
  layout->setContentsMargins(
    LayoutConstants::WideHMargin,
    LayoutConstants::MediumVMargin,
    LayoutConstants::WideHMargin,
    LayoutConstants::WideVMargin);
  layout->addWidget(column, 1000);
  layout->addStretch(1);
  setLayout(layout);

  connect(m_facesComboBox, &QComboBox::activated, this, [&]() { m_facesChosen = true; });
  connect(
    m_sizeComboBox,
    &QComboBox::currentTextChanged,
    this,
    &NewTextureForm::textureChanged);
  for (auto* comboBox :
       {m_sizeComboBox,
        m_cropComboBox,
        m_scalingComboBox,
        m_colorsComboBox,
        m_ditheringComboBox})
  {
    connect(
      comboBox,
      &QComboBox::currentTextChanged,
      this,
      &NewTextureForm::updateImportOptions);
  }
  connect(m_acceptButton, &QPushButton::clicked, this, &NewTextureForm::accept);
  connect(cancelButton, &QPushButton::clicked, this, &NewTextureForm::cancelled);
}

void NewTextureForm::accept()
{
  if (m_acceptButton->isEnabled())
  {
    emit accepted();
  }
}

} // namespace tb::ui
