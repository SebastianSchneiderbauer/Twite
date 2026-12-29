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

#include "ui/DebugScribble.h"

#include "gl/Texture.h"
#include "gl/TextureBuffer.h"

#include <algorithm>
#include <array>

namespace tb::ui
{
namespace
{

constexpr auto SquareCount = size_t(8);
constexpr auto MipLevelCount = size_t(4);

// Every channel is either 0 or 255, and red and blue may be swapped by the format
constexpr auto Colors = std::array{
  std::array<unsigned char, 4>{255, 0, 255, 255},
  std::array<unsigned char, 4>{0, 255, 0, 255},
  std::array<unsigned char, 4>{255, 255, 255, 255},
};

gl::TexturePatch makeSquare(
  const gl::Texture& texture,
  const size_t mipLevel,
  const size_t stroke,
  const size_t index)
{
  const auto mipSize = gl::sizeAtMipLevel(texture.width(), texture.height(), mipLevel);
  const auto width = std::max(size_t(1), mipSize.x() / SquareCount);
  const auto height = std::max(size_t(1), mipSize.y() / SquareCount);
  const auto x = std::min(index * mipSize.x() / SquareCount, mipSize.x() - width);
  const auto y = std::min(
    (index + stroke) % SquareCount * mipSize.y() / SquareCount, mipSize.y() - height);

  const auto bytesPerPixel = gl::bytesPerPixelForFormat(texture.format());
  const auto& color = Colors[stroke % Colors.size()];

  auto buffer = gl::TextureBuffer{width * height * bytesPerPixel};
  for (size_t i = 0; i < buffer.size(); ++i)
  {
    buffer.data()[i] = color[i % bytesPerPixel];
  }

  return {mipLevel, x, y, width, height, std::move(buffer)};
}

} // namespace

bool scribbleOnTexture(gl::Texture& texture, const size_t stroke)
{
  if (gl::isCompressedFormat(texture.format()))
  {
    return false;
  }

  for (size_t mipLevel = 0; mipLevel < MipLevelCount; ++mipLevel)
  {
    for (size_t index = 0; index < SquareCount; ++index)
    {
      texture.queuePatch(makeSquare(texture, mipLevel, stroke, index));
    }
  }
  return true;
}

} // namespace tb::ui
