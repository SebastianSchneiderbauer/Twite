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

#include "mdl/AssetManager.h"

#include "base/Logger.h"
#include "base/SimpleParserStatus.h"
#include "fs/DiskIO.h"
#include "fs/FileSystemMetadata.h"
#include "fs/PathInfo.h"
#include "gl/CreateResource.h"
#include "gl/Material.h"
#include "gl/ResourceManager.h"
#include "gl/Texture.h"
#include "gl/TextureResource.h"
#include "mdl/AssetSources.h"
#include "mdl/EntityDefinitionManager.h"
#include "mdl/EntityDefinitionUtils.h"
#include "mdl/EntityModelDataResource.h"
#include "mdl/EntityModelManager.h"
#include "mdl/EnvironmentConfig.h"
#include "mdl/GameFileSystem.h"
#include "mdl/GameInfo.h"
#include "mdl/LoadEntityDefinitions.h"
#include "mdl/LoadMaterialCollections.h"
#include "mdl/MaterialManager.h"
#include "mdl/MaterialUtils.h"

#include "kd/contracts.h"
#include "kd/path_utils.h"
#include "kd/result.h"
#include "kd/string_compare.h"

#include <fmt/format.h>
#include <fmt/std.h>

#include <algorithm>
#include <optional>
#include <ranges>
#include <string_view>

