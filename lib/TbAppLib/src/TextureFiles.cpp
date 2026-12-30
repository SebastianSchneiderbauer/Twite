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

#include "ui/TextureFiles.h"

#include "fs/DiskIO.h"
#include "fs/File.h"
#include "fs/PathInfo.h"
#include "fs/Reader.h"
#include "mdl/SaveTexture.h"
#include "ui/GodotMaterial.h"
#include "ui/OpenRaster.h"

#include "kd/filesystem_utils.h"
#include "kd/path_utils.h"
#include "kd/result.h"
#include "kd/string_utils.h"

#include <fmt/format.h>
#include <fmt/std.h>

#include <optional>
#include <ranges>
#include <string>
#include <utility>

namespace tb::ui
{
namespace
{

bool fileExists(const std::filesystem::path& path)
{
  return fs::Disk::pathInfo(path) == fs::PathInfo::File;
}

/** Where all files of a texture are, whether they exist or not. */
struct Paths
{
  std::filesystem::path texture;
  std::filesystem::path layers;
  std::filesystem::path material;
  std::optional<std::filesystem::path> strip;

  Paths(
    const std::filesystem::path& texturePath, const std::filesystem::path& textureFolder)
    : texture{texturePath}
    , layers{layerSourcePath(texturePath, textureFolder)}
    , material{kdl::path_replace_extension(texturePath, ".tres")}
  {
    if (const auto animation = animationPaths(texturePath, textureFolder))
    {
      strip = animation->strip;
    }
  }
};

std::filesystem::path importSettings(const std::filesystem::path& path)
{
  return kdl::path_add_extension(path, ".import");
}

std::optional<std::string> readFile(const std::filesystem::path& path)
{
  return fs::Disk::openFile(path) | kdl::transform([](const auto& file) {
           return std::optional{std::string{file->reader().buffer().stringView()}};
         })
         | kdl::value_or(std::optional<std::string>{});
}

/** Without a backup, because only paths change. */
Result<void> replaceInFile(
  const std::filesystem::path& path,
  const std::vector<std::pair<std::string, std::string>>& replacements)
{
  const auto contents = readFile(path);
  if (!contents)
  {
    return Error{fmt::format("Could not read {}", path)};
  }

  auto newContents = *contents;
  for (const auto& [from, to] : replacements)
  {
    newContents = kdl::str_replace_every(newContents, from, to);
  }
  if (newContents == *contents)
  {
    return kdl::void_success;
  }
  return kdl::with_ostream(
    path, std::ios::out | std::ios::binary, [&](auto& stream) -> Result<void> {
      stream << newContents;
      stream.flush();
      if (!stream)
      {
        return Error{fmt::format("Could not write {}", path)};
      }
      return kdl::void_success;
    });
}

/** Changes the paths in the Godot files of a texture. */
Result<void> replaceGodotPaths(const Paths& files, const Paths& from, const Paths& to)
{
  const auto project = findGodotProject(files.texture);
  if (!project)
  {
    return kdl::void_success;
  }

  // With the quotes, so that no longer path is changed
  const auto quoted = [&](const auto& path) {
    return "\"" + godotResourcePath(*project, path) + "\"";
  };
  auto replacements = std::vector<std::pair<std::string, std::string>>{
    {quoted(from.texture), quoted(to.texture)}};
  if (from.strip && to.strip)
  {
    replacements.emplace_back(quoted(*from.strip), quoted(*to.strip));
  }

  auto paths = std::vector{files.material, importSettings(files.texture)};
  if (files.strip)
  {
    paths.push_back(importSettings(*files.strip));
  }
  for (const auto& path : paths)
  {
    if (fileExists(path))
    {
      if (auto result = replaceInFile(path, replacements); result.is_error())
      {
        return result;
      }
    }
  }
  return kdl::void_success;
}

Result<void> moveFile(const std::filesystem::path& from, const std::filesystem::path& to)
{
  if (fs::Disk::pathInfo(to) != fs::PathInfo::Unknown)
  {
    return Error{fmt::format("The file {} exists already.", to)};
  }
  return fs::Disk::createDirectory(to.parent_path())
         | kdl::and_then([&](auto) { return fs::Disk::moveFile(from, to); });
}

} // namespace

std::vector<std::filesystem::path> textureFiles(
  const std::filesystem::path& texturePath, const std::filesystem::path& textureFolder)
{
  const auto paths = Paths{texturePath, textureFolder};
  auto candidates = std::vector{
    paths.texture,
    importSettings(paths.texture),
    mdl::textureBackupPath(paths.texture),
    paths.layers};

  const auto material = readFile(paths.material);
  if (material && readGodotMaterial(*material) && paths.strip)
  {
    candidates.push_back(paths.material);
    candidates.push_back(*paths.strip);
    candidates.push_back(importSettings(*paths.strip));
  }

  auto result = std::vector<std::filesystem::path>{};
  for (auto& path : candidates)
  {
    if (fileExists(path))
    {
      result.push_back(std::move(path));
    }
  }
  return result;
}

Result<void> moveTextureFiles(
  const std::filesystem::path& texturePath,
  const std::filesystem::path& newTexturePath,
  const std::filesystem::path& textureFolder)
{
  const auto from = Paths{texturePath, textureFolder};
  const auto to = Paths{newTexturePath, textureFolder};

  auto candidates = std::vector{
    std::pair{from.texture, to.texture},
    std::pair{importSettings(from.texture), importSettings(to.texture)},
    std::pair{mdl::textureBackupPath(from.texture), mdl::textureBackupPath(to.texture)},
    std::pair{from.layers, to.layers},
    std::pair{from.material, to.material},
  };
  if (from.strip && to.strip)
  {
    candidates.emplace_back(*from.strip, *to.strip);
    candidates.emplace_back(importSettings(*from.strip), importSettings(*to.strip));
  }

  auto moved = std::vector<std::pair<std::filesystem::path, std::filesystem::path>>{};
  auto result = Result<void>{kdl::void_success};
  for (const auto& [source, target] : candidates)
  {
    if (fileExists(source))
    {
      result = moveFile(source, target);
      if (result.is_error())
      {
        break;
      }
      moved.emplace_back(source, target);
    }
  }

  if (result.is_success())
  {
    result = replaceGodotPaths(to, from, to);
  }
  if (result.is_error())
  {
    // The first error says what is wrong, so others are ignored from here on
    replaceGodotPaths(to, to, from) | kdl::transform_error([](const auto&) {});
    for (const auto& [source, target] : moved | std::views::reverse)
    {
      fs::Disk::moveFile(target, source) | kdl::transform_error([](const auto&) {});
    }
  }
  return result;
}

} // namespace tb::ui
