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

#include <functional>
#include <optional>
#include <string>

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
 * either a copy of another one, or it's blank, and then this also asks for its size.
 */
class NewTextureForm : public QWidget
{
  Q_OBJECT
public:
  enum class Mode
  {
    Copy,
    Blank,
  };

private:
  Mode m_mode = Mode::Copy;

  QFormLayout* m_fieldLayout = nullptr;
  QLineEdit* m_nameEdit = nullptr;
  QComboBox* m_sizeComboBox = nullptr;
  QComboBox* m_facesComboBox = nullptr;
  QLabel* m_messageLabel = nullptr;
  QPushButton* m_acceptButton = nullptr;

  // The suggested faces follow the selection until the user chooses
  bool m_facesChosen = false;

public:
  explicit NewTextureForm(QWidget* parent = nullptr);

  Mode mode() const;
  std::string name() const;

  /** Returns nothing if the size is invalid. */
  std::optional<TextureSize> textureSize() const;

  TextureFaces faces() const;

  /** Suggests a name, selects the part after the folder and takes the focus. */
  void start(Mode mode, const std::string& name);

  /** Suggests the selected faces if there are any, and no faces otherwise. */
  void setFaceCounts(size_t selectedFaces, size_t allFaces);

  void setHint(const QString& hint);

  /** Shows an error instead of the hint. The form cannot be accepted in the meantime. */
  void setError(const QString& error);

signals:
  void textureChanged();
  void accepted();
  void cancelled();

protected:
  bool event(QEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;

private:
  void createGui();
  void accept();
};

} // namespace tb::ui
