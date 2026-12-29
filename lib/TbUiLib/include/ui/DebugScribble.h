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

#pragma once

#include "paint/PaintRect.h"

#include <cstddef>

namespace tb::paint
{
class PaintDocument;
}

namespace tb::ui
{

/**
 * Draws a line across the bottom layer of the given document as one stroke. Different
 * stroke numbers give different positions and colours.
 *
 * Returns the rectangle that was changed.
 */
paint::PaintRect scribble(paint::PaintDocument& document, size_t stroke);

} // namespace tb::ui
