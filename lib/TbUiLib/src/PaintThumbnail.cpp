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

#include "ui/PaintThumbnail.h"

#include <QImage>

#include "base/Color.h"
#include "paint/PaintDocument.h"
#include "paint/PaintImage.h"

#include <algorithm>
#include <vector>

namespace tb::ui
{
namespace
{

/** The function returns the RGBA pixels of the given row. */
template <typename ReadRow>
QPixmap makeThumbnail(
  const int imageWidth,
  const int imageHeight,
  const int size,
  const double pixelRatio,
  const ReadRow& readRow)
{
  const auto scale = size * pixelRatio / double(std::max(imageWidth, imageHeight));
  const auto width = std::max(1, int(imageWidth * scale));
  const auto height = std::max(1, int(imageHeight * scale));
  const auto cellSize = std::max(1, int(4 * pixelRatio));

  auto result = QImage{width, height, QImage::Format_RGB32};
  for (auto y = 0; y < height; ++y)
  {
    const std::vector<unsigned char> row = readRow(y * imageHeight / height);
    for (auto x = 0; x < width; ++x)
    {
      const auto* pixel = row.data() + size_t(x * imageWidth / width) * 4;
      const auto background = (x / cellSize + y / cellSize) % 2 == 0 ? 153 : 102;
      const auto blend = [&](const int channel) {
        return (channel * pixel[3] + background * (255 - pixel[3])) / 255;
      };
      result.setPixel(x, y, qRgb(blend(pixel[0]), blend(pixel[1]), blend(pixel[2])));
    }
  }

  auto pixmap = QPixmap::fromImage(result);
  pixmap.setDevicePixelRatio(pixelRatio);
  return pixmap;
}

} // namespace

QPixmap makeThumbnail(
  const paint::PaintImage& image, const int size, const double pixelRatio)
{
  return makeThumbnail(
    image.width(), image.height(), size, pixelRatio, [&](const auto y) {
      return image.pixels({0, y, image.width(), 1});
    });
}

QPixmap makeThumbnail(
  const paint::PaintDocument& document,
  const size_t frame,
  const int size,
  const double pixelRatio)
{
  return makeThumbnail(
    document.width(), document.height(), size, pixelRatio, [&](const auto y) {
      return document.flatten({0, y, document.width(), 1}, frame);
    });
}

} // namespace tb::ui
