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

bool PaintSelection::contains(
  const int x, const int y, const PaintRect& bounds, const bool wrap) const
{
  if (!wrap)
  {
    return m_shape.contains(x, y);
  }

  // A large selection can cover several copies of the pixel
  const auto rect = m_shape.bounds();
  for (auto copyY = rect.y + wrapPosition(y - rect.y, bounds.height);
       copyY < rect.y + rect.height;
       copyY += bounds.height)
  {
    for (auto copyX = rect.x + wrapPosition(x - rect.x, bounds.width);
         copyX < rect.x + rect.width;
         copyX += bounds.width)
    {
      if (m_shape.contains(copyX, copyY))
      {
        return true;
      }
    }
  }
  return false;
}

void PaintSelection::select(const PaintRect& rect)
{
  release();
  m_shape = SelectionShape{rect};
}

void PaintSelection::release()
{
  m_floating = std::nullopt;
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
    const auto& old = *state.pixels;
    state.pixels = std::make_shared<PaintImage>(
      remap(old, old.height(), old.width(), [&](const int x, const int y) {
        return clockwise ? std::pair{y, old.height() - 1 - x}
                         : std::pair{old.width() - 1 - y, x};
      }));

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
    const auto& old = *state.pixels;
    state.pixels = std::make_shared<PaintImage>(
      remap(old, old.width(), old.height(), [&](const int x, const int y) {
        return horizontally ? std::pair{old.width() - 1 - x, y}
                            : std::pair{x, old.height() - 1 - y};
      }));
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

PaintRect PaintSelection::erase(PaintDocument& document)
{
  const auto rect = m_shape.bounds();
  const auto changed = document.draw([&](auto& image) {
    return m_floating ? image.copyFrom(m_floating->background, rect, m_floating->wrap)
                      : image.fillRect(rect, Transparent);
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
      // A selection that hasn't changed yet lies within the image
      const auto selected = intersect(m_shape.bounds(), image.bounds());
      if (selected.empty())
      {
        return PaintRect{};
      }

      const auto state = State{
        SelectionShape{selected},
        std::make_shared<PaintImage>(
          selected.width, selected.height, image.pixels(selected))};
      auto background = image;
      background.fillRect(selected, Transparent);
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
}

} // namespace tb::paint
