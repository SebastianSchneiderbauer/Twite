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
#include <QLineEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSignalBlocker>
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

// The entries of the list of folders
constexpr auto CurrentFolder = 0;
constexpr auto ChosenFolder = 1;
constexpr auto OtherFolder = 2;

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

std::string suggestCopyName(
  const std::string& name, const std::function<bool(const std::string&)>& isTaken)
{
  auto baseName = name;
  auto number = size_t(2);

  // Continue counting if the name ends with a number already. Longer numbers are
  // something else, like a size or a date.
  const auto lastOther = name.find_last_not_of("0123456789");
  if (lastOther != std::string::npos && lastOther > 0 && name[lastOther] == '_')
  {
    const auto digits = name.substr(lastOther + 1);
    if (!digits.empty() && digits.size() <= 2 && digits.front() != '0')
    {
      baseName = name.substr(0, lastOther);
      number = std::stoul(digits) + 1;
    }
  }

  while (isTaken(baseName + "_" + std::to_string(number)))
  {
    ++number;
  }
  return baseName + "_" + std::to_string(number);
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

std::string NewTextureForm::name() const
{
  const auto name = m_nameEdit->text().toStdString();
  return name.empty() || folder().empty() ? name : folder() + "/" + name;
}

const std::string& NewTextureForm::folder() const
{
  return m_chosenFolder ? *m_chosenFolder : m_currentFolder;
}

void NewTextureForm::setFolders(
  std::string currentFolder, std::optional<std::string> chosenFolder)
{
  m_currentFolder = std::move(currentFolder);
  m_chosenFolder = std::move(chosenFolder);
  updateFolders();
  emit textureChanged();
}

void NewTextureForm::updateFolders()
{
  const auto label = [](const auto& folder) {
    return folder.empty() ? tr("Main folder") : QString::fromStdString(folder);
  };

  m_folderComboBox->clear();
  m_folderComboBox->addItem(
    tr("%1 (like the current texture)").arg(label(m_currentFolder)), CurrentFolder);
  if (m_chosenFolder)
  {
    m_folderComboBox->addItem(label(*m_chosenFolder), ChosenFolder);
  }
  m_folderComboBox->addItem(tr("Choose Folder..."), OtherFolder);
  m_folderComboBox->setCurrentIndex(m_chosenFolder ? 1 : 0);
}

TextureFaces NewTextureForm::faces() const
{
  return copiesFace() ? TextureFaces::Selected
                      : TextureFaces(m_facesComboBox->currentData().toInt());
}

void NewTextureForm::start(const Mode mode, const std::string& name)
{
  if (mode == Mode::Blank && m_mode == Mode::Import)
  {
    auto sizes = std::vector<TextureSize>{};
    for (const auto size : SuggestedSizes)
    {
      sizes.push_back({size, size});
    }
    setSizes(sizes, DefaultSize);
  }

  m_mode = mode;
  m_fieldLayout->setRowVisible(m_sizeRow, m_mode != Mode::Copy);
  m_cropComboBox->setVisible(m_mode == Mode::Import);
  m_scalingComboBox->setVisible(m_mode == Mode::Import);
  m_fieldLayout->setRowVisible(m_colorsRow, m_mode == Mode::Import);
  m_acceptButton->setText(
    m_mode == Mode::Copy    ? tr("Fork")
    : m_mode == Mode::Blank ? tr("Create")
                            : tr("Import"));

  const auto text = QString::fromStdString(name);
  m_nameEdit->setText(text);
  m_nameEdit->setFocus();
  m_nameEdit->selectAll();
  m_facesChosen = false;
  m_wholeTextureChosen = false;
  {
    // Forgets the previous copy without telling anyone, the form isn't ready yet
    const auto blocker = QSignalBlocker{m_partComboBox};
    m_partComboBox->clear();
  }
  setCopySizes({0, 0}, std::nullopt);
}

void NewTextureForm::startImport(
  const std::string& name,
  const TextureSize& imageSize,
  std::vector<RgbaB> palette,
  const std::string& paletteName)
{
  m_imageSize = imageSize;
  m_palette = std::move(palette);
  start(Mode::Import, name);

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

void NewTextureForm::setCopySizes(
  const TextureSize& textureSize, const std::optional<TextureSize>& faceSize)
{
  const auto copiedFace = copiesFace();
  {
    const auto blocker = QSignalBlocker{m_partComboBox};
    m_partComboBox->clear();
    if (m_mode == Mode::Copy && faceSize)
    {
      m_partComboBox->addItem(
        tr("Whole texture (%1)").arg(formatSize(textureSize)), false);
      m_partComboBox->addItem(tr("Selected face (%1)").arg(formatSize(*faceSize)), true);
      m_partComboBox->setCurrentIndex(m_wholeTextureChosen ? 0 : 1);
    }
  }
  m_fieldLayout->setRowVisible(m_partComboBox, m_partComboBox->count() > 0);

  updateFacesRow();
  if (copiesFace() != copiedFace)
  {
    emit textureChanged();
  }
}

bool NewTextureForm::copiesFace() const
{
  return m_mode == Mode::Copy && m_partComboBox->currentData().toBool();
}

/** The other faces don't show the same part, so they can't use the texture. */
void NewTextureForm::updateFacesRow()
{
  m_fieldLayout->setRowVisible(m_facesComboBox, !copiesFace());
}

void NewTextureForm::setFaceCounts(const size_t selectedFaces, const size_t allFaces)
{
  const auto chosenFaces = m_facesComboBox->currentData();

  m_facesComboBox->clear();
  if (selectedFaces > 0)
  {
    m_facesComboBox->addItem(
      tr("Selected faces (%1)").arg(selectedFaces), int(TextureFaces::Selected));
  }
  m_facesComboBox->addItem(tr("No faces"), int(TextureFaces::None));
  if (allFaces > 0)
  {
    m_facesComboBox->addItem(
      tr("All faces with this texture (%1)").arg(allFaces), int(TextureFaces::All));
  }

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
  m_nameEdit = new QLineEdit{};
  m_nameEdit->setObjectName("NewTextureForm_Name");

  m_folderComboBox = createOptionBox(
    "NewTextureForm_Folder",
    tr("A folder that you choose is used for all new textures until you change it"));
  updateFolders();

  m_partComboBox = createOptionBox(
    "NewTextureForm_Part",
    tr("A copy of a face has the size of that face, and is lined up already"));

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
  m_acceptButton = new QPushButton{tr("Fork")};
  m_acceptButton->setObjectName("NewTextureForm_Accept");
  m_acceptButton->setDefault(true);

  m_fieldLayout = new QFormLayout{};
  m_fieldLayout->setContentsMargins(0, 0, 0, 0);
  m_fieldLayout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
  m_fieldLayout->addRow(tr("New name"), m_nameEdit);
  m_fieldLayout->addRow(tr("Folder"), m_folderComboBox);
  m_fieldLayout->addRow(tr("Part"), m_partComboBox);
  m_fieldLayout->addRow(tr("Size"), m_sizeRow);
  m_fieldLayout->addRow(tr("Colors"), m_colorsRow);
  m_fieldLayout->addRow(tr("Use on"), m_facesComboBox);

  auto* buttonLayout = new QHBoxLayout{};
  buttonLayout->setContentsMargins(0, 0, 0, 0);
  buttonLayout->addStretch(1);
  buttonLayout->addWidget(cancelButton);
  buttonLayout->addWidget(m_acceptButton);

  auto* layout = new QVBoxLayout{};
  layout->setContentsMargins(
    LayoutConstants::WideHMargin,
    LayoutConstants::MediumVMargin,
    LayoutConstants::WideHMargin,
    LayoutConstants::WideVMargin);
  layout->addLayout(m_fieldLayout);
  layout->addWidget(m_messageLabel);
  layout->addLayout(buttonLayout);
  setLayout(layout);
  m_fieldLayout->setRowVisible(m_partComboBox, false);

  // The form changes the entries silently, so this is always a choice of the user. It's
  // stored first because the listeners can call setCopySizes.
  connect(m_partComboBox, &QComboBox::currentIndexChanged, this, [&]() {
    m_wholeTextureChosen = !copiesFace();
    updateFacesRow();
    emit textureChanged();
  });
  connect(m_facesComboBox, &QComboBox::activated, this, [&]() { m_facesChosen = true; });
  connect(m_folderComboBox, &QComboBox::activated, this, [&]() {
    const auto choice = m_folderComboBox->currentData().toInt();
    // Whoever listens decides, and sets the folders again if they change
    updateFolders();
    if (choice == OtherFolder)
    {
      emit chooseFolderRequested();
    }
    else if (choice == CurrentFolder && m_chosenFolder)
    {
      emit currentFolderRequested();
    }
  });
  connect(m_nameEdit, &QLineEdit::textChanged, this, &NewTextureForm::textureChanged);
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
