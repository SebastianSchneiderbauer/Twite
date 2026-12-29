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

#include "img/EncodeImage.h"

#include "FreeImage.h"
#include "InitFreeImage.h"

#include "kd/path_utils.h"
#include "kd/resource.h"

#include <fmt/format.h>
#include <fmt/std.h>

#include <limits>

namespace tb::img
{
namespace
{

FREE_IMAGE_FORMAT findFormat(const std::filesystem::path& extension)
{
  const auto lowerCaseExtension = kdl::path_to_lower(extension);
  return lowerCaseExtension == ".png"   ? FIF_PNG
         : lowerCaseExtension == ".tga" ? FIF_TARGA
                                        : FIF_UNKNOWN;
}

bool isOpaque(const Image& image)
{
  for (size_t i = 3; i < image.pixels.size(); i += 4)
  {
    if (image.pixels[i] != 255)
    {
      return false;
    }
  }
  return true;
}

} // namespace

bool canEncodeImage(const std::filesystem::path& extension)
{
  return findFormat(extension) != FIF_UNKNOWN;
}

Result<std::string> encodeImage(
  const Image& image, const std::filesystem::path& extension)
{
  const auto format = findFormat(extension);
  if (format == FIF_UNKNOWN)
  {
    return Error{fmt::format("Images cannot be saved as {}", extension)};
  }

  constexpr auto maxSize = size_t(std::numeric_limits<int>::max()) / 4;
  if (
    image.width == 0 || image.height == 0 || image.width > maxSize
    || image.height > maxSize || image.pixels.size() != image.width * image.height * 4)
  {
    return Error{
      fmt::format("Invalid image dimensions: {}*{}", image.width, image.height)};
  }

  InitFreeImage::initialize();

  const auto bytesPerPixel = isOpaque(image) ? size_t(3) : size_t(4);
  auto bitmap = kdl::resource{
    FreeImage_Allocate(int(image.width), int(image.height), int(bytesPerPixel * 8)),
    FreeImage_Unload};
  if (!bitmap)
  {
    return Error{"FreeImage could not allocate the image"};
  }

  for (size_t y = 0; y < image.height; ++y)
  {
    // FreeImage stores the rows from bottom to top
    const auto* source = image.pixels.data() + y * image.width * 4;
    auto* target = FreeImage_GetScanLine(*bitmap, int(image.height - y - 1));
    for (size_t x = 0; x < image.width; ++x)
    {
      target[FI_RGBA_RED] = source[0];
      target[FI_RGBA_GREEN] = source[1];
      target[FI_RGBA_BLUE] = source[2];
      if (bytesPerPixel == 4)
      {
        target[FI_RGBA_ALPHA] = source[3];
      }
      source += 4;
      target += bytesPerPixel;
    }
  }

  auto memory = kdl::resource{FreeImage_OpenMemory(), FreeImage_CloseMemory};
  if (!memory || !FreeImage_SaveToMemory(format, *bitmap, *memory))
  {
    return Error{"FreeImage could not encode the image"};
  }

  auto* data = static_cast<BYTE*>(nullptr);
  auto size = DWORD(0);
  if (!FreeImage_AcquireMemory(*memory, &data, &size))
  {
    return Error{"FreeImage could not provide the encoded image"};
  }
  return std::string{reinterpret_cast<const char*>(data), size_t(size)};
}

} // namespace tb::img
