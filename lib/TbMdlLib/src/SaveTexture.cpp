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

#include "mdl/SaveTexture.h"

#include "fs/DiskIO.h"
#include "fs/PathInfo.h"
#include "img/EncodeImage.h"
#include "img/Image.h"

#include "kd/filesystem_utils.h"
#include "kd/path_utils.h"
#include "kd/result.h"

#include <fmt/format.h>
#include <fmt/std.h>

#include <system_error>

namespace tb::mdl
{
namespace
{

Result<void> checkWritable(const std::filesystem::path& path)
{
  // Replacing a file works even if the file itself is write protected
  auto error = std::error_code{};
  const auto permissions = std::filesystem::status(path, error).permissions();
  if (
    error
    || (permissions & std::filesystem::perms::owner_write)
         == std::filesystem::perms::none)
  {
    return Error{fmt::format("{} is write protected", path)};
  }
  return kdl::void_success;
}

Result<void> createBackup(const std::filesystem::path& path)
{
  const auto backupPath = textureBackupPath(path);
  return fs::Disk::pathInfo(backupPath) == fs::PathInfo::Unknown
           ? fs::Disk::copyFile(path, backupPath)
           : Result<void>{kdl::void_success};
}

Result<void> writeFile(const std::filesystem::path& path, const std::string& contents)
{
  return kdl::with_ostream(
    path, std::ios::out | std::ios::binary, [&](auto& stream) -> Result<void> {
      stream << contents;
      stream.flush();
      if (!stream)
      {
        return Error{fmt::format("Could not write {}", path)};
      }
      return kdl::void_success;
    });
}

} // namespace

std::filesystem::path textureBackupPath(const std::filesystem::path& path)
{
  // Not an image extension, so the backup doesn't show up as another texture
  return kdl::path_add_extension(path, ".bak");
}

Result<void> saveTexture(const std::filesystem::path& path, const img::Image& image)
{
  return img::encodeImage(image, path.extension())
         | kdl::and_then([&](const auto& contents) -> Result<void> {
             // Write through a symbolic link instead of replacing it
             auto error = std::error_code{};
             const auto canonicalPath = std::filesystem::weakly_canonical(path, error);
             const auto targetPath = error ? path : canonicalPath;
             const auto tmpPath = kdl::path_add_extension(targetPath, ".tmp");

             const auto exists = fs::Disk::pathInfo(targetPath) != fs::PathInfo::Unknown;
             return (exists ? checkWritable(targetPath) | kdl::and_then([&]() {
                                return createBackup(targetPath);
                              })
                            : Result<void>{kdl::void_success})
                    | kdl::and_then([&]() { return writeFile(tmpPath, contents); })
                    | kdl::and_then(
                      [&]() { return fs::Disk::moveFile(tmpPath, targetPath); })
                    | kdl::or_else([&](auto e) -> Result<void> {
                        auto ignored = std::error_code{};
                        std::filesystem::remove(tmpPath, ignored);
                        return e;
                      });
           });
}

} // namespace tb::mdl
