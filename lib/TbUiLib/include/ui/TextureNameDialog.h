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

#include <QDialog>

#include "base/Result.h"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace tb::ui
{
class MapDocument;

/** Asks for the name of a texture and for the folder in which it's saved. */
class TextureNameDialog : public QDialog
{
  Q_OBJECT
public:
  /** Returns an error that says why if a material cannot have the given name. */
  using CheckName = std::function<Result<void>(const std::string&)>;

private:
  MapDocument& m_document;
  CheckName m_checkName;

  // Relative to the folder that contains all textures
  std::vector<std::string> m_folders;
  size_t m_folder = 0;

  QLineEdit* m_nameEdit = nullptr;
  QComboBox* m_folderComboBox = nullptr;
  QLabel* m_messageLabel = nullptr;
  QPushButton* m_acceptButton = nullptr;

public:
  /**
   * Suggests the given name, which includes its folder. The user can also choose one of
   * the other folders, or any folder on the disk that can contain textures.
   */
  TextureNameDialog(
    MapDocument& document,
    const QString& title,
    const QString& acceptText,
    const std::string& materialName,
    const std::vector<std::string>& otherFolders,
    CheckName checkName,
    QWidget* parent = nullptr);

  /** The full name of the material, including the folder. */
  std::string materialName() const;
  const std::string& folder() const;

  /**
   * Chooses a folder on the disk. Shows a message if maps can't use textures from it.
   */
  void setFolder(const std::filesystem::path& path);

private:
  void createGui(const QString& acceptText, const QString& name);
  void updateFolders();
  void updateMessage();
  void chooseFolder();
};

} // namespace tb::ui
