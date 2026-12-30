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

#include "ui/CopiedPixels.h"

#include <QBitArray>
#include <QByteArray>
#include <QDataStream>
#include <QIODevice>
#include <QImage>
#include <QMimeData>

#include <span>

namespace tb::ui
{
namespace
{

constexpr auto MimeType = "application/x-twite-pixels";

} // namespace

std::unique_ptr<QMimeData> createMimeData(const paint::CopiedPixels& pixels)
{
  const auto& image = pixels.image;
  const auto width = image.width();
  const auto height = image.height();
  const auto rgba = image.pixels(image.bounds());

  auto mask = QBitArray{width * height};
  for (auto y = 0; y < height; ++y)
  {
    for (auto x = 0; x < width; ++x)
    {
      mask.setBit(y * width + x, pixels.mask.contains(x, y));
    }
  }

  auto data = QByteArray{};
  auto stream = QDataStream{&data, QIODevice::WriteOnly};
  stream.setVersion(QDataStream::Qt_6_0);
  stream << qint32(pixels.x) << qint32(pixels.y) << qint32(width) << qint32(height)
         << QByteArray{reinterpret_cast<const char*>(rgba.data()), qsizetype(rgba.size())}
         << mask;

  auto result = std::make_unique<QMimeData>();
  result->setData(MimeType, data);
  result->setImageData(
    QImage{rgba.data(), width, height, width * 4, QImage::Format_RGBA8888}.copy());
  return result;
}

bool hasCopiedPixels(const QMimeData& mimeData)
{
  return mimeData.hasFormat(MimeType);
}

std::optional<paint::CopiedPixels> readCopiedPixels(const QMimeData& mimeData)
{
  if (!hasCopiedPixels(mimeData))
  {
    return std::nullopt;
  }

  auto stream = QDataStream{mimeData.data(MimeType)};
  stream.setVersion(QDataStream::Qt_6_0);
  auto x = qint32(0);
  auto y = qint32(0);
  auto width = qint32(0);
  auto height = qint32(0);
  auto rgba = QByteArray{};
  auto mask = QBitArray{};
  stream >> x >> y >> width >> height >> rgba >> mask;

  constexpr auto MaxSize = paint::SelectionShape::MaxSize;
  if (
    stream.status() != QDataStream::Ok || width < 1 || height < 1 || width > MaxSize
    || height > MaxSize || rgba.size() != qsizetype(width) * height * 4
    || mask.size() != qsizetype(width) * height || mask.count(true) == 0)
  {
    return std::nullopt;
  }

  // The bounds of the mask must be those of the image, or else the pixels would be moved
  auto pixelMask = paint::PaintMask{
    paint::PaintRect{0, 0, width, height}, [&](const int pixelX, const int pixelY) {
      return mask.testBit(pixelY * width + pixelX);
    }};
  if (pixelMask.bounds() != paint::PaintRect{0, 0, width, height})
  {
    return std::nullopt;
  }

  return paint::CopiedPixels{
    paint::PaintImage{
      width,
      height,
      std::span{
        reinterpret_cast<const unsigned char*>(rgba.constData()), size_t(rgba.size())}},
    std::move(pixelMask),
    x,
    y};
}

} // namespace tb::ui
