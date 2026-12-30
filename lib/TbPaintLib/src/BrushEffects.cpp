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

#include "paint/BrushEffects.h"

#include "paint/ColorRamp.h"

#include "kd/contracts.h"

#include <array>
#include <cmath>
#include <memory>
#include <optional>
#include <utility>

namespace tb::paint
{
namespace
{

/** Spreads similar values over the whole range, like the end of MurmurHash3. */
uint32_t scramble(uint32_t value)
{
  value ^= value >> 16;
  value *= 0x85ebca6b;
  value ^= value >> 13;
  value *= 0xc2b2ae35;
  value ^= value >> 16;
  return value;
}

} // namespace

PixelEffect makeNoise(std::vector<RgbaB> colors, const int density, const uint32_t seed)
{
  contract_pre(!colors.empty());

  return [choices = std::move(colors), density, seed](
           const int x, const int y, const RgbaB&) -> std::optional<RgbaB> {
    const auto random = scramble(scramble(scramble(seed) ^ uint32_t(x)) ^ uint32_t(y));
    if (random % 1000 >= uint32_t(density) * 10)
    {
      return std::nullopt;
    }
    return choices[scramble(random) % choices.size()];
  };
}

PixelEffect makeShading(std::vector<RgbaB> ramp, const bool lighter)
{
  return [shades = std::move(ramp), lighter](
           int, int, const RgbaB& before) -> std::optional<RgbaB> {
    return shadeColor(before, shades, lighter);
  };
}

PixelEffect makeBlur(PaintImage image, const bool wrap)
{
  // The function is copied, but the image doesn't have to be
  auto shared = std::make_shared<const PaintImage>(std::move(image));
  return [source = std::move(shared), wrap](
           const int x, const int y, const RgbaB&) -> std::optional<RgbaB> {
    constexpr auto Weights = std::array{1.0, 4.0, 6.0, 4.0, 1.0};
    constexpr auto Radius = 2;

    auto weights = 0.0;
    auto alpha = 0.0;
    auto red = 0.0;
    auto green = 0.0;
    auto blue = 0.0;
    for (auto dy = -Radius; dy <= Radius; ++dy)
    {
      for (auto dx = -Radius; dx <= Radius; ++dx)
      {
        const auto sourceX = wrap ? wrapPosition(x + dx, source->width()) : x + dx;
        const auto sourceY = wrap ? wrapPosition(y + dy, source->height()) : y + dy;
        if (source->bounds().contains(sourceX, sourceY))
        {
          const auto color = source->pixel(sourceX, sourceY);
          const auto weight = Weights[size_t(dx + Radius)] * Weights[size_t(dy + Radius)];
          // Transparent pixels have no colour to add
          const auto colorWeight = weight * color.get<ColorChannel::a>();
          weights += weight;
          alpha += colorWeight;
          red += colorWeight * color.get<ColorChannel::r>();
          green += colorWeight * color.get<ColorChannel::g>();
          blue += colorWeight * color.get<ColorChannel::b>();
        }
      }
    }

    const auto resultAlpha = std::lround(alpha / weights);
    if (resultAlpha == 0)
    {
      return RgbaB{0, 0, 0, 0};
    }
    return RgbaB{
      uint8_t(std::lround(red / alpha)),
      uint8_t(std::lround(green / alpha)),
      uint8_t(std::lround(blue / alpha)),
      uint8_t(resultAlpha)};
  };
}

} // namespace tb::paint
