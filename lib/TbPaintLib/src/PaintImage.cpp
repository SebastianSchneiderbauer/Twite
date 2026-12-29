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

#include "kd/contracts.h"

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
  const int x1, const int y1, const int x2, const int y2, const RgbaB& color)
{
  auto changed = PaintRect{};
  doc::algo_line(x1, y1, x2, y2, [&](const int x, const int y) {
    changed = merge(changed, setPixel(x, y, color));
  });
  return changed;
}

PaintRect PaintImage::fillRect(const PaintRect& rect, const RgbaB& color)
{
  const auto clipped = intersect(rect, bounds());
  if (!clipped.empty())
  {
    m_image->fillRect(
      clipped.x,
      clipped.y,
      clipped.x + clipped.width - 1,
      clipped.y + clipped.height - 1,
      toDocColor(color));
  }
  return clipped;
}

PaintRect PaintImage::floodFill(
  const int x, const int y, const RgbaB& color, const int tolerance)
{
  if (!bounds().contains(x, y))
  {
    return {};
  }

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

} // namespace tb::paint
