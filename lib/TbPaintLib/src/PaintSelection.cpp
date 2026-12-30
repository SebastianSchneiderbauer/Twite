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

#include "paint/PaintSelection.h"

#include "paint/PaintDocument.h"

#include "kd/contracts.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <numbers>
#include <utility>

namespace tb::paint
{
namespace
{

const auto Transparent = RgbaB{0, 0, 0, 0};

// Hides rounding errors where an edge lies exactly between two pixels
constexpr auto Epsilon = 1e-6;

double toRadians(const double degrees)
{
  return degrees * std::numbers::pi / 180.0;
}

/** The given position relative to the unrotated shape's center. */
std::pair<double, double> toLocal(
  const SelectionShape& shape, const double x, const double y)
{
  const auto cos = std::cos(toRadians(shape.angle));
  const auto sin = std::sin(toRadians(shape.angle));
  const auto offsetX = x - shape.centerX;
  const auto offsetY = y - shape.centerY;
  return {offsetX * cos + offsetY * sin, offsetY * cos - offsetX * sin};
}

/** Creates an image by asking for the source position of each pixel. */
template <typename F>
PaintImage remap(const PaintImage& source, const int width, const int height, const F& f)
{
  auto result = PaintImage{width, height};
  for (auto y = 0; y < height; ++y)
  {
    for (auto x = 0; x < width; ++x)
    {
      const auto [sourceX, sourceY] = f(x, y);
      if (source.bounds().contains(sourceX, sourceY))
      {
        result.setPixel(x, y, source.pixel(sourceX, sourceY));
      }
    }
  }
  return result;
}

/** Stretches and rotates the pixels, so that the result fills the shape's bounds. */
PaintImage render(const PaintImage& pixels, const SelectionShape& shape)
{
  const auto bounds = shape.bounds();
  return remap(pixels, bounds.width, bounds.height, [&](const int x, const int y) {
    const auto [localX, localY] = toLocal(shape, bounds.x + x + 0.5, bounds.y + y + 0.5);
    return std::pair{
      int(std::floor((localX / shape.width + 0.5) * pixels.width() + Epsilon)),
      int(std::floor((localY / shape.height + 0.5) * pixels.height() + Epsilon))};
  });
}

/** The pixels of the mask after stretching and rotating them like render does it. */
PaintMask renderMask(const PaintMask& mask, const SelectionShape& shape)
{
  const auto bounds = shape.bounds();
  const auto [x, y, width, height] = mask.bounds();
  if (shape.angle == 0.0 && bounds.width == width && bounds.height == height)
  {
    return mask.translated(bounds.x - x, bounds.y - y);
  }
  if (shape.angle == 0.0 && mask.isRect())
  {
    return PaintMask{bounds};
  }
  return PaintMask{bounds, [&](const int pixelX, const int pixelY) {
                     const auto [localX, localY] =
                       toLocal(shape, pixelX + 0.5, pixelY + 0.5);
                     return mask.contains(
                       int(std::floor((localX / shape.width + 0.5) * width + Epsilon)),
                       int(std::floor((localY / shape.height + 0.5) * height + Epsilon)));
                   }};
}

/** Creates a mask by asking for the source position of each pixel. */
template <typename F>
PaintMask remap(const PaintMask& source, const int width, const int height, const F& f)
{
  return source.isRect()
           ? PaintMask{{0, 0, width, height}}
           : PaintMask{{0, 0, width, height}, [&](const int x, const int y) {
                         const auto [sourceX, sourceY] = f(x, y);
                         return source.contains(sourceX, sourceY);
                       }};
}

PaintRect clear(PaintImage& image, const PaintMask& mask, const bool wrap)
{
  const auto pixels = clampMask(mask, image.bounds(), wrap);
  const auto& bounds = pixels.bounds();
  if (pixels.isRect())
  {
    return image.fillRect(bounds, Transparent);
  }
  for (auto y = bounds.y; y < bounds.y + bounds.height; ++y)
  {
    for (auto x = bounds.x; x < bounds.x + bounds.width; ++x)
    {
      if (pixels.contains(x, y))
      {
        image.setPixel(x, y, Transparent);
      }
    }
  }
  return bounds;
}

} // namespace

SelectionShape::SelectionShape(const PaintRect& rect)
  : centerX{rect.x + rect.width / 2.0}
  , centerY{rect.y + rect.height / 2.0}
  , width{rect.width}
  , height{rect.height}
{
}

bool SelectionShape::empty() const
{
  return width <= 0 || height <= 0;
}

PaintRect SelectionShape::bounds() const
{
  if (empty())
  {
    return {};
  }

  const auto cos = std::abs(std::cos(toRadians(angle)));
  const auto sin = std::abs(std::sin(toRadians(angle)));
  const auto extentX = (width * cos + height * sin) / 2.0 - Epsilon;
  const auto extentY = (width * sin + height * cos) / 2.0 - Epsilon;
  const auto left = int(std::floor(centerX - extentX));
  const auto top = int(std::floor(centerY - extentY));
  return {
    left,
    top,
    int(std::ceil(centerX + extentX)) - left,
    int(std::ceil(centerY + extentY)) - top};
}

bool SelectionShape::contains(const int x, const int y) const
{
  const auto [localX, localY] = toLocal(*this, x + 0.5, y + 0.5);
  return std::abs(localX) < width / 2.0 && std::abs(localY) < height / 2.0;
}

PaintRect PaintSelection::rect() const
{
  return m_shape.bounds();
}

const SelectionShape& PaintSelection::shape() const
{
  return m_shape;
}

const PaintMask& PaintSelection::mask() const
{
  return m_mask;
}

bool PaintSelection::isBox() const
{
  return m_floating ? m_floating->shown.mask.isRect() : m_mask.isRect();
}

bool PaintSelection::contains(
  const int x, const int y, const PaintRect& bounds, const bool wrap) const
{
  if (!wrap || m_mask.empty())
  {
    return m_mask.contains(x, y);
  }

  // A large selection can cover several copies of the pixel
  const auto& rect = m_mask.bounds();
  for (auto copyY = rect.y + wrapPosition(y - rect.y, bounds.height);
       copyY < rect.y + rect.height;
       copyY += bounds.height)
  {
    for (auto copyX = rect.x + wrapPosition(x - rect.x, bounds.width);
         copyX < rect.x + rect.width;
         copyX += bounds.width)
    {
      if (m_mask.contains(copyX, copyY))
      {
        return true;
      }
    }
  }
  return false;
}

void PaintSelection::select(const PaintRect& rect)
{
  select(PaintMask{rect});
}

void PaintSelection::select(const PaintMask& mask)
{
  release();
  m_mask = mask;
  m_shape = SelectionShape{mask.bounds()};
}

void PaintSelection::release()
{
  if (m_floating)
  {
    // The pixels can't be rotated back anymore
    m_floating = std::nullopt;
    m_shape = SelectionShape{m_mask.bounds()};
  }
}

std::optional<CopiedPixels> PaintSelection::copy(
  const PaintImage& image, const bool wrap) const
{
  if (m_floating)
  {
    // Without what is below them
    const auto& bounds = m_mask.bounds();
    const auto shapeBounds = m_shape.bounds();
    if (bounds.empty())
    {
      return std::nullopt;
    }
    auto rendered = render(*m_floating->shown.pixels, m_shape);
    return CopiedPixels{
      PaintImage{
        bounds.width,
        bounds.height,
        rendered.pixels(
          {bounds.x - shapeBounds.x,
           bounds.y - shapeBounds.y,
           bounds.width,
           bounds.height})},
      m_mask.translated(-bounds.x, -bounds.y),
      bounds.x,
      bounds.y};
  }
  return selectedPixels(image, wrap);
}

PaintRect PaintSelection::paste(
  PaintDocument& document, const CopiedPixels& pixels, const bool wrap)
{
  contract_pre(pixels.mask.bounds() == pixels.image.bounds());

  release();
  return document.draw([&](auto& image) {
    const auto state = State{
      SelectionShape{{pixels.x, pixels.y, pixels.image.width(), pixels.image.height()}},
      std::make_shared<PaintImage>(pixels.image),
      pixels.mask};
    m_floating = Floating{image, wrap, {state}, 0, state};
    setCurrentState(0);
    return image.drawImage(pixels.image, pixels.x, pixels.y, wrap);
  });
}

PaintRect PaintSelection::move(
  PaintDocument& document, const int x, const int y, const bool wrap)
{
  return change(document, wrap, [&](auto state) {
    state.shape.centerX += x;
    state.shape.centerY += y;
    return state;
  });
}

PaintRect PaintSelection::reshape(
  PaintDocument& document, const SelectionShape& shape, const bool wrap)
{
  return change(document, wrap, [&](auto state) {
    state.shape = shape;
    state.shape.width = std::clamp(shape.width, 1, SelectionShape::MaxSize);
    state.shape.height = std::clamp(shape.height, 1, SelectionShape::MaxSize);
    if (state.shape.angle == 0.0)
    {
      // Without a rotation, the edges lie between two pixels
      const auto align = [](const double center, const int size) {
        return std::round(center - size / 2.0) + size / 2.0;
      };
      state.shape.centerX = align(state.shape.centerX, state.shape.width);
      state.shape.centerY = align(state.shape.centerY, state.shape.height);
    }
    return state;
  });
}

PaintRect PaintSelection::turn(
  PaintDocument& document, const bool clockwise, const bool wrap)
{
  return change(document, wrap, [&](auto state) {
    const auto old = state.pixels;
    const auto source = [&](const int x, const int y) {
      return clockwise ? std::pair{y, old->height() - 1 - x}
                       : std::pair{old->width() - 1 - y, x};
    };
    state.pixels =
      std::make_shared<PaintImage>(remap(*old, old->height(), old->width(), source));
    state.mask = remap(state.mask, old->height(), old->width(), source);

    auto& shape = state.shape;
    std::swap(shape.width, shape.height);
    if (shape.angle == 0.0)
    {
      // Stay on whole pixels, and return to the same place after another turn
      const auto align = [&](const double center, const int size) {
        const auto start = center - size / 2.0;
        return (shape.width > shape.height ? std::ceil(start) : std::floor(start))
               + size / 2.0;
      };
      shape.centerX = align(shape.centerX, shape.width);
      shape.centerY = align(shape.centerY, shape.height);
    }
    return state;
  });
}

PaintRect PaintSelection::flip(
  PaintDocument& document, const bool horizontally, const bool wrap)
{
  return change(document, wrap, [&](auto state) {
    const auto old = state.pixels;
    const auto source = [&](const int x, const int y) {
      return horizontally ? std::pair{old->width() - 1 - x, y}
                          : std::pair{x, old->height() - 1 - y};
    };
    state.pixels =
      std::make_shared<PaintImage>(remap(*old, old->width(), old->height(), source));
    state.mask = remap(state.mask, old->width(), old->height(), source);
    state.shape.angle = state.shape.angle == 0.0 ? 0.0 : -state.shape.angle;
    return state;
  });
}

void PaintSelection::finishMove(const bool isUndoStep)
{
  if (!m_floating)
  {
    return;
  }

  auto& states = m_floating->states;
  if (isUndoStep)
  {
    states.resize(m_floating->current + 1);
    states.push_back(m_floating->shown);
    ++m_floating->current;
  }
  else
  {
    // Moving transparent pixels changes nothing that can be undone
    states[m_floating->current] = m_floating->shown;
  }
}

void PaintSelection::cancelMove()
{
  if (m_floating)
  {
    setCurrentState(m_floating->current);
  }
}

bool PaintSelection::undoMove()
{
  if (m_floating && m_floating->current > 0)
  {
    setCurrentState(m_floating->current - 1);
    return true;
  }
  release();
  return false;
}

bool PaintSelection::redoMove()
{
  if (m_floating && m_floating->current + 1 < m_floating->states.size())
  {
    setCurrentState(m_floating->current + 1);
    return true;
  }
  release();
  return false;
}

PaintRect PaintSelection::erase(PaintDocument& document, const bool wrap)
{
  const auto changed = document.draw([&](auto& image) {
    return m_floating
             ? image.copyFrom(m_floating->background, m_shape.bounds(), m_floating->wrap)
             : clear(image, m_mask, wrap);
  });
  release();
  return changed;
}

PaintRect PaintSelection::change(
  PaintDocument& document,
  const bool wrap,
  const std::function<State(const State&)>& change)
{
  contract_pre(!m_shape.empty());

  return document.redraw([&](auto& image) {
    if (!m_floating)
    {
      auto selected = selectedPixels(image, wrap);
      if (!selected)
      {
        return PaintRect{};
      }

      auto background = image;
      clear(background, selected->mask.translated(selected->x, selected->y), wrap);
      const auto state = State{
        SelectionShape{
          {selected->x, selected->y, selected->image.width(), selected->image.height()}},
        std::make_shared<PaintImage>(std::move(selected->image)),
        std::move(selected->mask)};
      m_floating = Floating{std::move(background), wrap, {state}, 0, state};
    }

    const auto& start = m_floating->states[m_floating->current];
    auto& shown = m_floating->shown;
    shown = change(start);
    if (wrap)
    {
      const auto bounds = shown.shape.bounds();
      shown.shape.centerX += wrapPosition(bounds.x, image.width()) - bounds.x;
      shown.shape.centerY += wrapPosition(bounds.y, image.height()) - bounds.y;
    }
    m_shape = shown.shape;
    m_mask = renderMask(shown.mask, m_shape);

    const auto bounds = m_shape.bounds();
    const auto isPlain = m_shape.angle == 0.0 && bounds.width == shown.pixels->width()
                         && bounds.height == shown.pixels->height();
    const auto restored =
      image.copyFrom(m_floating->background, start.shape.bounds(), wrap);
    return merge(
      restored,
      isPlain
        ? image.drawImage(*shown.pixels, bounds.x, bounds.y, wrap)
        : image.drawImage(render(*shown.pixels, m_shape), bounds.x, bounds.y, wrap));
  });
}

void PaintSelection::setCurrentState(const size_t index)
{
  m_floating->current = index;
  m_floating->shown = m_floating->states[index];
  m_shape = m_floating->shown.shape;
  m_mask = renderMask(m_floating->shown.mask, m_shape);
}

std::optional<CopiedPixels> PaintSelection::selectedPixels(
  const PaintImage& image, const bool wrap) const
{
  // The selection can cross the edges of a repeated image, but not contain pixels twice
  const auto& maskBounds = m_mask.bounds();
  const auto mask =
    wrap && maskBounds.width <= image.width() && maskBounds.height <= image.height()
      ? m_mask
      : clampMask(m_mask, image.bounds(), wrap);
  if (mask.empty())
  {
    return std::nullopt;
  }

  const auto [left, top, width, height] = mask.bounds();
  auto pixels = PaintImage{width, height};
  for (auto y = 0; y < height; ++y)
  {
    for (auto x = 0; x < width; ++x)
    {
      if (mask.contains(left + x, top + y))
      {
        pixels.setPixel(
          x,
          y,
          image.pixel(
            wrapPosition(left + x, image.width()),
            wrapPosition(top + y, image.height())));
      }
    }
  }
  return CopiedPixels{std::move(pixels), mask.translated(-left, -top), left, top};
}

} // namespace tb::paint
