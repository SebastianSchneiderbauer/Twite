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
#include "mdl/BrushBuilder.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushFaceHandle.h"
#include "mdl/BrushNode.h"
#include "mdl/Map.h"
#include "mdl/MapFixture.h"
#include "mdl/Map_FaceTexture.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_Selection.h"
#include "mdl/UvAttributes.h"
#include "mdl/UvCoordSystem.h"

#include "kd/result.h"

#include <cmath>
#include <memory>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace tb::mdl
{
namespace
{

/** The position of each vertex in the texture, in pixels. */
std::vector<vm::vec2f> pixelCoords(const BrushFace& face)
{
  auto result = std::vector<vm::vec2f>{};
  for (const auto& position : face.vertexPositions())
  {
    result.push_back(face.uvCoordSystem().uvCoords(position, vm::vec2f{1, 1}));
  }
  return result;
}

double distanceToMultiple(const double value, const int size)
{
  return std::abs(value - std::round(value / size) * size);
}

} // namespace

TEST_CASE("Map_FaceTexture")
{
  const auto mapFormat = GENERATE(MapFormat::Standard, MapFormat::Valve);
  CAPTURE(mapFormat);

  auto fixture = MapFixture{};
  auto& map = fixture.create({.mapFormat = mapFormat});
  const auto builder = BrushBuilder{mapFormat, map.worldBounds()};

  const auto addBrush = [&](const std::vector<vm::vec3d>& points) {
    return addNode(
      map,
      parentForNodes(map),
      std::make_unique<BrushNode>(builder.createBrush(points, "wall") | kdl::value()));
  };
  // 48 wide, 16 deep, 32 high
  auto* boxNode = addBrush(
    {{8, 0, 0},
     {56, 0, 0},
     {8, 16, 0},
     {56, 16, 0},
     {8, 0, 32},
     {56, 0, 32},
     {8, 16, 32},
     {56, 16, 32}});
  auto* wedgeNode =
    addBrush({{0, 0, 0}, {40, 0, 0}, {0, 16, 0}, {40, 16, 0}, {0, 0, 24}, {0, 16, 24}});

  const auto setAttributes =
    [](BrushNode& node, const size_t index, const UvAttributes& uvAttributes) {
      auto brush = node.brush();
      REQUIRE(brush.face(index).setUvAttributes(uvAttributes).is_success());
      node.setBrush(std::move(brush));
    };

  SECTION("the area is the size of the face")
  {
    const auto front = boxNode->brush().findFace(vm::vec3d{0, -1, 0});
    REQUIRE(front != std::nullopt);

    setAttributes(*boxNode, *front, {});
    auto area = faceTextureArea(boxNode->brush().face(*front)) | kdl::value();
    CHECK(area.width == 48);
    CHECK(area.height == 32);

    setAttributes(*boxNode, *front, {.scale = {2, 0.5f}});
    area = faceTextureArea(boxNode->brush().face(*front)) | kdl::value();
    CHECK(area.width == 24);
    CHECK(area.height == 64);

    // A pixel that is only partly visible counts
    setAttributes(*boxNode, *front, {.offset = {0.5f, 0}});
    area = faceTextureArea(boxNode->brush().face(*front)) | kdl::value();
    CHECK(area.width == 49);
    CHECK(area.height == 32);

    setAttributes(*boxNode, *front, {.scale = {0.01f, 1}});
    CHECK(faceTextureArea(boxNode->brush().face(*front)).is_error());

    setAttributes(*boxNode, *front, {.scale = {0, 1}});
    CHECK(faceTextureArea(boxNode->brush().face(*front)).is_error());
  }

  SECTION("the face looks the same with the new texture")
  {
    const auto uvAttributes = GENERATE(
      UvAttributes{},
      UvAttributes{.offset = {13, -70}},
      UvAttributes{.offset = {0.25f, 1000.5f}, .scale = {0.5f, 2}},
      UvAttributes{.offset = {5, 6}, .scale = {-1, 1}},
      UvAttributes{.offset = {5, 6}, .scale = {-0.5f, -1.5f}, .rotation = 90},
      UvAttributes{.offset = {-3, 9}, .rotation = 33});
    CAPTURE(uvAttributes);

    for (auto* node : {boxNode, wedgeNode})
    {
      for (size_t i = 0; i < node->brush().faceCount(); ++i)
      {
        CAPTURE(i);
        setAttributes(*node, i, uvAttributes);
        const auto before = pixelCoords(node->brush().face(i));
        const auto attributesBefore = node->brush().face(i).uvAttributes();
        const auto area = faceTextureArea(node->brush().face(i)) | kdl::value();

        for (const auto& uv : before)
        {
          CHECK(uv.x() >= float(area.x) - 0.02f);
          CHECK(uv.y() >= float(area.y) - 0.02f);
          CHECK(uv.x() <= float(area.x + area.width) + 0.02f);
          CHECK(uv.y() <= float(area.y + area.height) + 0.02f);
        }

        REQUIRE(setFaceTexture(map, {*node, i}, "wall_2", area));
        const auto& face = node->brush().face(i);
        CHECK(face.materialName() == "wall_2");
        CHECK(face.uvAttributes().scale == attributesBefore.scale);
        CHECK(face.uvAttributes().rotation == attributesBefore.rotation);

        const auto after = pixelCoords(face);
        REQUIRE(after.size() == before.size());
        for (size_t j = 0; j < after.size(); ++j)
        {
          const auto offsetX = double(after[j].x()) - (double(before[j].x()) - area.x);
          const auto offsetY = double(after[j].y()) - (double(before[j].y()) - area.y);
          CHECK(distanceToMultiple(offsetX, area.width) < 0.01);
          CHECK(distanceToMultiple(offsetY, area.height) < 0.01);
        }
      }
    }
  }

  SECTION("is one undo step and keeps the selection")
  {
    selectBrushFaces(map, {{*boxNode, 0}});
    const auto before = boxNode->brush();
    const auto area = faceTextureArea(before.face(0)) | kdl::value();

    REQUIRE(setFaceTexture(map, {*boxNode, 0}, "wall_2", area));
    CHECK(boxNode->brush().face(0).materialName() == "wall_2");
    CHECK(boxNode->brush().face(1).materialName() == "wall");
    CHECK(map.selection().brushFaces == std::vector<BrushFaceHandle>{{*boxNode, 0}});

    map.undoCommand();
    CHECK(boxNode->brush() == before);
    CHECK(map.selection().brushFaces == std::vector<BrushFaceHandle>{{*boxNode, 0}});
  }
}

} // namespace tb::mdl
