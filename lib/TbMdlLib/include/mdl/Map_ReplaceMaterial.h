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

#include <string>
#include <utility>
#include <vector>

namespace tb::mdl
{
class BrushFaceHandle;
class Map;
struct UpdateBrushFaceAttributes;

/** Returns all faces in the map that have the given material. */
std::vector<BrushFaceHandle> facesWithMaterial(Map& map, const std::string& materialName);

/** Returns the selected faces that have the given material. */
std::vector<BrushFaceHandle> selectedFacesWithMaterial(
  const Map& map, const std::string& materialName);

/**
 * Changes the attributes of the given faces in one undo step. This doesn't depend on the
 * selection, so it works for hidden and locked faces, too.
 *
 * Unlike for other changes to faces, the faces can be in several groups of the same link
 * set. Only one of these groups is changed then, and the others are updated from it.
 */
bool updateBrushFaces(
  Map& map,
  const std::string& commandName,
  std::vector<std::pair<BrushFaceHandle, UpdateBrushFaceAttributes>> updates);

/** Assigns another material to the given faces, see updateBrushFaces. */
bool replaceMaterial(
  Map& map, const std::vector<BrushFaceHandle>& faces, const std::string& materialName);

} // namespace tb::mdl
