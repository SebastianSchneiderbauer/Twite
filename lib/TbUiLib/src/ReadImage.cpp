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

#include "ui/ReadImage.h"

#include <QImage>
#include <QImageReader>
#include <QMimeData>
#include <QStringList>
#include <QUrl>

#include "fs/DiskIO.h"
#include "fs/File.h"
#include "fs/Reader.h"
#include "img/DecodeImage.h"
#include "img/ImageSupport.h"
#include "ui/QPathUtils.h"

#include "kd/contracts.h"
#include "kd/result.h"

#include <algorithm>
#include <cctype>
#include <optional>

namespace tb::ui
{
namespace
{

/** Texture names are lower case by convention, and spaces don't work in map files. */
std::string makeTextureName(const std::filesystem::path& path)
{
  auto result = std::string{};
  for (const auto c : pathAsGenericQString(path.stem()).toLower())
  {
    const auto isUsable = c.unicode() < 128 && (c.isLetterOrNumber() || c == '-');
    if (isUsable)
    {
      result += char(c.unicode());
    }
    else if (!result.empty() && result.back() != '_')
    {
      result += '_';
    }
  }
  while (!result.empty() && result.back() == '_')
  {
    result.pop_back();
  }
  return !result.empty() ? result : "image";
}

paint::PaintImage toPaintImage(const QImage& source)
{
  const auto image = source.convertToFormat(QImage::Format_RGBA8888);
  // The rows are tightly packed because every pixel has four bytes
  return paint::PaintImage{
    image.width(),
    image.height(),
    std::span{image.constBits(), size_t(image.sizeInBytes())}};
}

/** Returns the path if there is exactly one file, and if it has a known extension. */
std::optional<std::filesystem::path> imagePath(const QMimeData& mimeData)
{
  const auto urls = mimeData.urls();
  if (urls.size() == 1 && urls.front().isLocalFile())
  {
    auto path = pathFromQString(urls.front().toLocalFile());
    if (img::isSupportedExtension(path.extension()))
    {
      return path;
    }
  }
  return std::nullopt;
}

} // namespace

QString imageFileFilter()
{
  auto patterns = QStringList{};
  for (const auto& extension : img::supportedExtensions())
  {
    patterns << "*" + pathAsQString(extension);
  }
  return QObject::tr("Images (%1);;All files (*)").arg(patterns.join(' '));
}

Result<NamedImage> readImage(const std::filesystem::path& path)
{
  // Qt respects the orientation of photos, but it doesn't know all formats
  auto reader = QImageReader{pathAsQString(path)};
  reader.setAutoTransform(true);
  reader.setDecideFormatFromContent(true);
  if (const auto image = reader.read(); !image.isNull())
  {
    return NamedImage{makeTextureName(path), toPaintImage(image)};
  }

  return fs::Disk::openFile(path) | kdl::and_then([](const auto& file) {
           auto fileReader = file->reader().buffer();
           return img::decodeImage(
             reinterpret_cast<const unsigned char*>(fileReader.begin()),
             fileReader.size());
         })
         | kdl::transform([&](const auto& image) {
             return NamedImage{
               makeTextureName(path),
               paint::PaintImage{int(image.width), int(image.height), image.pixels}};
           });
}

bool hasImage(const QMimeData& mimeData)
{
  // A copied file can come with its icon, so a file is never taken for an image
  const auto hasFiles = std::ranges::any_of(
    mimeData.urls(), [](const auto& url) { return url.isLocalFile(); });
  return hasFiles ? imagePath(mimeData).has_value() : mimeData.hasImage();
}

Result<NamedImage> readImage(const QMimeData& mimeData)
{
  contract_pre(hasImage(mimeData));

  if (const auto path = imagePath(mimeData))
  {
    return readImage(*path);
  }

  const auto image = qvariant_cast<QImage>(mimeData.imageData());
  if (image.isNull())
  {
    return Error{"The image could not be read"};
  }
  return NamedImage{"image", toPaintImage(image)};
}

} // namespace tb::ui
