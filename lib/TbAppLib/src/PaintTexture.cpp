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

#include "ui/PaintTexture.h"

#include "gl/TextureBuffer.h"
#include "paint/PaintDocument.h"

#include "kd/contracts.h"

#include <algorithm>
#include <array>

namespace tb::ui
{
namespace
{

constexpr auto RgbaSize = size_t(4);

struct ChannelLayout
{
  size_t red;
  size_t blue;
  size_t bytesPerPixel;
};

ChannelLayout channelLayout(const GLenum format)
{
  const auto isBgr = format == GL_BGR || format == GL_BGRA;
  return {
    isBgr ? size_t(2) : size_t(0),
    isBgr ? size_t(0) : size_t(2),
    gl::bytesPerPixelForFormat(format)};
}

/** A part of a mip level as RGBA pixels. */
struct MipRegion
{
  size_t mipWidth;
  size_t mipHeight;

  // The end is exclusive
  size_t x1;
  size_t y1;
  size_t x2;
  size_t y2;

  std::vector<unsigned char> pixels;

  bool empty() const { return x1 >= x2 || y1 >= y2; }

  const unsigned char* pixel(const size_t x, const size_t y) const
  {
    return pixels.data() + ((y - y1) * (x2 - x1) + (x - x1)) * RgbaSize;
  }
};

/** Weights the colours by their alpha so that transparent pixels don't bleed in. */
std::array<unsigned char, RgbaSize> average(
  const std::array<const unsigned char*, 4>& sources)
{
  auto alphaSum = 0u;
  auto colorSums = std::array<unsigned int, 3>{};
  for (const auto* source : sources)
  {
    alphaSum += source[3];
    for (size_t i = 0; i < colorSums.size(); ++i)
    {
      colorSums[i] += source[i] * source[3];
    }
  }

  auto result = std::array<unsigned char, RgbaSize>{};
  if (alphaSum > 0)
  {
    for (size_t i = 0; i < colorSums.size(); ++i)
    {
      result[i] = static_cast<unsigned char>((colorSums[i] + alphaSum / 2) / alphaSum);
    }
    result[3] = static_cast<unsigned char>((alphaSum + 2) / 4);
  }
  return result;
}

MipRegion nextMipLevel(const MipRegion& source)
{
  const auto mipSize = gl::sizeAtMipLevel(source.mipWidth, source.mipHeight, 1);

  // The last column or row of an odd size has no pixel in the next mip level
  auto result = MipRegion{
    mipSize.x(),
    mipSize.y(),
    source.x1 / 2,
    source.y1 / 2,
    std::min((source.x2 + 1) / 2, mipSize.x()),
    std::min((source.y2 + 1) / 2, mipSize.y()),
    {}};

  if (result.empty())
  {
    return result;
  }

  result.pixels.reserve((result.x2 - result.x1) * (result.y2 - result.y1) * RgbaSize);
  for (auto y = result.y1; y < result.y2; ++y)
  {
    // Sizes stop shrinking at one pixel, so the second source pixel may not exist
    const auto sy1 = y * 2;
    const auto sy2 = std::min(sy1 + 1, source.mipHeight - 1);
    for (auto x = result.x1; x < result.x2; ++x)
    {
      const auto sx1 = x * 2;
      const auto sx2 = std::min(sx1 + 1, source.mipWidth - 1);
      const auto pixel = average(
        {source.pixel(sx1, sy1),
         source.pixel(sx2, sy1),
         source.pixel(sx1, sy2),
         source.pixel(sx2, sy2)});
      result.pixels.insert(result.pixels.end(), pixel.begin(), pixel.end());
    }
  }
  return result;
}

gl::TexturePatch makePatch(
  const MipRegion& region, const size_t mipLevel, const GLenum format)
{
  const auto [red, blue, bytesPerPixel] = channelLayout(format);
  const auto width = region.x2 - region.x1;
  const auto height = region.y2 - region.y1;
  const auto pixelCount = width * height;

  auto buffer = gl::TextureBuffer{pixelCount * bytesPerPixel};
  for (size_t i = 0; i < pixelCount; ++i)
  {
    const auto* source = region.pixels.data() + i * RgbaSize;
    auto* target = buffer.data() + i * bytesPerPixel;
    target[red] = source[0];
    target[1] = source[1];
    target[blue] = source[2];
    if (bytesPerPixel == RgbaSize)
    {
      target[3] = source[3];
    }
  }

  return {mipLevel, region.x1, region.y1, width, height, std::move(buffer)};
}

} // namespace

Result<paint::PaintImage> makePaintImage(const gl::Texture& texture)
{
  if (gl::isCompressedFormat(texture.format()))
  {
    return Error{"Compressed textures cannot be painted on"};
  }

  const auto& buffers = texture.buffersIfLoaded();
  if (buffers.empty())
  {
    return Error{"The texture has no pixels"};
  }

  const auto [red, blue, bytesPerPixel] = channelLayout(texture.format());
  const auto pixelCount = texture.width() * texture.height();

  auto pixels = std::vector<unsigned char>(pixelCount * RgbaSize);
  for (size_t i = 0; i < pixelCount; ++i)
  {
    const auto* source = buffers.front().data() + i * bytesPerPixel;
    auto* target = pixels.data() + i * RgbaSize;
    target[0] = source[red];
    target[1] = source[1];
    target[2] = source[blue];
    target[3] = bytesPerPixel == RgbaSize ? source[3] : 255;
  }

  return paint::PaintImage{int(texture.width()), int(texture.height()), pixels};
}

std::vector<unsigned char> flatten(
  const paint::PaintDocument& document,
  const paint::PaintRect& rect,
  const ShownFrame& shownFrame)
{
  const auto width = document.width();
  const auto height = document.height();
  const auto offsetX = paint::wrapPosition(shownFrame.scrollX, width);
  const auto offsetY = paint::wrapPosition(shownFrame.scrollY, height);
  if (offsetX == 0 && offsetY == 0)
  {
    return document.flatten(rect, shownFrame.frame);
  }

  const auto pixels = document.flatten(document.bounds(), shownFrame.frame);
  auto result = std::vector<unsigned char>{};
  result.reserve(size_t(rect.width) * size_t(rect.height) * RgbaSize);
  for (auto y = rect.y; y < rect.y + rect.height; ++y)
  {
    const auto sourceY = paint::wrapPosition(y - offsetY, height);
    for (auto x = rect.x; x < rect.x + rect.width; ++x)
    {
      const auto sourceX = paint::wrapPosition(x - offsetX, width);
      const auto* pixel =
        pixels.data() + (size_t(sourceY) * size_t(width) + size_t(sourceX)) * RgbaSize;
      result.insert(result.end(), pixel, pixel + RgbaSize);
    }
  }
  return result;
}

paint::PaintRect shownRect(
  const paint::PaintDocument& document,
  const paint::PaintRect& rect,
  const ShownFrame& shownFrame)
{
  // A moved rectangle can come back on the other side
  const auto hasMoved = shownFrame.scrollX != 0 || shownFrame.scrollY != 0;
  return hasMoved && !rect.empty() ? document.bounds() : rect;
}

std::vector<gl::TexturePatch> makeTexturePatches(
  const paint::PaintDocument& document,
  const paint::PaintRect& rect,
  const GLenum format,
  const size_t mipLevelCount,
  const ShownFrame& shownFrame)
{
  contract_pre(!gl::isCompressedFormat(format));

  const auto clipped =
    paint::intersect(shownRect(document, rect, shownFrame), document.bounds());
  if (clipped.empty() || mipLevelCount == 0)
  {
    return {};
  }

  // One pixel of the last mip level covers this many pixels of the first one
  const auto blockSize = 1 << (mipLevelCount - 1);
  const auto x1 = clipped.x / blockSize * blockSize;
  const auto y1 = clipped.y / blockSize * blockSize;
  const auto x2 = std::min(
    (clipped.x + clipped.width + blockSize - 1) / blockSize * blockSize,
    document.width());
  const auto y2 = std::min(
    (clipped.y + clipped.height + blockSize - 1) / blockSize * blockSize,
    document.height());

  auto region = MipRegion{
    size_t(document.width()),
    size_t(document.height()),
    size_t(x1),
    size_t(y1),
    size_t(x2),
    size_t(y2),
    flatten(document, {x1, y1, x2 - x1, y2 - y1}, shownFrame)};

  auto patches = std::vector<gl::TexturePatch>{};
  for (size_t mipLevel = 0; mipLevel < mipLevelCount; ++mipLevel)
  {
    if (mipLevel > 0)
    {
      region = nextMipLevel(region);
      if (region.empty())
      {
        break;
      }
    }
    patches.push_back(makePatch(region, mipLevel, format));
  }
  return patches;
}

img::ImageAlphaDomain alphaDomain(
  const paint::PaintDocument& document, const paint::PaintRect& rect, const size_t frame)
{
  const auto pixels = document.flatten(rect, frame);

  auto result = img::ImageAlphaDomain::Opaque;
  for (auto i = RgbaSize - 1; i < pixels.size(); i += RgbaSize)
  {
    if (pixels[i] == 0)
    {
      result = img::ImageAlphaDomain::Binary;
    }
    else if (pixels[i] < 255)
    {
      return img::ImageAlphaDomain::Graduated;
    }
  }
  return result;
}

img::ImageAlphaDomain alphaDomain(const paint::PaintDocument& document)
{
  auto result = img::ImageAlphaDomain::Opaque;
  for (size_t frame = 0; frame < document.frameCount(); ++frame)
  {
    result = std::max(result, alphaDomain(document, document.bounds(), frame));
  }
  return result;
}

} // namespace tb::ui
