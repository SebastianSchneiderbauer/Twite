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

#include <iterator>

namespace tb::paint
{
namespace
{

const auto Transparent = RgbaB{0, 0, 0, 0};

} // namespace

const PaintRect& PaintSelection::rect() const
{
  return m_rect;
}

bool PaintSelection::contains(
  const int x, const int y, const PaintRect& bounds, const bool wrap) const
{
  return wrap ? !m_rect.empty() && wrapPosition(x - m_rect.x, bounds.width) < m_rect.width
                  && wrapPosition(y - m_rect.y, bounds.height) < m_rect.height
              : m_rect.contains(x, y);
}

void PaintSelection::select(const PaintRect& rect)
{
  release();
  m_rect = rect;
}

void PaintSelection::release()
{
  m_floating = std::nullopt;
}

PaintRect PaintSelection::move(
  PaintDocument& document, const int x, const int y, const bool wrap)
{
  contract_pre(!m_rect.empty());

  return document.redraw([&](auto& image) {
    if (!m_floating)
    {
      // A selection that isn't moved yet lies within the image
      const auto selected = intersect(m_rect, image.bounds());
      if (selected.empty())
      {
        return PaintRect{};
      }
      m_rect = selected;

      auto background = image;
      background.fillRect(selected, Transparent);
      m_floating = Floating{
        std::move(background),
        PaintImage{selected.width, selected.height, image.pixels(selected)},
        wrap,
        {selected}};
    }

    const auto& start = m_floating->positions[m_floating->current];
    m_rect = {start.x + x, start.y + y, start.width, start.height};
    if (wrap)
    {
      m_rect.x = wrapPosition(m_rect.x, image.width());
      m_rect.y = wrapPosition(m_rect.y, image.height());
    }

    return merge(
      image.copyFrom(m_floating->background, start, wrap),
      image.drawImage(m_floating->pixels, m_rect.x, m_rect.y, wrap));
  });
}

void PaintSelection::finishMove(const bool isUndoStep)
{
  if (!m_floating)
  {
    return;
  }

  auto& positions = m_floating->positions;
  auto& current = m_floating->current;
  if (isUndoStep)
  {
    positions.erase(std::next(positions.begin(), long(current) + 1), positions.end());
    positions.push_back(m_rect);
    ++current;
  }
  else
  {
    // Moving transparent pixels changes nothing that can be undone
    positions[current] = m_rect;
  }
}

void PaintSelection::cancelMove()
{
  if (m_floating)
  {
    m_rect = m_floating->positions[m_floating->current];
  }
}

bool PaintSelection::undoMove()
{
  if (m_floating && m_floating->current > 0)
  {
    m_rect = m_floating->positions[--m_floating->current];
    return true;
  }
  release();
  return false;
}

bool PaintSelection::redoMove()
{
  if (m_floating && m_floating->current + 1 < m_floating->positions.size())
  {
    m_rect = m_floating->positions[++m_floating->current];
    return true;
  }
  release();
  return false;
}

PaintRect PaintSelection::erase(PaintDocument& document)
{
  const auto changed = document.draw([&](auto& image) {
    return m_floating ? image.copyFrom(m_floating->background, m_rect, m_floating->wrap)
                      : image.fillRect(m_rect, Transparent);
  });
  release();
  return changed;
}

} // namespace tb::paint
