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

#include <QWidget>

#include "paint/ImportImage.h"

#include <functional>
#include <optional>
#include <string>
#include <vector>

class QComboBox;
class QFormLayout;
class QLabel;
class QLineEdit;
class QPushButton;

namespace tb::ui
{

struct TextureSize
{
  int width;
  int height;

  bool operator==(const TextureSize& other) const = default;
};

/** Reads a size like 64 x 128, or just 64 for a square. */
std::optional<TextureSize> parseTextureSize(const QString& str);

/** Sizes with powers of two and roughly the same proportions, and the size itself. */
std::vector<TextureSize> suggestImportSizes(const TextureSize& size);

/** Small images are probably textures already, and larger ones become 128 pixels large.
 */
TextureSize defaultImportSize(const TextureSize& size);

/** The faces that get the new texture. */
enum class TextureFaces
{
  Selected,
  All,
  None,
};

/**
 * Suggests a name for a copy by counting up, that is, wall, wall_2, wall_3 and so on.
 */
std::string suggestCopyName(
  const std::string& name, const std::function<bool(const std::string&)>& isTaken);

/**
 * Asks for the name of a new texture and for the faces that should use it. The texture is
 * a copy of another one, blank, or made from an image. This also asks for its size unless
 * it's a copy, and for the way in which an image is converted.
 */
class NewTextureForm : public QWidget
{
  Q_OBJECT
public:
  enum class Mode
  {
    Copy,
    Blank,
    Import,
  };

private:
  Mode m_mode = Mode::Copy;

  QFormLayout* m_fieldLayout = nullptr;
  QLineEdit* m_nameEdit = nullptr;
  QComboBox* m_folderComboBox = nullptr;
  QComboBox* m_partComboBox = nullptr;
  QComboBox* m_sizeComboBox = nullptr;
  QComboBox* m_cropComboBox = nullptr;
  QComboBox* m_scalingComboBox = nullptr;
  QWidget* m_sizeRow = nullptr;
  QComboBox* m_colorsComboBox = nullptr;
  QComboBox* m_ditheringComboBox = nullptr;
  QWidget* m_colorsRow = nullptr;
  QComboBox* m_facesComboBox = nullptr;
  QLabel* m_messageLabel = nullptr;
  QPushButton* m_acceptButton = nullptr;

  // The folder of the current texture, and the one that the user chose instead
  std::string m_currentFolder;
  std::optional<std::string> m_chosenFolder;

  // Only used for an import
  TextureSize m_imageSize = {0, 0};
  std::vector<RgbaB> m_palette;

  // The suggested faces follow the selection until the user chooses
  bool m_facesChosen = false;

  // Kept while no face is selected, so that the choice also counts for the next face
  bool m_wholeTextureChosen = false;

public:
  explicit NewTextureForm(QWidget* parent = nullptr);

  Mode mode() const;

  /** The full name of the material, including the folder. */
  std::string name() const;

  /** The folder in which the texture is created, or an empty string for the root. */
  const std::string& folder() const;

  /**
   * Sets the folder of the current texture, and the folder that the user chose for all
   * new textures, if any. The latter is used if it's given.
   */
  void setFolders(std::string currentFolder, std::optional<std::string> chosenFolder);

  /** Returns nothing if the size is invalid. */
  std::optional<TextureSize> textureSize() const;

  TextureFaces faces() const;

  /** Suggests a name without its folder, selects it and takes the focus. */
  void start(Mode mode, const std::string& name);

  /**
   * Asks how to convert an image of the given size. The palette can be used for it unless
   * it's empty, and the given name says where it comes from.
   */
  void startImport(
    const std::string& name,
    const TextureSize& imageSize,
    std::vector<RgbaB> palette,
    const std::string& paletteName);

  /** Returns nothing if the size is invalid. */
  std::optional<paint::ImportOptions> importOptions() const;

  /** Whether a part of the image is cut off. */
  bool cropsImage() const;

  /**
   * Lets the user choose between a copy of the whole texture and of the part that the
   * selected face shows, if there is one. Suggests the face.
   */
  void setCopySizes(
    const TextureSize& textureSize, const std::optional<TextureSize>& faceSize);

  /** Whether only the part that the selected face shows is copied. */
  bool copiesFace() const;

  /** Suggests the selected faces if there are any, and no faces otherwise. */
  void setFaceCounts(size_t selectedFaces, size_t allFaces);

  void setHint(const QString& hint);

  /** Shows an error instead of the hint. The form cannot be accepted in the meantime. */
  void setError(const QString& error);

signals:
  /** The user wants to choose another folder for all new textures. */
  void chooseFolderRequested();

  /** New textures should go to the folder of the current texture again. */
  void currentFolderRequested();

  void textureChanged();
  void importOptionsChanged();
  void accepted();
  void cancelled();

protected:
  bool event(QEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;

private:
  void createGui();
  void setSizes(const std::vector<TextureSize>& sizes, const TextureSize& size);
  void updateFolders();
  void updateImportOptions();
  void updateFacesRow();
  void accept();
};

} // namespace tb::ui
