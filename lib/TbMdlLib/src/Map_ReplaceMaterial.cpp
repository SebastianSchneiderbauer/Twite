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

#include "mdl/Map_ReplaceMaterial.h"

#include "mdl/BrushFace.h"
#include "mdl/BrushFaceHandle.h"
#include "mdl/Map.h"
#include "mdl/Map_Brushes.h"
#include "mdl/Map_Selection.h"
#include "mdl/NodeQueries.h"
#include "mdl/PushSelection.h"
#include "mdl/Transaction.h"
#include "mdl/UpdateBrushFaceAttributes.h" // IWYU pragma: keep
#include "mdl/WorldNode.h"                 // IWYU pragma: keep

#include "kd/ranges/to.h"
#include "kd/string_compare.h"

#include <ranges>

namespace tb::mdl
{
namespace
{

auto filterFaces(
  const std::vector<BrushFaceHandle>& faces, const std::string& materialName)
{
  return faces | std::views::filter([&](const auto& handle) {
           return kdl::ci::str_is_equal(handle.face().materialName(), materialName);
         })
         | kdl::ranges::to<std::vector>();
}

} // namespace

std::vector<BrushFaceHandle> facesWithMaterial(Map& map, const std::string& materialName)
{
  return filterFaces(collectBrushFaces({&map.worldNode()}), materialName);
}

std::vector<BrushFaceHandle> selectedFacesWithMaterial(
  const Map& map, const std::string& materialName)
{
  return filterFaces(map.selection().allBrushFaces(), materialName);
}

bool replaceMaterial(
  Map& map, const std::vector<BrushFaceHandle>& faces, const std::string& materialName)
{
  if (faces.empty())
  {
    return true;
  }

  auto transaction = Transaction{map, "Replace Material"};
  auto success = false;
  {
    // Restores the selection as a part of the transaction
    const auto pushSelection = PushSelection{map};

    deselectAll(map);
    // This selects only one group of a link set, and the others are updated from it
    selectBrushFaces(map, faces);
    success = setBrushFaceAttributes(map, {.materialName = materialName});
  }

  if (!success)
  {
    transaction.cancel();
    return false;
  }
  return transaction.commit();
}

} // namespace tb::mdl
