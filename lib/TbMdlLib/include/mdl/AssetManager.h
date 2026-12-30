/*
 Copyright (C) 2026 Kristian Duske

 This file is part of TrenchBroom.

 TrenchBroom is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 TrenchBroom is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with TrenchBroom. If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

#include "base/Result.h"
#include "mdl/EntityDefinitionFileSpec.h"

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace kdl
{
class task_manager;
}

namespace tb
{
class Logger;

namespace gl
{
class ResourceManager;
class Texture;
} // namespace gl

namespace mdl
{
class EntityDefinitionManager;
class EntityModelManager;
class GameAssetSources;
class GameFileSystem;
class MaterialManager;

struct EnvironmentConfig;
struct GameInfo;

/**
 * Determines where the assets of a map are loaded from.
 */
struct AssetConfig
{
  std::filesystem::path gamePath;

  // the enabled mods
  std::vector<std::filesystem::path> searchPaths;

  std::vector<std::filesystem::path> wadSearchPaths;
  std::vector<std::filesystem::path> wadPaths;

  std::optional<EntityDefinitionFileSpec> entityDefinitionFile;
  std::vector<std::filesystem::path> entityDefinitionSearchPaths;
};

/**
 * Loads and owns the assets of a map: the game file system and everything that is loaded
 * from it, such as entity definitions, entity models, and materials.
 */
class AssetManager
{
private:
  const EnvironmentConfig& m_environmentConfig;
  const GameInfo& m_gameInfo;
  kdl::task_manager& m_taskManager;
  gl::ResourceManager& m_resourceManager;
  Logger& m_logger;

  std::unique_ptr<GameFileSystem> m_gameFileSystem;

  // The folder that new assets are saved to, or empty if the game path isn't set
  std::filesystem::path m_newAssetFolderPath;

  // Contains textures that don't belong to the game yet, or empty if there are none
  std::filesystem::path m_draftFolderPath;

  std::shared_ptr<const GameAssetSources> m_assetSources;

  std::unique_ptr<EntityDefinitionManager> m_entityDefinitionManager;
  std::unique_ptr<EntityModelManager> m_entityModelManager;
  std::unique_ptr<MaterialManager> m_materialManager;

public:
  AssetManager(
    const EnvironmentConfig& environmentConfig,
    const GameInfo& gameInfo,
    kdl::task_manager& taskManager,
    gl::ResourceManager& resourceManager,
    Logger& logger);
  ~AssetManager();

  /**
   * Loads all assets from the locations given by the given config. This invalidates all
   * pointers to assets that were loaded before.
   *
   * Waits for resources that are still being loaded, since they may read from the game
   * file system.
   */
  void reload(const AssetConfig& config);

  EntityDefinitionManager& entityDefinitionManager();
  const EntityDefinitionManager& entityDefinitionManager() const;

  EntityModelManager& entityModelManager();
  const EntityModelManager& entityModelManager() const;

  MaterialManager& materialManager();
  const MaterialManager& materialManager() const;

  /**
   * Loads the texture of the material with the given name again and returns it without
   * uploading it. Textures don't keep their pixels once they were uploaded, so this is
   * the way to get at them.
   *
   * Unlike the materials themselves, this doesn't fall back to a default texture.
   */
  Result<gl::Texture> loadTexture(const std::string& materialName) const;

  /**
   * Returns the path of the file on the disk that contains the texture of the material
   * with the given name, so that the file can be modified. For a material with a shader,
   * this is the image that is shown in the editor.
   *
   * Fails if the texture is in a package or a wad, or if it's one of the default assets
   * that come with the editor or a game configuration.
   */
  Result<std::filesystem::path> textureFilePath(const std::string& materialName) const;

  /**
   * Returns where to save the texture of a new material with the given name so that the
   * game finds it, that is, in the last enabled mod, or in the game's own folder if there
   * is none. The format is PNG if the game can load that, and TGA otherwise.
   *
   * Fails with a message for the user if there cannot be a new material with that name.
   */
  Result<std::filesystem::path> newTextureFilePath(const std::string& materialName) const;

  /**
   * Sets a folder outside of the game whose textures can be used as well. It has the same
   * structure as the folder of the game, and takes effect when the assets are reloaded.
   */
  void setDraftFolderPath(std::filesystem::path path);

  /**
   * Returns where to save the texture of a new material as a draft. Fails like
   * newTextureFilePath, so that the draft can be saved in the game under the same name.
   */
  Result<std::filesystem::path> draftFilePath(const std::string& materialName) const;

  /**
   * Returns where to save a draft in the game. Unlike newTextureFilePath, this doesn't
   * fail if the draft itself has the given name.
   */
  Result<std::filesystem::path> draftTargetPath(
    const std::string& draftName, const std::string& materialName) const;

  /**
   * Returns the folder that contains all files that newTextureFilePath returns. It might
   * not exist yet. Fails with a message for the user if the game path isn't set.
   */
  Result<std::filesystem::path> newTextureRootPath() const;

  /**
   * Returns the given folder on the disk as the first part of a material name, that is,
   * relative to newTextureRootPath. The result is empty for that folder itself.
   *
   * Fails with a message for the user if new textures cannot be used from the folder.
   */
  Result<std::string> newTextureFolder(const std::filesystem::path& folderPath) const;

private:
  void loadEntityDefinitions(const AssetConfig& config);
  Result<std::filesystem::path> newTextureFilePath(
    const std::string& materialName, bool nameCanExist) const;
};

} // namespace mdl
} // namespace tb
