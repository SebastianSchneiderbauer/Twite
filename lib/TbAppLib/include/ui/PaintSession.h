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

#include "base/Notifier.h"
#include "base/NotifierConnection.h"
#include "base/Result.h"
#include "fs/FileStamp.h"
#include "gl/ResourceId.h"
#include "paint/PaintDocument.h"
#include "paint/PaintRect.h"
#include "ui/PaintTexture.h"

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace tb::gl
{
class Texture;
}

namespace tb::ui
{
class MapDocument;

/**
 * Holds the paint documents of the textures that are being painted on, and keeps the
 * textures in the map views up to date.
 *
 * Paint documents belong to the name of a material, not to its texture, because
 * reloading the assets can replace the texture. When that happens, unsaved changes are
 * applied to the new texture. Paint documents without changes are loaded again instead,
 * unless the texture file still has the same pixels, so that saving keeps the undo
 * history.
 *
 * A paint document that is more than one plain layer is also saved as an OpenRaster file,
 * see layerSourcePath. When it's opened again, its layers come from that file, unless
 * they don't look like the texture. The texture is what the game shows, so it wins then.
 *
 * A new texture is a draft at first: it can be used in the map, but it doesn't belong to
 * the game until it's saved. All that exists of it is its paint document, and a file in a
 * temporary folder that stands in for the texture.
 */
class PaintSession
{
public:
  /**
   * Notifies after a paint document was edited or loaded again. The rectangle must be
   * flattened again; it's empty if the edit didn't change how the document looks. The
   * size of a document can change, too.
   */
  Notifier<const paint::PaintDocument&, const paint::PaintRect&>
    paintDocumentDidChangeNotifier;

  /** Notifies about the old and the new name before the assets are reloaded. */
  Notifier<const std::string&, const std::string&> materialWasRenamedNotifier;

  /** Notifies when a texture is gone, but before its paint document is. */
  Notifier<const std::string&> materialWillBeRemovedNotifier;

private:
  /** The state of the files that only an animated texture has. */
  struct AnimationStamps
  {
    std::optional<fs::DiskFileStamp> material;
    std::optional<fs::DiskFileStamp> strip;
  };

  struct AnimationFiles
  {
    std::filesystem::path project;
    std::filesystem::path material;
    std::filesystem::path folder;
    std::filesystem::path strip;

    // Of the existing material, if any
    std::string materialUid;
  };

  struct Entry
  {
    paint::PaintDocument document;

    // The texture that shows the pixels of the document, if any
    std::optional<gl::ResourceId> textureResourceId;

    // The state of the texture file when it was loaded or saved, if it's a file on the
    // disk
    std::optional<fs::DiskFileStamp> fileStamp;

    // The state of the layer file whose layers the document has, if any
    std::optional<fs::DiskFileStamp> layerFileStamp;

    // Exists if the texture was animated when it was loaded or saved
    std::optional<AnimationStamps> animationStamps;

    // What the map views show
    ShownFrame shownFrame;

    bool isDraft = false;
  };

  struct LoadedDocument
  {
    paint::PaintDocument document;
    std::optional<fs::DiskFileStamp> fileStamp;
    std::optional<fs::DiskFileStamp> layerFileStamp;
    std::optional<AnimationStamps> animationStamps;
  };

  MapDocument& m_document;

  // The keys are lower case. The entries keep their address.
  std::unordered_map<std::string, std::unique_ptr<Entry>> m_entries;

  // The textures whose new size the graphics card doesn't know yet
  std::vector<gl::ResourceId> m_resizedTextures;

  // Empty as long as there wasn't any draft
  std::filesystem::path m_draftFolderPath;

  NotifierConnection m_notifierConnection;

public:
  /** The map document must outlive this session. */
  explicit PaintSession(MapDocument& document);

  /** Drafts are lost. */
  ~PaintSession();

  /**
   * Returns the paint document for the material with the given name. Creates it from the
   * material's texture file if it doesn't exist yet. The pointer remains valid until
   * the paint document is closed.
   */
  Result<const paint::PaintDocument*> open(const std::string& materialName);

  /**
   * Forgets the paint document for the given material, unless it has an undo history that
   * would be lost, or is a draft.
   */
  void close(const std::string& materialName);

  /** Returns null if there is no paint document for the given material. */
  const paint::PaintDocument* document(const std::string& materialName) const;

  /** Whether the paint document of the given material has unsaved changes. A draft always
   * has. */
  bool isModified(const std::string& materialName) const;

  /**
   * Changes the paint document of the given material and updates its texture. The
   * function returns the rectangle that must be updated, like the functions of
   * PaintDocument do. The paint document must have been opened.
   */
  paint::PaintRect edit(
    const std::string& materialName,
    const std::function<paint::PaintRect(paint::PaintDocument&)>& edit);

  /**
   * Chooses what the map views show of an animated texture. This is the first frame until
   * something else is chosen. The paint document must have been opened.
   */
  void show(const std::string& materialName, const ShownFrame& shownFrame);

  /** The names of all materials whose paint documents have unsaved changes, sorted. */
  std::vector<std::string> modifiedMaterials() const;

  /** Returns an error that says why if the texture of the given material can't be saved.
   */
  Result<void> checkSavable(const std::string& materialName) const;

  /**
   * Returns an error that says why if the texture of the given material can't be
   * animated. Godot must be able to find its files, and there must not be a material that
   * was made by someone else.
   */
  Result<void> checkAnimatable(const std::string& materialName) const;

