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
#include <vector>

namespace tb::mdl
{
class BrushFaceHandle;
class Map;

/** Returns all faces in the map that have the given material. */
std::vector<BrushFaceHandle> facesWithMaterial(Map& map, const std::string& materialName);

/** Returns the selected faces that have the given material. */
std::vector<BrushFaceHandle> selectedFacesWithMaterial(
  const Map& map, const std::string& materialName);

/**
 * Assigns another material to the given faces in one undo step and keeps the selection.
 *
 * Unlike for other changes to faces, the faces can be in several groups of the same link
 * set, because all of these groups change in the same way.
 */
bool replaceMaterial(
  Map& map, const std::vector<BrushFaceHandle>& faces, const std::string& materialName);

} // namespace tb::mdl
