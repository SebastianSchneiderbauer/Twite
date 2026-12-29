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
#include <string>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;

namespace tb::ui
{

/** The faces that get the new texture. */
enum class ForkFaces
{
  Selected,
  All,
  None,
};

/**
 * Suggests a name for a copy by counting up, that is, wall, wall_2, wall_3 and so on.
 */
std::string suggestForkName(
  const std::string& name, const std::function<bool(const std::string&)>& isTaken);

/** Asks for the name of a copy of a texture and for the faces that should use it. */
class ForkTextureForm : public QWidget
{
  Q_OBJECT
private:
  QLineEdit* m_nameEdit = nullptr;
  QComboBox* m_facesComboBox = nullptr;
  QLabel* m_messageLabel = nullptr;
  QPushButton* m_forkButton = nullptr;

  // The suggested faces follow the selection until the user chooses
  bool m_facesChosen = false;

public:
  explicit ForkTextureForm(QWidget* parent = nullptr);

  std::string name() const;
  ForkFaces faces() const;

  /** Suggests a name, selects the part after the folder and takes the focus. */
  void start(const std::string& name);

  /** Suggests the selected faces if there are any, and no faces otherwise. */
  void setFaceCounts(size_t selectedFaces, size_t allFaces);

  void setHint(const QString& hint);

  /** Shows an error instead of the hint. The form cannot be accepted in the meantime. */
  void setError(const QString& error);

signals:
  void nameChanged();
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
