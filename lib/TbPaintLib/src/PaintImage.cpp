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

#include "paint/PaintImage.h"

#include "doc/algo.h"
#include "doc/algorithm/floodfill.h"
#include "doc/blend_funcs.h"
#include "doc/image.h"
#include "doc/primitives.h"
#include "paint/PaintMask.h"

#include "kd/contracts.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <utility>

namespace tb::paint
{
namespace
{

constexpr auto BytesPerPixel = size_t(4);

size_t byteCount(const PaintRect& rect)
{
  return size_t(rect.width) * size_t(rect.height) * BytesPerPixel;
}

doc::color_t toDocColor(const RgbaB& color)
{
  return doc::rgba(
    color.get<ColorChannel::r>(),
    color.get<ColorChannel::g>(),
    color.get<ColorChannel::b>(),
    color.get<ColorChannel::a>());
}

RgbaB fromDocColor(const doc::color_t color)
{
  return RgbaB{
    doc::rgba_getr(color),
    doc::rgba_getg(color),
    doc::rgba_getb(color),
    doc::rgba_geta(color)};
}

doc::color_t readPixel(const unsigned char* bytes)
{
  return doc::rgba(bytes[0], bytes[1], bytes[2], bytes[3]);
}

void writePixel(unsigned char* bytes, const doc::color_t color)
{
  bytes[0] = doc::rgba_getr(color);
  bytes[1] = doc::rgba_getg(color);
  bytes[2] = doc::rgba_getb(color);
  bytes[3] = doc::rgba_geta(color);
}

std::unique_ptr<doc::Image> createImage(const int width, const int height)
{
  contract_pre(width > 0);
  contract_pre(height > 0);

  return std::unique_ptr<doc::Image>{doc::Image::create(doc::IMAGE_RGB, width, height)};
}


/** The parts of the rectangle that lie within the bounds, after wrapping if needed. */
std::vector<PaintRect> pieces(
  const PaintRect& rect, const PaintRect& bounds, const bool wrap)
{
  auto result = std::vector<PaintRect>{};
  if (rect.empty())
  {
    return result;
  }

  if (!wrap)
  {
    if (const auto piece = intersect(rect, bounds); !piece.empty())
    {
      result.push_back(piece);
    }
    return result;
  }

  // Start and length of the parts along one axis
  const auto split = [](const int start, const int length, const int size) {
    if (length >= size)
    {
      return std::vector<std::pair<int, int>>{{0, size}};
    }
    const auto first = wrapPosition(start, size);
    const auto firstLength = std::min(length, size - first);
    auto parts = std::vector<std::pair<int, int>>{{first, firstLength}};
    if (firstLength < length)
    {
      parts.emplace_back(0, length - firstLength);
    }
    return parts;
  };

  for (const auto& [y, height] : split(rect.y, rect.height, bounds.height))
  {
    for (const auto& [x, width] : split(rect.x, rect.width, bounds.width))
    {
      result.push_back({x, y, width, height});
    }
  }
  return result;
}

/** How many pixels at each end of a row are outside of an ellipse. */
int ellipseRowStart(const int width, const int height, const int row)
{
  if (row == height / 2 || row == (height - 1) / 2)
  {
    // The rows in the middle of a flat ellipse would be too short
    return 0;
  }

  const auto radiusX = width / 2.0;
  const auto radiusY = height / 2.0;
  const auto y = (row + 0.5 - radiusY) / radiusY;
  const auto halfLength = radiusX * std::sqrt(std::max(0.0, 1.0 - y * y));

  // The middle of the first pixel must be inside, and at least one pixel remains
  return std::clamp(int(std::ceil(radiusX - halfLength - 0.5)), 0, (width - 1) / 2);
}

} // namespace

PaintImage::PaintImage(const int width, const int height)
  : m_image{createImage(width, height)}
{
  m_image->clear(0);
}

PaintImage::PaintImage(
  const int width, const int height, const std::span<const unsigned char> pixels)
  : m_image{createImage(width, height)}
{
  setPixels(bounds(), pixels);
}

PaintImage::PaintImage(const PaintImage& other)
  : m_image{doc::Image::createCopy(other.m_image.get())}
{
}

PaintImage::PaintImage(PaintImage&& other) noexcept = default;

PaintImage& PaintImage::operator=(const PaintImage& other)
{
  if (this != &other)
  {
    m_image.reset(doc::Image::createCopy(other.m_image.get()));
  }
  return *this;
}

PaintImage& PaintImage::operator=(PaintImage&& other) noexcept = default;

PaintImage::~PaintImage() = default;

int PaintImage::width() const
{
  return m_image->width();
}

int PaintImage::height() const
{
  return m_image->height();
}

PaintRect PaintImage::bounds() const
{
  return {0, 0, width(), height()};
}

RgbaB PaintImage::pixel(const int x, const int y) const
{
  contract_pre(bounds().contains(x, y));

  return fromDocColor(m_image->getPixel(x, y));
}

std::vector<unsigned char> PaintImage::pixels(const PaintRect& rect) const
{
  contract_pre(bounds().contains(rect));

  auto result = std::vector<unsigned char>(byteCount(rect));
  auto* bytes = result.data();
  for (auto y = rect.y; y < rect.y + rect.height; ++y)
  {
    for (auto x = rect.x; x < rect.x + rect.width; ++x, bytes += BytesPerPixel)
    {
      writePixel(bytes, m_image->getPixel(x, y));
    }
  }
  return result;
}

void PaintImage::setPixels(
  const PaintRect& rect, const std::span<const unsigned char> pixels)
{
  contract_pre(bounds().contains(rect));
  contract_pre(pixels.size() == byteCount(rect));

  const auto* bytes = pixels.data();
  for (auto y = rect.y; y < rect.y + rect.height; ++y)
  {
    for (auto x = rect.x; x < rect.x + rect.width; ++x, bytes += BytesPerPixel)
    {
      m_image->putPixel(x, y, readPixel(bytes));
    }
  }
}

PaintRect PaintImage::setPixel(const int x, const int y, const RgbaB& color)
{
  if (!bounds().contains(x, y))
  {
    return {};
  }

  m_image->putPixel(x, y, toDocColor(color));
  return {x, y, 1, 1};
}

PaintRect PaintImage::drawLine(
  const int x1,
  const int y1,
  const int x2,
  const int y2,
  const RgbaB& color,
  const StrokeOptions& options)
{
  auto changed = PaintRect{};
  const auto draw = [&](const int x, const int y) {
    changed = merge(changed, setPixel(x, y, color));
  };

  doc::algo_line(x1, y1, x2, y2, [&](const int x, const int y) {
    // Mirroring the ends of the line instead could round differently
    forEachStrokePosition(x, y, width(), height(), options, draw);
  });
  return changed;
}

PaintRect PaintImage::fillRect(
  const PaintRect& rect, const RgbaB& color, const StrokeOptions& options)
{
  auto changed = PaintRect{};
  const auto fill = [&](const PaintRect& piece) {
    m_image->fillRect(
      piece.x,
      piece.y,
      piece.x + piece.width - 1,
      piece.y + piece.height - 1,
      toDocColor(color));
    changed = merge(changed, piece);
  };

  for (const auto& piece : pieces(rect, bounds(), options.wrap))
  {
    const auto mirroredX = width() - piece.x - piece.width;
    const auto mirroredY = height() - piece.y - piece.height;
    fill(piece);
    if (options.mirrorX)
    {
      fill({mirroredX, piece.y, piece.width, piece.height});
    }
    if (options.mirrorY)
    {
      fill({piece.x, mirroredY, piece.width, piece.height});
    }
    if (options.mirrorX && options.mirrorY)
    {
      fill({mirroredX, mirroredY, piece.width, piece.height});
    }
  }
  return changed;
}

PaintRect PaintImage::drawRect(
  const PaintRect& rect, const RgbaB& color, const StrokeOptions& options)
{
  if (rect.empty())
  {
    return {};
  }

  const auto right = rect.x + rect.width - 1;
  const auto bottom = rect.y + rect.height - 1;
  auto changed = fillRect({rect.x, rect.y, rect.width, 1}, color, options);
  changed = merge(changed, fillRect({rect.x, bottom, rect.width, 1}, color, options));
  changed = merge(changed, fillRect({rect.x, rect.y, 1, rect.height}, color, options));
  return merge(changed, fillRect({right, rect.y, 1, rect.height}, color, options));
}

PaintRect PaintImage::fillEllipse(
  const PaintRect& rect, const RgbaB& color, const StrokeOptions& options)
{
  auto changed = PaintRect{};
  for (auto row = 0; row < rect.height; ++row)
  {
    const auto start = ellipseRowStart(rect.width, rect.height, row);
    changed = merge(
      changed,
      fillRect(
        {rect.x + start, rect.y + row, rect.width - 2 * start, 1}, color, options));
  }
  return changed;
}

PaintRect PaintImage::drawEllipse(
  const PaintRect& rect, const RgbaB& color, const StrokeOptions& options)
{
  auto changed = PaintRect{};
  for (auto row = 0; row < rect.height; ++row)
  {
    // A row covers its ends, and what sticks out over the row that is further outside
    const auto start = ellipseRowStart(rect.width, rect.height, row);
    const auto outerRow = 2 * row < rect.height ? row - 1 : row + 1;
    const auto outerStart = outerRow >= 0 && outerRow < rect.height
                              ? ellipseRowStart(rect.width, rect.height, outerRow)
                              : rect.width;
    const auto length = std::min(std::max(1, outerStart - start), rect.width - 2 * start);
    const auto y = rect.y + row;
    changed = merge(changed, fillRect({rect.x + start, y, length, 1}, color, options));
    changed = merge(
      changed,
      fillRect({rect.x + rect.width - start - length, y, length, 1}, color, options));
  }
  return changed;
}

PaintRect PaintImage::copyFrom(
  const PaintImage& other, const PaintRect& rect, const bool wrap)
{
  contract_pre(other.bounds() == bounds());

  auto changed = PaintRect{};
  for (const auto& piece : pieces(rect, bounds(), wrap))
  {
    setPixels(piece, other.pixels(piece));
    changed = merge(changed, piece);
  }
  return changed;
}

PaintRect PaintImage::drawImage(
  const PaintImage& image, const int x, const int y, const bool wrap)
{
  const auto left = wrap ? wrapPosition(x, width()) : x;
  const auto top = wrap ? wrapPosition(y, height()) : y;

  auto changed = PaintRect{};
  // The image can cross the right and the bottom edge, and comes back on the other side
  for (auto offsetY = 0; offsetY == 0 || (wrap && top + image.height() > offsetY);
       offsetY += height())
  {
    for (auto offsetX = 0; offsetX == 0 || (wrap && left + image.width() > offsetX);
         offsetX += width())
    {
      const auto target = intersect(
        PaintRect{left - offsetX, top - offsetY, image.width(), image.height()},
        bounds());
      if (!target.empty())
      {
        const auto source = PaintRect{
          target.x - left + offsetX,
          target.y - top + offsetY,
          target.width,
          target.height};
        auto blended = pixels(target);
        image.blendOver(blended, source, 255);
        setPixels(target, blended);
        changed = merge(changed, target);
      }
    }
  }
  return changed;
}

PaintRect PaintImage::floodFill(
  const int x,
  const int y,
  const RgbaB& color,
  const int tolerance,
  const StrokeOptions& options,
  const PaintMask* clip)
{
  const auto startX = options.wrap ? wrapPosition(x, width()) : x;
  const auto startY = options.wrap ? wrapPosition(y, height()) : y;
  if (!bounds().contains(startX, startY))
  {
    return {};
  }

  const auto mirroredX = width() - 1 - startX;
  const auto mirroredY = height() - 1 - startY;
  auto starts = std::vector<std::pair<int, int>>{{startX, startY}};
  if (options.mirrorX)
  {
    starts.emplace_back(mirroredX, startY);
  }
  if (options.mirrorY)
  {
    starts.emplace_back(startX, mirroredY);
  }
  if (options.mirrorX && options.mirrorY)
  {
    starts.emplace_back(mirroredX, mirroredY);
  }

  auto changed = PaintRect{};
  for (const auto& [areaX, areaY] : starts)
  {
    if (clip && !clip->contains(areaX, areaY))
    {
      continue;
    }

    // The areas can be connected, and then this one is filled already
    if ((areaX == startX && areaY == startY) || pixel(areaX, areaY) != color)
    {
      changed = merge(
        changed,
        options.wrap || clip
          ? fillArea(areaX, areaY, color, tolerance, options.wrap, clip)
          : fillArea(areaX, areaY, color, tolerance));
    }
  }
  return changed;
}

PaintRect PaintImage::fillArea(
  const int x, const int y, const RgbaB& color, const int tolerance)
{
  // Collect the area before drawing. The algorithm compares pixels while it runs, so it
  // must not see the new colour.
  auto spans = std::vector<PaintRect>{};
  doc::algorithm::floodfill(
    m_image.get(),
    nullptr,
    x,
    y,
    m_image->bounds(),
    tolerance,
    true,
    &spans,
    [](const int x1, const int spanY, const int x2, void* data) {
      static_cast<std::vector<PaintRect>*>(data)->push_back({x1, spanY, x2 - x1 + 1, 1});
    });

  auto changed = PaintRect{};
  for (const auto& span : spans)
  {
    changed = merge(changed, fillRect(span, color));
  }
  return changed;
}

PaintRect PaintImage::fillArea(
  const int x,
  const int y,
  const RgbaB& color,
  const int tolerance,
  const bool wrap,
  const PaintMask* clip)
{
  const auto oldColor = m_image->getPixel(x, y);
  const auto matches = [&](const auto other) {
    for (auto shift = 0; shift < 32; shift += 8)
    {
      const auto difference =
        int((oldColor >> shift) & 255) - int((other >> shift) & 255);
      if (std::abs(difference) > tolerance)
      {
        return false;
      }
    }
    return true;
  };

  auto visited = std::vector<bool>(size_t(width()) * size_t(height()), false);
  auto positions = std::vector<std::pair<int, int>>{};
  auto changed = PaintRect{};

  // A pixel must be compared before its colour changes, and only once
  const auto visit = [&](const int neighbourX, const int neighbourY) {
    if (!wrap && !bounds().contains(neighbourX, neighbourY))
    {
      return;
    }

    const auto wrappedX = wrapPosition(neighbourX, width());
    const auto wrappedY = wrapPosition(neighbourY, height());
    if (clip && !clip->contains(wrappedX, wrappedY))
    {
      return;
    }

    const auto index = size_t(wrappedY) * size_t(width()) + size_t(wrappedX);
    if (!visited[index])
    {
      visited[index] = true;
      if (matches(m_image->getPixel(wrappedX, wrappedY)))
      {
        changed = merge(changed, setPixel(wrappedX, wrappedY, color));
        positions.emplace_back(wrappedX, wrappedY);
      }
    }
  };

  visit(x, y);
  while (!positions.empty())
  {
    const auto [areaX, areaY] = positions.back();
    positions.pop_back();
    visit(areaX - 1, areaY);
    visit(areaX + 1, areaY);
    visit(areaX, areaY - 1);
    visit(areaX, areaY + 1);
  }
  return changed;
}

void PaintImage::blendOver(
  const std::span<unsigned char> backdrop,
  const PaintRect& rect,
  const uint8_t opacity) const
{
  contract_pre(bounds().contains(rect));
  contract_pre(backdrop.size() == byteCount(rect));

  auto* bytes = backdrop.data();
  for (auto y = rect.y; y < rect.y + rect.height; ++y)
  {
    for (auto x = rect.x; x < rect.x + rect.width; ++x, bytes += BytesPerPixel)
    {
      writePixel(
        bytes,
        doc::rgba_blender_normal(readPixel(bytes), m_image->getPixel(x, y), opacity));
    }
  }
}

RgbaB mixColors(const RgbaB& from, const RgbaB& to, const double amount)
{
  const auto fromAlpha = from.get<ColorChannel::a>() * (1.0 - amount);
  const auto toAlpha = to.get<ColorChannel::a>() * amount;
  const auto alpha = fromAlpha + toAlpha;
  if (alpha <= 0.0)
  {
    return RgbaB{0, 0, 0, 0};
  }

  const auto channel = [&](const auto fromValue, const auto toValue) {
    return uint8_t(std::lround((fromValue * fromAlpha + toValue * toAlpha) / alpha));
  };
  return RgbaB{
    channel(from.get<ColorChannel::r>(), to.get<ColorChannel::r>()),
    channel(from.get<ColorChannel::g>(), to.get<ColorChannel::g>()),
    channel(from.get<ColorChannel::b>(), to.get<ColorChannel::b>()),
    uint8_t(std::lround(alpha))};
}

PaintRect drawTranslucent(
  PaintImage& image,
  const RgbaB& color,
  const int opacity,
  const std::function<PaintRect(PaintImage&, const RgbaB&)>& draw)
{
  if (opacity >= 100)
  {
    return draw(image, color);
  }

  auto stencil = PaintImage{image.width(), image.height()};
  const auto drawn = draw(stencil, RgbaB{255, 255, 255, 255});
  for (auto y = drawn.y; y < drawn.y + drawn.height; ++y)
  {
    for (auto x = drawn.x; x < drawn.x + drawn.width; ++x)
    {
      if (stencil.pixel(x, y).get<ColorChannel::a>() > 0)
      {
        image.setPixel(x, y, mixColors(image.pixel(x, y), color, opacity / 100.0));
      }
    }
  }
  return drawn;
}

void forEachStrokePosition(
  const int x,
  const int y,
  const int width,
  const int height,
  const StrokeOptions& options,
  const std::function<void(int, int)>& function)
{
  const auto startX = options.wrap ? wrapPosition(x, width) : x;
  const auto startY = options.wrap ? wrapPosition(y, height) : y;
  const auto mirroredX = width - 1 - startX;
  const auto mirroredY = height - 1 - startY;

  function(startX, startY);
  if (options.mirrorX)
  {
    function(mirroredX, startY);
  }
  if (options.mirrorY)
  {
    function(startX, mirroredY);
  }
  if (options.mirrorX && options.mirrorY)
  {
    function(mirroredX, mirroredY);
  }
}

int wrapPosition(const int position, const int size)
{
  contract_pre(size > 0);

  const auto remainder = position % size;
  return remainder < 0 ? remainder + size : remainder;
}

} // namespace tb::paint
