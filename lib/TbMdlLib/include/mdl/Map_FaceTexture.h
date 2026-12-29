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

#include "base/Result.h"

#include "kd/reflection_decl.h"

#include "vm/vec.h"

#include <string>
#include <vector>

namespace tb::mdl
{
class BrushFace;
class BrushFaceHandle;
class Map;

/**
 * The part of a texture that a face shows, in pixels of the texture. The texture repeats
 * endlessly, so the part can start outside of the texture and can be larger than it.
 */
struct FaceTextureArea
{
  static constexpr int MaxSize = 4096;

  int x;
  int y;
  int width;
  int height;

  kdl_reflect_decl(FaceTextureArea, x, y, width, height);
};

/** The corners of the face in pixels of the texture, which repeats endlessly. */
std::vector<vm::vec2d> faceTextureVertices(const BrushFace& face);

/** Returns an error if the part is too large to become a texture of its own. */
Result<FaceTextureArea> faceTextureArea(const BrushFace& face);

/**
 * Assigns a material whose texture contains only the given part of the face's current
 * texture, and moves it so that the face looks the same as before. This is one undo step
 * and keeps the selection.
 */
bool setFaceTexture(
  Map& map,
  const BrushFaceHandle& face,
  const std::string& materialName,
  const FaceTextureArea& area);

} // namespace tb::mdl
