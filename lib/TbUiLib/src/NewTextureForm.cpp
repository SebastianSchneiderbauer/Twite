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
#include <QVBoxLayout>

#include "ui/ViewConstants.h"

#include <algorithm>
#include <array>

namespace tb::ui
{
namespace
{

constexpr auto MaxTextureSize = 4096;
constexpr auto SuggestedSizes = std::array{16, 32, 64, 128, 256};
constexpr auto DefaultSizeIndex = 2;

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
  return m_nameEdit->text().toStdString();
}

TextureFaces NewTextureForm::faces() const
{
  return TextureFaces(m_facesComboBox->currentData().toInt());
}

void NewTextureForm::start(const Mode mode, const std::string& name)
{
  m_mode = mode;
  m_fieldLayout->setRowVisible(m_sizeComboBox, m_mode == Mode::Blank);
  m_acceptButton->setText(m_mode == Mode::Copy ? tr("Fork") : tr("Create"));

  const auto text = QString::fromStdString(name);
  m_nameEdit->setText(text);
  m_nameEdit->setFocus();
  m_nameEdit->setSelection(
    int(text.lastIndexOf('/')) + 1, int(text.size() - text.lastIndexOf('/')) - 1);
  m_facesChosen = false;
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

  m_sizeComboBox = new QComboBox{};
  m_sizeComboBox->setObjectName("NewTextureForm_Size");
  m_sizeComboBox->setEditable(true);
  m_sizeComboBox->setInsertPolicy(QComboBox::NoInsert);
  m_sizeComboBox->setCompleter(nullptr);
  m_sizeComboBox->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  for (const auto size : SuggestedSizes)
  {
    m_sizeComboBox->addItem(tr("%1 x %1").arg(size));
  }
  m_sizeComboBox->setCurrentIndex(DefaultSizeIndex);

  m_facesComboBox = new QComboBox{};
  m_facesComboBox->setObjectName("NewTextureForm_Faces");
  // The texts must not widen the pane
  m_facesComboBox->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  m_facesComboBox->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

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
  m_fieldLayout->addRow(tr("Size"), m_sizeComboBox);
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

  connect(m_facesComboBox, &QComboBox::activated, this, [&]() { m_facesChosen = true; });
  connect(m_nameEdit, &QLineEdit::textChanged, this, &NewTextureForm::textureChanged);
  connect(
    m_sizeComboBox,
    &QComboBox::currentTextChanged,
    this,
    &NewTextureForm::textureChanged);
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