namespace tb::mdl
{
namespace
{

template <typename Resource>
auto makeCreateResource(gl::ResourceManager& resourceManager)
{
  return [&](auto resourceLoader) {
    auto resource = std::make_shared<Resource>(std::move(resourceLoader));
    resourceManager.addResource(resource);
    return resource;
  };
}

/**
 * Remembers the first error. Loading a material logs an error and continues with a
 * default texture if the actual texture cannot be loaded, which can log more errors.
 */
class FirstErrorLogger : public Logger
{
private:
  std::optional<std::string> m_error;

public:
  const std::optional<std::string>& firstError() const { return m_error; }

private:
  void doLog(const LogLevel level, const std::string_view message) override
  {
    if (level == LogLevel::Error && !m_error)
    {
      m_error = std::string{message};
    }
  }
};

bool isDefaultAsset(
  const std::filesystem::path& path,
  const EnvironmentConfig& environmentConfig,
  const GameConfig& gameConfig)
{
  const auto isInAssetsOf = [&](const auto& folderPath) {
    return kdl::path_has_prefix(path, folderPath / "assets");
  };

  return std::ranges::any_of(environmentConfig.defaultAssetFolderPaths, isInAssetsOf)
         || (!gameConfig.path.empty() && isInAssetsOf(gameConfig.path.parent_path()));
}

bool isValidMaterialName(const std::string& materialName)
{
  // Map files and compilers separate names by spaces, and some characters cannot be used
  // in file names on all systems
  const auto isInvalid = [](const unsigned char c) {
    return c <= ' ' || c == 127
           || std::string_view{"\"\\:*?<>|"}.find(char(c)) != std::string_view::npos;
  };
  if (std::ranges::any_of(materialName, isInvalid))
  {
    return false;
  }

  // This also makes sure that the file ends up in the textures folder
  return std::ranges::all_of(materialName | std::views::split('/'), [](const auto& part) {
    const auto str = std::string{part.begin(), part.end()};
    return !str.empty() && str.front() != '.' && str.back() != '.';
  });
}

/** Returns the preferred extension that keeps all pixels and that the game can load. */
std::optional<std::string> newTextureExtension(const MaterialConfig& materialConfig)
{
  for (const auto* extension : {".png", ".tga"})
  {
    if (std::ranges::any_of(materialConfig.extensions, [&](const auto& candidate) {
          return kdl::path_to_lower(candidate) == extension;
        }))
    {
      return extension;
    }
  }
  return std::nullopt;
}

auto findEntityDefinitionFile(
  const GameConfig& gameConfig,
  const EntityDefinitionFileSpec& spec,
  const std::vector<std::filesystem::path>& searchPaths)
{
  if (spec.type == EntityDefinitionFileSpec::Type::Builtin)
  {
    return gameConfig.findConfigFile(spec.path);
  }

  if (spec.path.is_absolute())
  {
    return spec.path;
  }

  return fs::Disk::resolvePath(searchPaths, spec.path);
}

} // namespace

AssetManager::AssetManager(
  const EnvironmentConfig& environmentConfig,
  const GameInfo& gameInfo,
  kdl::task_manager& taskManager,
  gl::ResourceManager& resourceManager,
  Logger& logger)
  : m_environmentConfig{environmentConfig}
  , m_gameInfo{gameInfo}
  , m_taskManager{taskManager}
  , m_resourceManager{resourceManager}
  , m_logger{logger}
  , m_gameFileSystem{std::make_unique<GameFileSystem>()}
  , m_entityDefinitionManager{std::make_unique<EntityDefinitionManager>()}
  , m_entityModelManager{std::make_unique<EntityModelManager>(
      makeCreateResource<EntityModelDataResource>(m_resourceManager), logger)}
  , m_materialManager{std::make_unique<MaterialManager>(
      makeCreateResource<gl::TextureResource>(m_resourceManager), logger)}
{
}

AssetManager::~AssetManager() = default;

void AssetManager::reload(const AssetConfig& config)
{
  if (m_assetSources)
  {
    m_resourceManager.waitForLoading();
  }

  const auto& gameConfig = m_gameInfo.gameConfig;
  m_newAssetFolderPath =
    config.gamePath.empty()
      ? std::filesystem::path{}
      : fs::Disk::fixPath(
          config.gamePath
          / (config.searchPaths.empty() ? gameConfig.fileSystemConfig.searchPath : config.searchPaths.back()));

  m_gameFileSystem->initialize(
    m_environmentConfig,
    gameConfig,
    config.gamePath,
    config.searchPaths,
    config.wadSearchPaths,
    config.wadPaths,
    m_logger);
  if (!m_draftFolderPath.empty())
  {
    m_gameFileSystem->addFolder(m_draftFolderPath, m_logger);
  }

  m_assetSources = std::make_shared<const GameAssetSources>(loadAssetSources(
    *m_gameFileSystem, gameConfig.materialConfig, m_taskManager, m_logger));

  loadEntityDefinitions(config);
  m_entityModelManager->reload(m_assetSources);
  m_materialManager->reload(m_assetSources);
}

EntityDefinitionManager& AssetManager::entityDefinitionManager()
{
  return *m_entityDefinitionManager;
}

const EntityDefinitionManager& AssetManager::entityDefinitionManager() const
{
  return *m_entityDefinitionManager;
}

EntityModelManager& AssetManager::entityModelManager()
{
  return *m_entityModelManager;
}

const EntityModelManager& AssetManager::entityModelManager() const
{
  return *m_entityModelManager;
}

MaterialManager& AssetManager::materialManager()
{
  return *m_materialManager;
}

const MaterialManager& AssetManager::materialManager() const
{
  return *m_materialManager;
}

Result<gl::Texture> AssetManager::loadTexture(const std::string& materialName) const
{
  const auto* existingMaterial = materialManager().material(materialName);
  if (!m_assetSources || !existingMaterial)
  {
    return Error{fmt::format("Material '{}' not found", materialName)};
  }

  auto logger = FirstErrorLogger{};
  return loadMaterial(
           *m_assetSources,
           existingMaterial->relativePath(),
           createTextureResourceSync(*m_assetSources),
           logger)
         | kdl::and_then([&](auto material) -> Result<gl::Texture> {
             if (const auto& error = logger.firstError())
             {
               return Error{*error};
             }
             if (auto* texture = material.texture())
             {
               return std::move(*texture);
             }
             return Error{fmt::format("Could not load texture '{}'", materialName)};
           });
}

Result<std::filesystem::path> AssetManager::textureFilePath(
  const std::string& materialName) const
{
  const auto* existingMaterial = materialManager().material(materialName);
  if (!m_assetSources || !existingMaterial)
  {
    return Error{fmt::format("Material '{}' not found", materialName)};
  }

  // Loading the material tells which file its texture comes from
  auto texturePath = std::filesystem::path{};
  const auto createResource = [&](const auto& key, auto) {
    texturePath = key.path;
    return gl::createResourceSync<gl::Texture>(
      []() { return Result<gl::Texture>{Error{"Not loaded"}}; });
  };

  auto logger = NullLogger{};
  return loadMaterial(
           *m_assetSources, existingMaterial->relativePath(), createResource, logger)
         | kdl::and_then([&](const auto&) -> Result<std::filesystem::path> {
             const auto& fs = *m_gameFileSystem;
             if (
               const auto* imagePath =
                 fs.metadata(texturePath, fs::FileSystemMetadataKeys::ImageFilePath))
             {
               return Error{fmt::format(
                 "Texture '{}' is inside of {}",
                 materialName,
                 std::get<std::filesystem::path>(*imagePath).filename())};
             }

             const auto stamp = fs.fileStamp(texturePath);
             if (!stamp || texturePath == DefaultTexturePath)
             {
               return Error{fmt::format("Texture '{}' has no file", materialName)};
             }

             const auto& path = std::get<fs::DiskFileStamp>(*stamp).path;
             if (isDefaultAsset(path, m_environmentConfig, m_gameInfo.gameConfig))
             {
               return Error{
                 fmt::format("Texture '{}' is a default texture", materialName)};
             }
             return path;
           });
}

Result<std::filesystem::path> AssetManager::newTextureFilePath(
  const std::string& materialName) const
{
  return newTextureFilePath(materialName, false);
}

void AssetManager::setDraftFolderPath(std::filesystem::path path)
{
  m_draftFolderPath = std::move(path);
}

Result<std::filesystem::path> AssetManager::draftFilePath(
  const std::string& materialName) const
{
  contract_pre(!m_draftFolderPath.empty());

  return newTextureFilePath(materialName) | kdl::transform([&](const auto& path) {
           return m_draftFolderPath / m_gameInfo.gameConfig.materialConfig.root
                  / kdl::path_add_extension(
                    std::filesystem::path{materialName}, path.extension().string());
         });
}

Result<std::filesystem::path> AssetManager::draftTargetPath(
  const std::string& draftName, const std::string& materialName) const
{
  return newTextureFilePath(materialName, kdl::ci::str_is_equal(draftName, materialName));
}

Result<std::filesystem::path> AssetManager::newTextureFilePath(
  const std::string& materialName, const bool nameCanExist) const
{
  const auto& gameConfig = m_gameInfo.gameConfig;
  const auto& materialConfig = gameConfig.materialConfig;

  const auto extension = newTextureExtension(materialConfig);
  if (!extension)
  {
    return Error{fmt::format(
      "{} cannot load PNG or TGA files, so new textures cannot be used in its maps.",
      gameConfig.name)};
  }
  if (materialName.empty())
  {
    return Error{"Enter a name for the texture."};
  }
  if (!isValidMaterialName(materialName))
  {
    return Error{
      "The name cannot contain spaces, empty folder names or any of \" \\ : * ? < > |"};
  }

  const auto namePath = std::filesystem::path{materialName};
  if (std::ranges::any_of(materialConfig.excludes, [&](const auto& pattern) {
        return kdl::ci::str_matches_glob(namePath.filename().string(), pattern);
      }))
  {
    return Error{fmt::format("{} hides textures with such a name.", gameConfig.name)};
  }
  if (!nameCanExist && materialManager().material(materialName))
  {
    return Error{fmt::format("There is already a texture named {}.", materialName)};
  }

  return newTextureRootPath()
         | kdl::and_then([&](const auto& rootPath) -> Result<std::filesystem::path> {
             const auto path = rootPath / kdl::path_add_extension(namePath, *extension);
             if (fs::Disk::pathInfo(path) != fs::PathInfo::Unknown)
             {
               return Error{
                 fmt::format("The file {} exists already.", path.filename().string())};
             }
             return path;
           });
}

Result<std::filesystem::path> AssetManager::newTextureRootPath() const
{
  const auto& gameConfig = m_gameInfo.gameConfig;
  if (
    m_newAssetFolderPath.empty()
    || fs::Disk::pathInfo(m_newAssetFolderPath) != fs::PathInfo::Directory)
  {
    return Error{
      fmt::format("Set the game path of {} in the preferences first.", gameConfig.name)};
  }
  return fs::Disk::fixPath(m_newAssetFolderPath / gameConfig.materialConfig.root);
}

Result<std::string> AssetManager::newTextureFolder(
  const std::filesystem::path& folderPath) const
{
  return newTextureRootPath()
         | kdl::and_then([&](const auto& rootPath) -> Result<std::string> {
             // The same folder can have several paths because of links
             auto error = std::error_code{};
             auto folder =
               std::filesystem::weakly_canonical(folderPath, error)
                 .lexically_relative(std::filesystem::weakly_canonical(rootPath, error))
                 .generic_string();
             if (folder.ends_with('/'))
             {
               folder.pop_back();
             }
             if (folder == ".")
             {
               return std::string{};
             }
             if (error || folder.empty() || folder == ".." || folder.starts_with("../"))
             {
               return Error{fmt::format(
                 "Maps only find textures inside of {}. Choose a folder in there.",
                 rootPath.string())};
             }
             if (!isValidMaterialName(folder))
             {
               return Error{fmt::format(
                 "The folder {} cannot be used because maps don't allow spaces or any of "
                 "\" \\ : * ? < > | in texture names.",
                 folder)};
             }
             return folder;
           });
}

void AssetManager::loadEntityDefinitions(const AssetConfig& config)
{
  m_entityDefinitionManager->clear();

  if (const auto& spec = config.entityDefinitionFile)
  {
    const auto& gameConfig = m_gameInfo.gameConfig;

    const auto path =
      findEntityDefinitionFile(gameConfig, *spec, config.entityDefinitionSearchPaths);
    const auto& defaultColor = gameConfig.entityConfig.defaultColor;
    auto status = SimpleParserStatus{m_logger};

    mdl::loadEntityDefinitions(path, defaultColor, status)
      | kdl::transform([&](auto entityDefinitions) {
          m_logger.info() << fmt::format(
            "Loaded entity definition file {}", path.filename());

          addOrSetDefaultEntityLinkProperties(entityDefinitions);
          addOrConvertOriginProperties(entityDefinitions);

          m_entityDefinitionManager->setDefinitions(std::move(entityDefinitions));
        })
      | kdl::transform_error([&](auto e) {
          switch (spec->type)
          {
          case EntityDefinitionFileSpec::Type::Builtin:
            m_logger.error() << "Could not load builtin entity definition file '"
                             << spec->path << "': " << e.msg;
            break;
          case EntityDefinitionFileSpec::Type::External:
            m_logger.error() << "Could not load external entity definition file '"
                             << spec->path << "': " << e.msg;
            break;
          }
        });
  }
}

} // namespace tb::mdl
