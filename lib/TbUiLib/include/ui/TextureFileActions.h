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

#include <QCoreApplication>

#include "base/NotifierConnection.h"
#include "base/Result.h"

#include "vm/vec.h"

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

class QMenu;
class QWidget;

namespace tb::mdl
{
class BrushFaceHandle;
} // namespace tb::mdl

namespace tb::ui
{
class MapDocument;
class PaintSession;

/** What is forked, and which faces get the copy. */
enum class ForkTarget
{
  /** The part on the selected face if there is a single one, or else SelectedFaces. */
  Automatic,
  /** Only the part that the selected face shows. The copy has the size of that face. */
  SelectedFace,
  /** The other targets copy the whole texture. */
  SelectedFaces,
  AllFaces,
  NoFaces,
};

/**
 * Suggests a name for a copy by counting up, that is, wall, wall_2, wall_3 and so on.
 */
std::string suggestCopyName(
  const std::string& name, const std::function<bool(const std::string&)>& isTaken);

/** Suggests wall_fork for a copy of wall, and wall_fork_2 for a copy of wall_fork. */
std::string suggestForkName(
  const std::string& name, const std::function<bool(const std::string&)>& isTaken);

/**
 * Creates, saves, renames and deletes textures, and changes the faces of the map with
 * them.
 *
 * New textures are drafts, see PaintSession. They have the name already under which they
 * will probably be saved, so that the map doesn't change again then. If a draft is
 * discarded, its faces get back what they had before.
 */
class TextureFileActions
{
  Q_DECLARE_TR_FUNCTIONS(TextureFileActions)
private:
  /** What the faces had before they got a draft. */
  struct DraftOrigin
  {
    struct Face
    {
      // Brushes in linked groups change together, so they share their entry
      std::string linkId;
      size_t faceIndex;
      std::string materialName;
    };

    // For all faces that aren't in the list
    std::string materialName;
    vm::vec2f offset = {0, 0};
    std::vector<Face> faces = {};
  };

  MapDocument& m_document;
  PaintSession& m_paintSession;

  // The parent of all dialogs
  QWidget* m_widget;

  // The keys are the names of the drafts in lower case
  std::map<std::string, DraftOrigin> m_draftOrigins;

  NotifierConnection m_notifierConnection;

public:
  /** Everything must outlive this object. */
  TextureFileActions(MapDocument& document, PaintSession& paintSession, QWidget* widget);

  /** The selected face if it's the only one, and if it has the given material. */
  std::optional<mdl::BrushFaceHandle> selectedFace(const std::string& materialName) const;

  /**
   * Creates a copy of a texture as a draft and returns its name. The paint document of
   * the texture must have been opened.
   */
  Result<std::string> fork(const std::string& materialName, ForkTarget target);

  /**
   * Creates a draft with a name like the given one and returns its actual name. It
   * belongs to the folder that the user chose last, or to the folder of the given other
   * material. The function must create the draft in the paint session.
   */
  Result<std::string> create(
    const std::string& name,
    const std::string& otherMaterialName,
    bool useOnSelectedFaces,
    const std::function<Result<void>(const std::string&)>& createDraft);

  /** Asks for a name. Returns false if the draft wasn't saved. */
  bool saveDraft(const std::string& draftName);

  /** Also makes sure that the faces of the map still find the texture. */
  Result<void> saveDraft(const std::string& draftName, const std::string& materialName);

  /** Gives the faces back what they had before, without asking. */
  void discardDraft(const std::string& draftName);
  void discardAllDrafts();

  /** The drafts that faces of the map have. */
  std::vector<std::string> usedDrafts() const;

  /** Whether the texture has a file of its own. */
  Result<void> checkOwnFile(const std::string& materialName) const;

  /** Asks for a new name. */
  void rename(const std::string& materialName);
  Result<void> rename(
    const std::string& materialName, const std::string& newMaterialName);

  /** Tells the user how many faces have the texture, and asks whether to delete it. */
  void remove(const std::string& materialName);

  /** The function deletes a single file. The faces have no texture afterwards. */
  Result<void> remove(
    const std::string& materialName,
    const std::function<Result<void>(const std::filesystem::path&)>& deleteFile);

  /** Shows the texture file in the file manager. */
  void reveal(const std::string& materialName) const;

  /** Adds an entry for everything that can be done with the file of the texture. */
  void addToMenu(QMenu& menu, const std::string& materialName);

private:
  std::string targetFolder(const std::string& otherMaterialName) const;
  bool materialExists(const std::string& materialName) const;
  void replaceEverywhere(
    const std::string& materialName, const std::string& newMaterialName);
  void restoreFaces(const std::string& draftName);
  void materialWasRenamed(
    const std::string& materialName, const std::string& newMaterialName);
};

} // namespace tb::ui
