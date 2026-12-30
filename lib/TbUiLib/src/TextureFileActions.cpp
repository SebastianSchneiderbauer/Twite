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

#include "ui/TextureFileActions.h"

#include <QFile>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>

#include "base/Logger.h"
#include "base/PreferenceManager.h"
#include "gl/Material.h"
#include "mdl/AssetManager.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushFaceHandle.h"
#include "mdl/BrushNode.h"
#include "mdl/GameConfig.h"
#include "mdl/GameInfo.h"
#include "mdl/Map.h"
#include "mdl/Map_Assets.h"
#include "mdl/Map_FaceTexture.h"
#include "mdl/Map_ReplaceMaterial.h"
#include "mdl/Map_Selection.h"
#include "mdl/MaterialManager.h"
#include "mdl/UpdateBrushFaceAttributes.h"
#include "paint/PaintDocument.h"
#include "ui/MapDocument.h"
#include "ui/PaintSession.h"
#include "ui/QPathUtils.h"
#include "ui/RevealFile.h"
#include "ui/TextureNameDialog.h"

#include "kd/ranges/contains.h"
#include "kd/result.h"
#include "kd/string_compare.h"
#include "kd/string_format.h"

#include <fmt/format.h>

#include <algorithm>
#include <utility>

namespace tb::ui
{
namespace
{

// Stands for the textures folder itself, because no value means that none was chosen
constexpr auto RootName = ".";

/** The folder for new textures, relative to the textures folder. */
Preference<std::filesystem::path> newTextureFolderPreference(const mdl::Map& map)
{
  return {
    std::filesystem::path{"Games"} / map.gameInfo().gameConfig.name
      / "New Texture Folder",
    {}};
}

std::optional<std::string> chosenFolder(const mdl::Map& map)
{
  const auto folder = pref(newTextureFolderPreference(map)).generic_string();
  return folder.empty()       ? std::nullopt
         : folder == RootName ? std::optional{std::string{}}
                              : std::optional{folder};
}

/** Textures go to the folder of the current texture again if there is no folder. */
void setChosenFolder(const mdl::Map& map, const std::optional<std::string>& folder)
{
  auto& prefs = PreferenceManager::instance();
  prefs.set(
    newTextureFolderPreference(map),
    std::filesystem::path{
      !folder           ? std::string{}
      : folder->empty() ? std::string{RootName}
                        : *folder});
  prefs.saveChanges();
}

std::string folderOf(const std::string& materialName)
{
  const auto separator = materialName.rfind('/');
  return separator != std::string::npos ? materialName.substr(0, separator)
                                        : std::string{};
}

/** Makes sure that the material is listed in the material browser. */
void enableMaterialCollection(mdl::Map& map, const std::string& materialName)
{
  if (const auto* material = map.assetManager().materialManager().material(materialName))
  {
    const auto collection = std::filesystem::path{material->collectionName()};
    if (auto collections = mdl::enabledMaterialCollections(map);
        !kdl::ranges::contains(collections, collection))
    {
      collections.push_back(collection);
      mdl::setEnabledMaterialCollections(map, collections);
    }
  }
}

} // namespace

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

std::string suggestForkName(
  const std::string& name, const std::function<bool(const std::string&)>& isTaken)
{
  constexpr auto Suffix = std::string_view{"_fork"};

  // A copy of wall_fork or wall_fork_2 is another copy of wall
  const auto position = name.rfind(Suffix);
  const auto isFork = position != std::string::npos && position > 0
                      && name.find_first_not_of("_0123456789", position + Suffix.size())
                           == std::string::npos;
  const auto result = (isFork ? name.substr(0, position) : name) + std::string{Suffix};
  return isTaken(result) ? suggestCopyName(result, isTaken) : result;
}

TextureFileActions::TextureFileActions(
  MapDocument& document, PaintSession& paintSession, QWidget* widget)
  : m_document{document}
  , m_paintSession{paintSession}
  , m_widget{widget}
{
  m_notifierConnection += m_paintSession.materialWasRenamedNotifier.connect(
    [&](const auto& oldName, const auto& newName) {
      materialWasRenamed(oldName, newName);
    });
}

std::optional<mdl::BrushFaceHandle> TextureFileActions::selectedFace(
  const std::string& materialName) const
{
  const auto& faces = m_document.map().selection().brushFaces;
  return faces.size() == 1
             && kdl::ci::str_is_equal(faces.front().face().materialName(), materialName)
           ? std::optional{faces.front()}
           : std::nullopt;
}

Result<std::string> TextureFileActions::fork(
  const std::string& materialName, const ForkTarget target)
{
  auto& map = m_document.map();

  auto face = std::optional<mdl::BrushFaceHandle>{};
  auto area = mdl::FaceTextureArea{};
  if (target == ForkTarget::Automatic || target == ForkTarget::SelectedFace)
  {
    face = selectedFace(materialName);
    if (face)
    {
      auto faceArea = mdl::faceTextureArea(face->face());
      if (faceArea.is_success())
      {
        area = std::move(faceArea) | kdl::value();
      }
      else if (target == ForkTarget::SelectedFace)
      {
        return std::move(faceArea)
               | kdl::transform([](const auto&) { return std::string{}; });
      }
      else
      {
        face = std::nullopt;
      }
    }
    else if (target == ForkTarget::SelectedFace)
    {
      return Error{"Select a single face with this texture."};
    }
  }

  const auto folder = targetFolder(materialName);
  const auto prefix = folder.empty() ? std::string{} : folder + "/";
  const auto draftName =
    prefix
    + suggestForkName(
      materialName.substr(materialName.rfind('/') + 1),
      [&](const auto& name) { return materialExists(prefix + name); });

  const auto* paintDocument = m_paintSession.document(materialName);
  const auto created =
    face ? m_paintSession.create(
             draftName,
             cropRepeated(*paintDocument, {area.x, area.y, area.width, area.height}))
         : m_paintSession.fork(materialName, draftName);
  return created | kdl::transform([&]() {
           auto origin = DraftOrigin{materialName};
           enableMaterialCollection(map, draftName);

           auto changed = false;
           if (face)
           {
             const auto oldOffset = face->face().uvAttributes().offset;
             changed = mdl::setFaceTexture(map, *face, draftName, area);
             origin.offset = oldOffset - face->face().uvAttributes().offset;
           }
           else
           {
             changed = mdl::replaceMaterial(
               map,
               target == ForkTarget::NoFaces ? std::vector<mdl::BrushFaceHandle>{}
               : target == ForkTarget::AllFaces
                 ? mdl::facesWithMaterial(map, materialName)
                 : mdl::selectedFacesWithMaterial(map, materialName),
               draftName);
           }
           m_draftOrigins.insert_or_assign(kdl::str_to_lower(draftName), origin);

           if (changed)
           {
             m_document.logger().info() << fmt::format(
               "Forked texture {}. The copy is a draft until you save it.", materialName);
           }
           else
           {
             m_document.logger().error() << fmt::format(
               "Forked texture {}, but the faces could not be changed", materialName);
           }
           map.setCurrentMaterialName(draftName);
           return draftName;
         });
}

Result<std::string> TextureFileActions::create(
  const std::string& name,
  const std::string& otherMaterialName,
  const bool useOnSelectedFaces,
  const std::function<Result<void>(const std::string&)>& createDraft)
{
  const auto folder = targetFolder(otherMaterialName);
  const auto prefix = folder.empty() ? std::string{} : folder + "/";
  const auto isTaken = [&](const auto& newName) {
    return materialExists(prefix + newName);
  };
  const auto draftName = prefix + (isTaken(name) ? suggestCopyName(name, isTaken) : name);

  return createDraft(draftName) | kdl::transform([&]() {
           auto& map = m_document.map();
           enableMaterialCollection(map, draftName);

           const auto faces = useOnSelectedFaces ? map.selection().allBrushFaces()
                                                 : std::vector<mdl::BrushFaceHandle>{};
           auto origin = DraftOrigin{mdl::BrushFace::NoMaterialName};
           for (const auto& face : faces)
           {
             origin.faces.push_back(
               {face.node().linkId(), face.faceIndex(), face.face().materialName()});
           }
           m_draftOrigins.insert_or_assign(
             kdl::str_to_lower(draftName), std::move(origin));

           if (!mdl::replaceMaterial(map, faces, draftName))
           {
             m_document.logger().error()
               << "The faces that should have the new texture could not be changed";
           }
           map.setCurrentMaterialName(draftName);
           return draftName;
         });
}

bool TextureFileActions::saveDraft(const std::string& draftName)
{
  auto& map = m_document.map();

  // Also the folder of the texture that was forked, for the case that the user has chosen
  // another one before
  auto folders = std::vector<std::string>{};
  if (const auto folder = chosenFolder(map))
  {
    folders.push_back(*folder);
  }
  auto originalFolder = std::optional<std::string>{};
  if (const auto it = m_draftOrigins.find(kdl::str_to_lower(draftName));
      it != m_draftOrigins.end()
      && it->second.materialName != mdl::BrushFace::NoMaterialName)
  {
    originalFolder = folderOf(it->second.materialName);
    folders.push_back(*originalFolder);
  }

  auto dialog = TextureNameDialog{
    m_document,
    tr("Save Texture"),
    tr("Save"),
    draftName,
    folders,
    [&](const auto& name) { return m_paintSession.checkDraftName(draftName, name); },
    m_widget};
  if (dialog.exec() != QDialog::Accepted)
  {
    return false;
  }

  const auto folder = dialog.folder();
  return saveDraft(draftName, dialog.materialName()) | kdl::transform([&]() {
           if (folder != folderOf(draftName))
           {
             // The next new texture probably belongs there, too
             setChosenFolder(
               map, folder == originalFolder ? std::nullopt : std::optional{folder});
           }
         })
         | kdl::transform_error([&](const auto& e) {
             QMessageBox::critical(
               m_widget,
               "",
               tr("The texture could not be saved.\n%1")
                 .arg(QString::fromStdString(e.msg)));
           })
         | kdl::is_success();
}

Result<void> TextureFileActions::saveDraft(
  const std::string& draftName, const std::string& materialName)
{
  return m_paintSession.saveDraft(draftName, materialName) | kdl::transform([&]() {
           m_draftOrigins.erase(kdl::str_to_lower(draftName));
           replaceEverywhere(draftName, materialName);
           m_document.logger().info() << "Saved texture " << materialName;
         });
}

void TextureFileActions::discardDraft(const std::string& draftName)
{
  restoreFaces(draftName);

  // Other drafts can be copies of this one
  const auto key = kdl::str_to_lower(draftName);
  const auto discarded = m_draftOrigins.contains(key)
                           ? m_draftOrigins.at(key)
                           : DraftOrigin{mdl::BrushFace::NoMaterialName};
  m_draftOrigins.erase(key);
  for (auto& [name, origin] : m_draftOrigins)
  {
    if (kdl::ci::str_is_equal(origin.materialName, draftName))
    {
      origin.materialName = discarded.materialName;
      origin.offset = origin.offset + discarded.offset;
      origin.faces.insert(
        origin.faces.end(), discarded.faces.begin(), discarded.faces.end());
    }
    for (auto& face : origin.faces)
    {
      if (kdl::ci::str_is_equal(face.materialName, draftName))
      {
        face.materialName = discarded.materialName;
      }
    }
  }

  auto& map = m_document.map();
  if (kdl::ci::str_is_equal(map.currentMaterialName(), draftName))
  {
    map.setCurrentMaterialName(discarded.materialName);
  }
  m_paintSession.discardDraft(draftName);
}

void TextureFileActions::discardAllDrafts()
{
  for (const auto& draftName : m_paintSession.drafts())
  {
    discardDraft(draftName);
  }
}

std::vector<std::string> TextureFileActions::usedDrafts() const
{
  auto result = m_paintSession.drafts();
  std::erase_if(result, [&](const auto& name) {
    return mdl::facesWithMaterial(m_document.map(), name).empty();
  });
  return result;
}

Result<void> TextureFileActions::checkOwnFile(const std::string& materialName) const
{
  return m_paintSession.ownTexturePath(materialName) | kdl::transform([](const auto&) {});
}

void TextureFileActions::rename(const std::string& materialName)
{
  auto dialog = TextureNameDialog{
    m_document,
    tr("Rename Texture"),
    tr("Rename"),
    materialName,
    {},
    [&](const auto& name) {
      return name == materialName ? Result<void>{kdl::void_success}
                                  : m_paintSession.checkNewName(materialName, name);
    },
    m_widget};
  if (dialog.exec() == QDialog::Accepted && dialog.materialName() != materialName)
  {
    rename(materialName, dialog.materialName())
      | kdl::transform_error([&](const auto& e) {
          QMessageBox::critical(
            m_widget,
            "",
            tr("The texture could not be renamed.\n%1")
              .arg(QString::fromStdString(e.msg)));
        });
  }
}

Result<void> TextureFileActions::rename(
  const std::string& materialName, const std::string& newMaterialName)
{
  return m_paintSession.rename(materialName, newMaterialName) | kdl::transform([&]() {
           replaceEverywhere(materialName, newMaterialName);
           m_document.logger().info()
             << fmt::format("Renamed texture {} to {}", materialName, newMaterialName);
         });
}

void TextureFileActions::remove(const std::string& materialName)
{
  const auto faceCount = mdl::facesWithMaterial(m_document.map(), materialName).size();

  auto messageBox = QMessageBox{m_widget};
  messageBox.setObjectName("TextureFileActions_Delete");
  messageBox.setIcon(QMessageBox::Warning);
  messageBox.setTextFormat(Qt::PlainText);
  messageBox.setText(
    faceCount == 0 ? tr("Do you really want to delete %1? No face in this map uses it.")
                       .arg(QString::fromStdString(materialName))
    : faceCount == 1 ? tr("%1 is used on 1 face. Do you really want to delete it?")
                         .arg(QString::fromStdString(materialName))
                     : tr("%1 is used on %2 faces. Do you really want to delete it?")
                         .arg(QString::fromStdString(materialName))
                         .arg(faceCount));
  messageBox.setInformativeText(
    (faceCount > 0 ? tr("These faces will have no texture anymore. ") : QString{})
    + tr("Other maps are not checked. The file goes to the trash.")
    + (m_paintSession.isModified(materialName) ? tr(" Your unsaved strokes will be lost.") : QString{}));
  auto* deleteButton = messageBox.addButton(tr("Delete"), QMessageBox::DestructiveRole);
  auto* cancelButton = messageBox.addButton(QMessageBox::Cancel);
  messageBox.setDefaultButton(cancelButton);
  messageBox.exec();

  if (messageBox.clickedButton() == deleteButton)
  {
    remove(materialName, [](const auto& path) -> Result<void> {
      auto file = QFile{pathAsQString(path)};
      if (!file.moveToTrash())
      {
        return Error{fmt::format(
          "{} could not be moved to the trash: {}",
          path.filename().string(),
          file.errorString().toStdString())};
      }
      return kdl::void_success;
    }) | kdl::transform_error([&](const auto& e) {
      QMessageBox::critical(
        m_widget,
        "",
        tr("The texture could not be deleted.\n%1").arg(QString::fromStdString(e.msg)));
    });
  }
}

Result<void> TextureFileActions::remove(
  const std::string& materialName,
  const std::function<Result<void>(const std::filesystem::path&)>& deleteFile)
{
  return m_paintSession.remove(materialName, deleteFile) | kdl::transform([&]() {
           replaceEverywhere(materialName, mdl::BrushFace::NoMaterialName);
           materialWasRenamed(materialName, mdl::BrushFace::NoMaterialName);
           m_document.logger().info() << "Deleted texture " << materialName;
         });
}

void TextureFileActions::reveal(const std::string& materialName) const
{
  m_document.map().assetManager().textureFilePath(materialName)
    | kdl::transform([](const auto& path) { revealFile(path); })
    | kdl::transform_error([&](const auto& e) { m_document.logger().error() << e.msg; });
}

void TextureFileActions::addToMenu(QMenu& menu, const std::string& materialName)
{
  const auto addAction = [&](const QString& text, const QString& name, auto function) {
    // The caller can be gone by then, but not the menu or this object
    auto* action = menu.addAction(text, &menu, std::move(function));
    action->setObjectName(name);
    return action;
  };

  if (m_paintSession.isDraft(materialName))
  {
    addAction(tr("Save Texture..."), "TextureFileActions_Save", [this, materialName]() {
      saveDraft(materialName);
    });
    addAction(
      tr("Discard Texture"), "TextureFileActions_Discard", [this, materialName]() {
        discardDraft(materialName);
      });
    return;
  }

  const auto hasOwnFile = checkOwnFile(materialName).is_success();
  addAction(tr("Rename..."), "TextureFileActions_Rename", [this, materialName]() {
    rename(materialName);
  })->setEnabled(hasOwnFile);
  addAction(tr("Delete..."), "TextureFileActions_Delete", [this, materialName]() {
    remove(materialName);
  })->setEnabled(hasOwnFile);
  addAction(
    revealFileLabel(),
    "TextureFileActions_Reveal",
    [this, materialName]() { reveal(materialName); })
    ->setEnabled(
      m_document.map().assetManager().textureFilePath(materialName).is_success());
}

std::string TextureFileActions::targetFolder(const std::string& otherMaterialName) const
{
  // Textures that belong together are usually in the same folder
  const auto folder = chosenFolder(m_document.map());
  return folder ? *folder : folderOf(otherMaterialName);
}

bool TextureFileActions::materialExists(const std::string& materialName) const
{
  return m_document.map().assetManager().materialManager().material(materialName)
         != nullptr;
}

/** Changes all faces, and the material that new objects get. */
void TextureFileActions::replaceEverywhere(
  const std::string& materialName, const std::string& newMaterialName)
{
  if (materialName == newMaterialName)
  {
    return;
  }

  auto& map = m_document.map();
  const auto wasCurrent = kdl::ci::str_is_equal(map.currentMaterialName(), materialName);
  if (newMaterialName != mdl::BrushFace::NoMaterialName)
  {
    enableMaterialCollection(map, newMaterialName);
  }
  if (!mdl::replaceMaterial(
        map, mdl::facesWithMaterial(map, materialName), newMaterialName))
  {
    m_document.logger().error() << fmt::format(
      "The faces with texture {} could not be changed to {}",
      materialName,
      newMaterialName);
  }
  if (wasCurrent)
  {
    map.setCurrentMaterialName(newMaterialName);
  }
}

/** Gives all faces with a draft back what they had before. This is one undo step. */
void TextureFileActions::restoreFaces(const std::string& draftName)
{
  auto& map = m_document.map();
  const auto faces = mdl::facesWithMaterial(map, draftName);
  if (faces.empty())
  {
    return;
  }

  const auto it = m_draftOrigins.find(kdl::str_to_lower(draftName));
  const auto origin =
    it != m_draftOrigins.end() ? it->second : DraftOrigin{mdl::BrushFace::NoMaterialName};

  auto updates =
    std::vector<std::pair<mdl::BrushFaceHandle, mdl::UpdateBrushFaceAttributes>>{};
  for (const auto& face : faces)
  {
    const auto faceIt = std::ranges::find_if(origin.faces, [&](const auto& f) {
      return f.faceIndex == face.faceIndex() && f.linkId == face.node().linkId();
    });

    auto update = mdl::UpdateBrushFaceAttributes{};
    if (faceIt != origin.faces.end())
    {
      update.materialName = faceIt->materialName;
    }
    else
    {
      update.materialName = origin.materialName;
      update.xOffset = mdl::AddValue{origin.offset.x()};
      update.yOffset = mdl::AddValue{origin.offset.y()};
    }
    updates.emplace_back(face, std::move(update));
  }

  if (!mdl::updateBrushFaces(map, "Discard Texture", std::move(updates)))
  {
    m_document.logger().error()
      << "The faces with texture " << draftName << " could not be restored";
  }
}

void TextureFileActions::materialWasRenamed(
  const std::string& materialName, const std::string& newMaterialName)
{
  for (auto& [name, origin] : m_draftOrigins)
  {
    if (kdl::ci::str_is_equal(origin.materialName, materialName))
    {
      origin.materialName = newMaterialName;
    }
    for (auto& face : origin.faces)
    {
      if (kdl::ci::str_is_equal(face.materialName, materialName))
      {
        face.materialName = newMaterialName;
      }
    }
  }
}

} // namespace tb::ui
