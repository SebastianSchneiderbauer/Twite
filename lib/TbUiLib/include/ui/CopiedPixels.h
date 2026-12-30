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

#include "paint/PaintSelection.h"

#include <memory>
#include <optional>

class QMimeData;

namespace tb::ui
{

/** Other programs get an image, and Twite also gets the shape and the position. */
std::unique_ptr<QMimeData> createMimeData(const paint::CopiedPixels& pixels);

/** Whether the data was created by the function above, maybe in another window. */
bool hasCopiedPixels(const QMimeData& mimeData);

/** Returns nothing if there are no pixels, or if the data is broken. */
std::optional<paint::CopiedPixels> readCopiedPixels(const QMimeData& mimeData);

} // namespace tb::ui
