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

#include "base/Logger.h"
#include "mdl/ApplyAndSwap.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushFaceHandle.h"
#include "mdl/BrushNode.h"
#include "mdl/LinkedGroupUtils.h"
#include "mdl/Map.h"
#include "mdl/NodeQueries.h"
#include "mdl/UpdateBrushFaceAttributes.h"
#include "mdl/WorldNode.h" // IWYU pragma: keep

#include "kd/contracts.h"
#include "kd/ranges/to.h"
#include "kd/result.h"
#include "kd/string_compare.h"

#include <algorithm>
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

bool updateBrushFaces(
  Map& map,
  const std::string& commandName,
  std::vector<std::pair<BrushFaceHandle, UpdateBrushFaceAttributes>> updates)
{
  // The other groups of a link set get new nodes, so the selected ones must be changed
  std::ranges::stable_partition(updates, [](const auto& update) {
    return update.first.face().selected() || update.first.node().transitivelySelected();
  });

  const auto faces =
    faceSelectionWithLinkedGroupConstraints(
      map.worldNode(), updates | std::views::keys | kdl::ranges::to<std::vector>())
      .facesToSelect;

  // The faces are a part of the updates in the same order, and are changed one by one
  auto face = faces.begin();
  auto update = updates.begin();
  return applyAndSwap(map, commandName, faces, [&](auto& brushFace) {
    update = std::ranges::find(
      update, updates.end(), *face, [](const auto& u) { return u.first; });
    contract_assert(update != updates.end());

    ++face;
    return evaluate(update->second, brushFace) | kdl::if_error([&](const auto& e) {
             map.logger().error() << "Could not set face attributes: " << e.msg;
           })
           | kdl::is_success();
  });
}

bool replaceMaterial(
  Map& map, const std::vector<BrushFaceHandle>& faces, const std::string& materialName)
{
  return updateBrushFaces(
    map,
    "Replace Material",
    faces | std::views::transform([&](const auto& face) {
      return std::pair{face, UpdateBrushFaceAttributes{.materialName = materialName}};
    }) | kdl::ranges::to<std::vector>());
}

} // namespace tb::mdl
