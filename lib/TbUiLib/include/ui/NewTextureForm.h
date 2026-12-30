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

#include <optional>
#include <string>
#include <vector>

class QComboBox;
class QFormLayout;
class QLabel;
class QPushButton;

namespace tb::ui
{

constexpr auto MaxTextureSize = 4096;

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

/**
 * Asks for the size of a new texture, which is blank or made from an image, and whether
 * the selected faces should use it. Also asks for the way in which an image is converted.
 */
class NewTextureForm : public QWidget
{
  Q_OBJECT
public:
  enum class Mode
  {
    Blank,
    Import,
  };

private:
  Mode m_mode = Mode::Blank;

  QFormLayout* m_fieldLayout = nullptr;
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

  // Only used for an import
  TextureSize m_imageSize = {0, 0};
  std::vector<RgbaB> m_palette;

  // The suggested faces follow the selection until the user chooses
  bool m_facesChosen = false;

public:
  explicit NewTextureForm(QWidget* parent = nullptr);

  Mode mode() const;

  /** Returns nothing if the size is invalid. */
  std::optional<TextureSize> textureSize() const;

  /** Whether the selected faces should get the texture. */
  bool useOnSelectedFaces() const;

  /** Takes the focus. */
  void startBlank();

  /**
   * Asks how to convert an image of the given size. The palette can be used for it unless
   * it's empty, and the given name says where it comes from.
   */
  void startImport(
    const TextureSize& imageSize,
    std::vector<RgbaB> palette,
    const std::string& paletteName);

  /** Returns nothing if the size is invalid. */
  std::optional<paint::ImportOptions> importOptions() const;

  /** Whether a part of the image is cut off. */
  bool cropsImage() const;

  /** Suggests the selected faces if there are any, and no faces otherwise. */
  void setSelectedFaceCount(size_t count);

  void setHint(const QString& hint);

  /** Shows an error instead of the hint. The form cannot be accepted in the meantime. */
  void setError(const QString& error);

signals:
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
  void start(Mode mode);
  void updateImportOptions();
  void accept();
};

} // namespace tb::ui