  /**
   * Whether the texture file or another file of the given material was changed by
   * someone else since it was loaded or saved. Saving would discard these changes.
   */
  bool fileWasChanged(const std::string& materialName) const;

  /**
   * Writes the paint document of the given material to its texture file, and to its layer
   * file if necessary, see mdl::saveFile. The paint document must have been opened, and
   * there must not be an active stroke. It must not be a draft.
   *
   * An animated texture also gets a Godot material and an image with all frames. They are
   * deleted once the texture isn't animated anymore.
   */
  Result<void> save(const std::string& materialName);

  /**
   * Creates a draft that shows a copy of the paint document of the given material, and
   * reloads the assets. The new name must be possible for a texture of the game, see
   * mdl::AssetManager::newTextureFilePath.
   *
   * Unsaved changes move to the draft together with the undo history, and the given
   * material returns to what is in its texture file, unless it's a draft too. The paint
   * document must have been opened, and there must not be an active stroke.
   */
  Result<void> fork(const std::string& materialName, const std::string& draftName);

  /**
   * Creates a blank draft and reloads the assets, see the function above for the name.
   * The size must be positive.
   *
   * The texture is grey and opaque, so that it can be seen on a wall, and black and white
   * strokes can be seen on it.
   */
  Result<void> create(const std::string& draftName, int width, int height);

  /** Like the other function, but the new texture shows the given image. */
  Result<void> create(const std::string& draftName, paint::PaintImage image);

  /** Like the other functions, but the draft gets the given document. */
  Result<void> create(const std::string& draftName, paint::PaintDocument document);

  bool isDraft(const std::string& materialName) const;

  /** The names of all drafts, sorted. */
  std::vector<std::string> drafts() const;

  /** Returns an error that says why if a draft can't be saved under the given name. */
  Result<void> checkDraftName(
    const std::string& draftName, const std::string& materialName) const;

  /**
   * Saves a draft as a texture of the game, maybe under another name, and reloads the
   * assets. It keeps its undo history. There must not be an active stroke.
   */
  Result<void> saveDraft(const std::string& draftName, const std::string& materialName);

  /** Forgets a draft and reloads the assets. */
  void discardDraft(const std::string& draftName);

  /**
   * Returns the texture file of the given material if it can be renamed and deleted, and
   * an error that says why not otherwise.
   */
  Result<std::filesystem::path> ownTexturePath(const std::string& materialName) const;

  /** Returns an error that says why if a texture can't be renamed like this. */
  Result<void> checkNewName(
    const std::string& materialName, const std::string& newMaterialName) const;

  /**
   * Renames the texture file of the given material, and everything that belongs to it,
   * and reloads the assets. Unsaved changes and the undo history are kept. The material
   * can be a draft, but not one with an active stroke.
   */
  Result<void> rename(
    const std::string& materialName, const std::string& newMaterialName);

  /**
   * Deletes the texture file of the given material, and everything that belongs to it,
   * and reloads the assets. The function deletes a single file. Fails if the texture
   * itself could not be deleted.
   */
  Result<void> remove(
    const std::string& materialName,
    const std::function<Result<void>(const std::filesystem::path&)>& deleteFile);

private:
  std::filesystem::path layerFilePath(const std::filesystem::path& texturePath) const;
  Result<AnimationFiles> animationFiles(const std::filesystem::path& texturePath) const;

  Result<void> saveFiles(
    const std::filesystem::path& texturePath,
    const paint::PaintDocument& document,
    bool saveLayers) const;
  Result<void> saveFiles(
    const std::filesystem::path& texturePath,
    const paint::PaintDocument& document,
    bool saveLayers,
    const std::optional<AnimationFiles>& animation) const;
  Result<void> saveStrip(
    const AnimationFiles& files, const paint::PaintDocument& document) const;
  Result<void> saveMaterial(
    const AnimationFiles& files, const paint::PaintDocument& document) const;
  Result<void> deleteAnimation(const std::string& materialName) const;
  Result<void> mountDraftFolder();
  void deleteDraftFile(const std::string& draftName) const;
  Result<std::filesystem::path> renamedTexturePath(
    const std::string& materialName, const std::string& newMaterialName) const;
  void renameEntry(const std::string& materialName, const std::string& newMaterialName);
  void removeEntry(const std::string& materialName);
  void updateStamps(const std::string& materialName, Entry& entry);

  Result<LoadedDocument> loadPaintDocument(const std::string& materialName) const;

  /** Returns nothing if the texture isn't animated by us. */
  std::optional<paint::AnimationSettings> loadAnimationSettings(
    const std::string& materialName) const;

  /** The given image is the first frame, and the only one if the others can't be read. */
  std::vector<paint::PaintImage> loadFrames(
    const std::string& materialName, paint::PaintImage image) const;

  /** Returns nothing if there is no layer file or if it doesn't match the texture. */
  std::optional<paint::PaintDocument> loadLayers(
    const std::string& materialName,
    const std::filesystem::path& path,
    const paint::PaintDocument& textureDocument) const;

  std::optional<fs::DiskFileStamp> fileStamp(const std::string& materialName) const;
  std::optional<fs::DiskFileStamp> layerFileStamp(const std::string& materialName) const;
  AnimationStamps animationStamps(const std::string& materialName) const;

  void updateTexture(
    const std::string& materialName, Entry& entry, const paint::PaintRect& rect);
  void updateReplacedTextures();
  void texturesWereUploaded(const std::vector<gl::ResourceId>& resourceIds);
};

} // namespace tb::ui
