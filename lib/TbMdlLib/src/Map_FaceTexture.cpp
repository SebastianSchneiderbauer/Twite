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

#include "mdl/Map_FaceTexture.h"

#include "mdl/BrushFace.h"
#include "mdl/BrushFaceHandle.h"
#include "mdl/Map.h"
#include "mdl/Map_Brushes.h"
#include "mdl/Map_Selection.h"
#include "mdl/PushSelection.h"
#include "mdl/Transaction.h"
#include "mdl/UpdateBrushFaceAttributes.h" // IWYU pragma: keep
#include "mdl/UvAttributes.h"
#include "mdl/UvCoordSystem.h"

#include "kd/contracts.h"
#include "kd/reflection_impl.h"

#include "vm/vec.h"

#include <fmt/format.h>

#include <algorithm>
#include <cmath>
#include <limits>

namespace tb::mdl
{
namespace
{

// The coordinates are single precision, so an edge that lies between two pixels can be
// off by this much
constexpr auto Tolerance = 0.01;

} // namespace

kdl_reflect_impl(FaceTextureArea);

std::vector<vm::vec2d> faceTextureVertices(const BrushFace& face)
{
  auto result = std::vector<vm::vec2d>{};
  for (const auto& position : face.vertexPositions())
  {
    result.emplace_back(face.uvCoordSystem().uvCoords(position, vm::vec2f{1, 1}));
  }
  return result;
}

Result<FaceTextureArea> faceTextureArea(const BrushFace& face)
{
  if (!face.uvAttributes().valid())
  {
    return Error{"The alignment of the face is not valid."};
  }

  auto minU = std::numeric_limits<double>::max();
  auto minV = minU;
  auto maxU = std::numeric_limits<double>::lowest();
  auto maxV = maxU;
  for (const auto& uv : faceTextureVertices(face))
  {
    minU = std::min(minU, uv.x());
    minV = std::min(minV, uv.y());
    maxU = std::max(maxU, uv.x());
    maxV = std::max(maxV, uv.y());
  }

  const auto left = std::floor(minU + Tolerance);
  const auto top = std::floor(minV + Tolerance);
  const auto width = std::ceil(maxU - Tolerance) - left;
  const auto height = std::ceil(maxV - Tolerance) - top;

  // Also refuses values that aren't numbers
  if (!(width >= 1.0 && height >= 1.0))
  {
    return Error{"The face does not show any pixels of the texture."};
  }
  if (width > FaceTextureArea::MaxSize || height > FaceTextureArea::MaxSize)
  {
    return Error{fmt::format(
      "The face shows {:.0f} x {:.0f} pixels, but a texture can have at most {} x {}.",
      width,
      height,
      FaceTextureArea::MaxSize,
      FaceTextureArea::MaxSize)};
  }

  constexpr auto maxPosition = double(std::numeric_limits<int>::max() / 2);
  if (std::abs(left) > maxPosition || std::abs(top) > maxPosition)
  {
    return Error{"The offset of the face is too large."};
  }
  return FaceTextureArea{int(left), int(top), int(width), int(height)};
}

bool setFaceTexture(
  Map& map,
  const BrushFaceHandle& face,
  const std::string& materialName,
  const FaceTextureArea& area)
{
  contract_pre(area.width > 0 && area.height > 0);

  // The offset counts in pixels, whatever the scale and the rotation are. It's reduced
  // with the size of the new texture, which the face doesn't have yet.
  const auto offset = modOffset(
    face.face().uvAttributes().offset - vm::vec2f{float(area.x), float(area.y)},
    vm::vec2f{float(area.width), float(area.height)});

  auto transaction = Transaction{map, "Fork Face Texture"};
  auto success = false;
  {
    // Restores the selection as a part of the transaction
    const auto pushSelection = PushSelection{map};

    deselectAll(map);
    selectBrushFaces(map, {face});
    success = setBrushFaceAttributes(
      map,
      {.materialName = materialName,
       .xOffset = SetValue{offset.x()},
       .yOffset = SetValue{offset.y()}});
  }

  if (!success)
  {
    transaction.cancel();
    return false;
  }
  return transaction.commit();
}

} // namespace tb::mdl
