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

#include "ui/TextureNameDialog.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>

#include "fs/DiskIO.h"
#include "fs/PathInfo.h"
#include "mdl/AssetManager.h"
#include "mdl/Map.h"
#include "ui/MapDocument.h"
#include "ui/QPathUtils.h"
#include "ui/ViewConstants.h"

#include "kd/ranges/contains.h"
#include "kd/result.h"

#include <algorithm>
#include <utility>

namespace tb::ui
{
namespace
{

constexpr auto OtherFolder = -1;

} // namespace

TextureNameDialog::TextureNameDialog(
  MapDocument& document,
  const QString& title,
  const QString& acceptText,
  const std::string& materialName,
  const std::vector<std::string>& otherFolders,
  CheckName checkName,
  QWidget* parent)
  : QDialog{parent}
  , m_document{document}
  , m_checkName{std::move(checkName)}
{
  const auto separator = materialName.rfind('/');
  const auto hasFolder = separator != std::string::npos;
  m_folders.push_back(hasFolder ? materialName.substr(0, separator) : std::string{});
  for (const auto& folder : otherFolders)
  {
    if (!kdl::ranges::contains(m_folders, folder))
    {
      m_folders.push_back(folder);
    }
  }

  setWindowTitle(title);
  createGui(
    acceptText,
    QString::fromStdString(
      hasFolder ? materialName.substr(separator + 1) : materialName));
  updateFolders();
  updateMessage();
}

std::string TextureNameDialog::materialName() const
{
  const auto name = m_nameEdit->text().trimmed().toStdString();
  return name.empty() || folder().empty() ? name : folder() + "/" + name;
}

const std::string& TextureNameDialog::folder() const
{
  return m_folders[m_folder];
}

void TextureNameDialog::setFolder(const std::filesystem::path& path)
{
  m_document.map().assetManager().newTextureFolder(path)
    | kdl::transform([&](auto newFolder) {
        const auto it = std::ranges::find(m_folders, newFolder);
        m_folder = size_t(it - m_folders.begin());
        if (it == m_folders.end())
        {
          m_folders.push_back(std::move(newFolder));
        }
        updateFolders();
        updateMessage();
      })
    | kdl::transform_error([&](const auto& e) {
        // The previous folder is still chosen, so the dialog can be accepted
        m_messageLabel->setText(QString::fromStdString(e.msg));
      });
}

void TextureNameDialog::createGui(const QString& acceptText, const QString& name)
{
  m_nameEdit = new QLineEdit{name};
  m_nameEdit->setObjectName("TextureNameDialog_Name");
  m_nameEdit->setMinimumWidth(280);
  m_nameEdit->selectAll();

  m_folderComboBox = new QComboBox{};
  m_folderComboBox->setObjectName("TextureNameDialog_Folder");
  m_folderComboBox->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
  m_folderComboBox->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);

  m_messageLabel = new QLabel{};
  m_messageLabel->setObjectName("TextureNameDialog_Message");
  m_messageLabel->setTextFormat(Qt::PlainText);
  m_messageLabel->setWordWrap(true);
  m_messageLabel->setAlignment(Qt::AlignLeft | Qt::AlignTop);
  // There is always space for a message, so that the dialog doesn't jump around
  m_messageLabel->setMinimumHeight(2 * fontMetrics().lineSpacing());

  auto* buttonBox = new QDialogButtonBox{QDialogButtonBox::Cancel};
  m_acceptButton = buttonBox->addButton(acceptText, QDialogButtonBox::AcceptRole);
  m_acceptButton->setObjectName("TextureNameDialog_Accept");
  m_acceptButton->setDefault(true);

  auto* formLayout = new QFormLayout{};
  formLayout->setContentsMargins(0, 0, 0, 0);
  formLayout->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
  formLayout->addRow(tr("Name"), m_nameEdit);
  formLayout->addRow(tr("Folder"), m_folderComboBox);

  auto* layout = new QVBoxLayout{};
  layout->setContentsMargins(
    LayoutConstants::DialogOuterMargin,
    LayoutConstants::DialogOuterMargin,
    LayoutConstants::DialogOuterMargin,
    LayoutConstants::DialogOuterMargin);
  layout->setSpacing(LayoutConstants::WideVMargin);
  layout->addLayout(formLayout);
  layout->addWidget(m_messageLabel);
  layout->addWidget(buttonBox);
  setLayout(layout);

  connect(m_nameEdit, &QLineEdit::textChanged, this, &TextureNameDialog::updateMessage);
  connect(m_folderComboBox, &QComboBox::activated, this, [&]() {
    const auto index = m_folderComboBox->currentData().toInt();
    if (index == OtherFolder)
    {
      updateFolders();
      chooseFolder();
    }
    else
    {
      m_folder = size_t(index);
      updateMessage();
    }
  });
  connect(buttonBox, &QDialogButtonBox::accepted, this, &QDialog::accept);
  connect(buttonBox, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

void TextureNameDialog::updateFolders()
{
  m_folderComboBox->clear();
  for (size_t i = 0; i < m_folders.size(); ++i)
  {
    m_folderComboBox->addItem(
      m_folders[i].empty() ? tr("Main folder") : QString::fromStdString(m_folders[i]),
      int(i));
  }
  m_folderComboBox->addItem(tr("Choose Folder..."), OtherFolder);
  m_folderComboBox->setCurrentIndex(int(m_folder));
}

void TextureNameDialog::updateMessage()
{
  const auto error =
    m_checkName(materialName()) | kdl::transform([]() { return QString{}; })
    | kdl::transform_error([](const auto& e) { return QString::fromStdString(e.msg); })
    | kdl::value();
  m_messageLabel->setText(error);
  m_acceptButton->setEnabled(error.isEmpty());
}

void TextureNameDialog::chooseFolder()
{
  m_document.map().assetManager().newTextureRootPath()
    | kdl::transform([&](const auto& rootPath) {
        const auto folderPath = rootPath / folder();
        const auto startPath = fs::Disk::pathInfo(folderPath) == fs::PathInfo::Directory
                                 ? folderPath
                                 : rootPath;
        const auto path = QFileDialog::getExistingDirectory(
          this, tr("Folder for the Texture"), pathAsQString(startPath));
        if (!path.isEmpty())
        {
          setFolder(pathFromQString(path));
        }
      })
    | kdl::transform_error(
      [&](const auto& e) { m_messageLabel->setText(QString::fromStdString(e.msg)); });
}

} // namespace tb::ui
