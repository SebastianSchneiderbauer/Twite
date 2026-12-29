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

#include <QString>

#include "base/Result.h"
#include "paint/PaintImage.h"

#include <filesystem>
#include <string>

class QMimeData;

namespace tb::ui
{

struct NamedImage
{
  /** Usable as the name of a texture. */
  std::string name;
  paint::PaintImage image;
};

/** The image files that can be read, for a file dialog. */
QString imageFileFilter();

Result<NamedImage> readImage(const std::filesystem::path& path);

/** Whether something that was dropped or copied is a single image or image file. */
bool hasImage(const QMimeData& mimeData);

/** Must only be called if there is an image. */
Result<NamedImage> readImage(const QMimeData& mimeData);

} // namespace tb::ui
