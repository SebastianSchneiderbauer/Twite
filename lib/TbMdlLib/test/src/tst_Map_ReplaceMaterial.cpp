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

#include "mdl/Brush.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushFaceHandle.h"
#include "mdl/BrushNode.h"
#include "mdl/GroupNode.h"
#include "mdl/Map.h"
#include "mdl/MapFixture.h"
#include "mdl/Map_Groups.h"
#include "mdl/Map_NodeLocking.h"
#include "mdl/Map_NodeVisibility.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_ReplaceMaterial.h"
#include "mdl/Map_Selection.h"
#include "mdl/TestFactory.h"
#include "mdl/UpdateBrushFaceAttributes.h"

#include "kd/ranges/to.h"

#include <ranges>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::mdl
{

TEST_CASE("Map_ReplaceMaterial")
{
  auto fixture = MapFixture{};
  auto& map = fixture.create();

  auto* wallNode = addNode(map, parentForNodes(map), createBrushNode(map, "wall"));
  auto* floorNode = addNode(map, parentForNodes(map), createBrushNode(map, "floor"));

  SECTION("finds faces regardless of case")
  {
    CHECK(facesWithMaterial(map, "WALL").size() == 6);
    CHECK(facesWithMaterial(map, "missing").empty());
    CHECK(selectedFacesWithMaterial(map, "wall").empty());

    selectBrushFaces(map, {{*wallNode, 0}, {*floorNode, 0}});
    CHECK(selectedFacesWithMaterial(map, "Wall").size() == 1);

    deselectAll(map);
    selectNodes(map, {wallNode});
    CHECK(selectedFacesWithMaterial(map, "wall").size() == 6);
  }

  SECTION("replaces the material in one step and keeps the selection")
  {
    selectNodes(map, {floorNode});

    CHECK(replaceMaterial(map, facesWithMaterial(map, "wall"), "wall_2"));
    CHECK(facesWithMaterial(map, "wall").empty());
    CHECK(facesWithMaterial(map, "wall_2").size() == 6);
    CHECK(facesWithMaterial(map, "floor").size() == 6);
    CHECK(map.selection().nodes == std::vector<Node*>{floorNode});

    map.undoCommand();
    CHECK(facesWithMaterial(map, "wall").size() == 6);
    CHECK(map.selection().nodes == std::vector<Node*>{floorNode});
  }

  SECTION("replaces the material in all groups of a link set")
  {
    selectNodes(map, {wallNode});
    REQUIRE(groupSelectedNodes(map, "group") != nullptr);
    REQUIRE(createLinkedDuplicate(map) != nullptr);
    deselectAll(map);
    REQUIRE(facesWithMaterial(map, "wall").size() == 12);

    CHECK(replaceMaterial(map, facesWithMaterial(map, "wall"), "wall_2"));
    CHECK(facesWithMaterial(map, "wall").empty());
    CHECK(facesWithMaterial(map, "wall_2").size() == 12);

    // The selection must survive, whichever group is in front
    for (auto* node :
         facesWithMaterial(map, "wall_2") | std::views::filter([](const auto& f) {
           return f.faceIndex() == 0;
         }) | std::views::transform([](const auto& f) {
           return f.node().containingGroup();
         }) | kdl::ranges::to<std::vector>())
    {
      deselectAll(map);
      selectNodes(map, {node});
      const auto name = facesWithMaterial(map, "wall").empty() ? "wall" : "wall_2";
      const auto oldName = name == std::string{"wall"} ? "wall_2" : "wall";
      CHECK(replaceMaterial(map, facesWithMaterial(map, oldName), name));
      CHECK(facesWithMaterial(map, name).size() == 12);
      CHECK(map.selection().nodes == std::vector<Node*>{node});
      CHECK(selectedFacesWithMaterial(map, name).size() == 6);
    }
  }

  SECTION("replaces the material of hidden and locked faces")
  {
    hideNodes(map, {wallNode});
    lockNodes(map, {floorNode});
    CHECK(replaceMaterial(map, facesWithMaterial(map, "wall"), "wall_2"));
    CHECK(facesWithMaterial(map, "wall_2").size() == 6);
    CHECK(replaceMaterial(map, facesWithMaterial(map, "floor"), "wall_2"));
    CHECK(facesWithMaterial(map, "wall_2").size() == 12);
    CHECK(wallNode->hidden());
    CHECK(floorNode->locked());
  }

  SECTION("changes every face in its own way")
  {
    CHECK(updateBrushFaces(
      map,
      "Update",
      {
        {{*wallNode, 1}, {.materialName = "a", .xOffset = SetValue{3.0f}}},
        {{*floorNode, 0}, {.materialName = "b"}},
        {{*wallNode, 0}, {.materialName = "c"}},
      }));
    CHECK(wallNode->brush().face(0).materialName() == "c");
    CHECK(wallNode->brush().face(1).materialName() == "a");
    CHECK(wallNode->brush().face(1).uvAttributes().offset.x() == 3.0f);
    CHECK(floorNode->brush().face(0).materialName() == "b");
    CHECK(updateBrushFaces(map, "Update", {}));
  }
}

} // namespace tb::mdl
