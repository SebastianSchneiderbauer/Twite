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

#include "ui/ForkTextureForm.h"

#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include "ui/ViewConstants.h"

#include <algorithm>

namespace tb::ui
{

std::string suggestForkName(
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

ForkTextureForm::ForkTextureForm(QWidget* parent)
  : QWidget{parent}
{
  createGui();
}

std::string ForkTextureForm::name() const
{
  return m_nameEdit->text().toStdString();
}

ForkFaces ForkTextureForm::faces() const
{
  return ForkFaces(m_facesComboBox->currentData().toInt());
}

void ForkTextureForm::start(const std::string& name)
{
  const auto text = QString::fromStdString(name);
  m_nameEdit->setText(text);
  m_nameEdit->setFocus();
  m_nameEdit->setSelection(
    int(text.lastIndexOf('/')) + 1, int(text.size() - text.lastIndexOf('/')) - 1);
  m_facesChosen = false;
}

void ForkTextureForm::setFaceCounts(const size_t selectedFaces, const size_t allFaces)
{
  const auto chosenFaces = m_facesComboBox->currentData();

  m_facesComboBox->clear();
  if (selectedFaces > 0)
  {
    m_facesComboBox->addItem(
      tr("Selected faces (%1)").arg(selectedFaces), int(ForkFaces::Selected));
  }
  m_facesComboBox->addItem(tr("No faces"), int(ForkFaces::None));
  if (allFaces > 0)
  {
    m_facesComboBox->addItem(
      tr("All faces with this texture (%1)").arg(allFaces), int(ForkFaces::All));
  }

  m_facesComboBox->setCurrentIndex(
    m_facesChosen ? std::max(0, m_facesComboBox->findData(chosenFaces)) : 0);
}

void ForkTextureForm::setHint(const QString& hint)
{
  m_messageLabel->setText(hint);
  m_messageLabel->setVisible(!hint.isEmpty());
  m_forkButton->setEnabled(true);
}

void ForkTextureForm::setError(const QString& error)
{
  m_messageLabel->setText(error);
  m_messageLabel->setVisible(true);
  m_forkButton->setEnabled(false);
}

bool ForkTextureForm::event(QEvent* event)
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

void ForkTextureForm::keyPressEvent(QKeyEvent* event)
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

void ForkTextureForm::createGui()
{
  m_nameEdit = new QLineEdit{};
  m_nameEdit->setObjectName("ForkTextureForm_Name");

  m_facesComboBox = new QComboBox{};
  m_facesComboBox->setObjectName("ForkTextureForm_Faces");
  // The texts must not widen the pane
  m_facesComboBox->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  m_facesComboBox->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

  m_messageLabel = new QLabel{};
  m_messageLabel->setObjectName("ForkTextureForm_Message");
  m_messageLabel->setWordWrap(true);
  m_messageLabel->setTextFormat(Qt::PlainText);
  m_messageLabel->hide();

  auto* cancelButton = new QPushButton{tr("Cancel")};
  m_forkButton = new QPushButton{tr("Fork")};
  m_forkButton->setObjectName("ForkTextureForm_Fork");
  m_forkButton->setDefault(true);

  auto* fieldLayout = new QFormLayout{};
  fieldLayout->setContentsMargins(0, 0, 0, 0);
  fieldLayout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
  fieldLayout->addRow(tr("New name"), m_nameEdit);
  fieldLayout->addRow(tr("Use on"), m_facesComboBox);

  auto* buttonLayout = new QHBoxLayout{};
  buttonLayout->setContentsMargins(0, 0, 0, 0);
  buttonLayout->addStretch(1);
  buttonLayout->addWidget(cancelButton);
  buttonLayout->addWidget(m_forkButton);

  auto* layout = new QVBoxLayout{};
  layout->setContentsMargins(
    LayoutConstants::WideHMargin,
    LayoutConstants::MediumVMargin,
    LayoutConstants::WideHMargin,
    LayoutConstants::WideVMargin);
  layout->addLayout(fieldLayout);
  layout->addWidget(m_messageLabel);
  layout->addLayout(buttonLayout);
  setLayout(layout);

  connect(m_facesComboBox, &QComboBox::activated, this, [&]() { m_facesChosen = true; });
  connect(m_nameEdit, &QLineEdit::textChanged, this, &ForkTextureForm::nameChanged);
  connect(m_forkButton, &QPushButton::clicked, this, &ForkTextureForm::accept);
  connect(cancelButton, &QPushButton::clicked, this, &ForkTextureForm::cancelled);
}

void ForkTextureForm::accept()
{
  if (m_forkButton->isEnabled())
  {
    emit accepted();
  }
}

} // namespace tb::ui
