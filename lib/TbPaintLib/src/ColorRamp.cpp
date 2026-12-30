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

#include "paint/ColorRamp.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace tb::paint
{
namespace
{

// How much a colour changes if it isn't in the ramp
constexpr auto LightnessStep = 0.05;
constexpr auto HueStep = 3.0;

constexpr auto SuggestedLightness = 0.25;
constexpr auto SuggestedHueShift = 20.0;

// The hues of daylight and of the sky, which is what lights the shadows
constexpr auto LightHue = 100.0;
constexpr auto DarkHue = 270.0;

/** A colour in the OKLab space, in which equal distances look equally large. */
struct Lab
{
  double l;
  double a;
  double b;
};

double toLinear(const uint8_t value)
{
  const auto v = value / 255.0;
  return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4);
}

double fromLinear(const double value)
{
  return value <= 0.0031308 ? value * 12.92 : 1.055 * std::pow(value, 1.0 / 2.4) - 0.055;
}

Lab toLab(const RgbaB& color)
{
  const auto r = toLinear(color.get<ColorChannel::r>());
  const auto g = toLinear(color.get<ColorChannel::g>());
  const auto b = toLinear(color.get<ColorChannel::b>());
  const auto l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
  const auto m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
  const auto s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
  return {
    0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s,
    1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s,
    0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s};
}

std::array<double, 3> toLinearRgb(const Lab& lab)
{
  const auto cube = [](const double value) { return value * value * value; };
  const auto l = cube(lab.l + 0.3963377774 * lab.a + 0.2158037573 * lab.b);
  const auto m = cube(lab.l - 0.1055613458 * lab.a - 0.0638541728 * lab.b);
  const auto s = cube(lab.l - 0.0894841775 * lab.a - 1.2914855480 * lab.b);
  return {
    4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s,
    -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
    -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s};
}

/** Colours that a screen can't show become less colourful, but keep their lightness. */
RgbaB toRgb(Lab lab)
{
  lab.l = std::clamp(lab.l, 0.0, 1.0);
  const auto isValid = [](const auto& rgb) {
    return std::ranges::all_of(
      rgb, [](const auto value) { return value >= -0.0005 && value <= 1.0005; });
  };

  auto rgb = toLinearRgb(lab);
  if (!isValid(rgb))
  {
    auto low = 0.0;
    auto high = 1.0;
    for (auto i = 0; i < 12; ++i)
    {
      const auto middle = (low + high) / 2.0;
      const auto isLow = isValid(toLinearRgb({lab.l, lab.a * middle, lab.b * middle}));
      (isLow ? low : high) = middle;
    }
    rgb = toLinearRgb({lab.l, lab.a * low, lab.b * low});
  }

  const auto channel = [](const double value) {
    return uint8_t(std::lround(255.0 * fromLinear(std::clamp(value, 0.0, 1.0))));
  };
  return RgbaB{channel(rgb[0]), channel(rgb[1]), channel(rgb[2]), 255};
}

Lab turnHue(const Lab& lab, const double degrees)
{
  const auto angle = degrees * std::numbers::pi / 180.0;
  return {
    lab.l,
    lab.a * std::cos(angle) - lab.b * std::sin(angle),
    lab.a * std::sin(angle) + lab.b * std::cos(angle)};
}

/** Turns the hue towards another one, but not beyond it. */
Lab turnTowards(const Lab& lab, const double hue, const double maxDegrees)
{
  const auto current = std::atan2(lab.b, lab.a) * 180.0 / std::numbers::pi;
  const auto distance = std::remainder(hue - current, 360.0);
  return turnHue(lab, std::clamp(distance, -maxDegrees, maxDegrees));
}

Lab shade(Lab lab, const double lightness, const double hueShift)
{
  lab = turnTowards(lab, lightness > 0.0 ? LightHue : DarkHue, hueShift);
  lab.l += lightness;
  return lab;
}

bool isSameColor(const RgbaB& lhs, const RgbaB& rhs)
{
  return lhs.get<ColorChannel::r>() == rhs.get<ColorChannel::r>()
         && lhs.get<ColorChannel::g>() == rhs.get<ColorChannel::g>()
         && lhs.get<ColorChannel::b>() == rhs.get<ColorChannel::b>();
}

RgbaB withAlpha(const RgbaB& color, const uint8_t alpha)
{
  return RgbaB{
    color.get<ColorChannel::r>(),
    color.get<ColorChannel::g>(),
    color.get<ColorChannel::b>(),
    alpha};
}

} // namespace

std::vector<RgbaB> makeRamp(const RampSettings& settings)
{
  const auto count =
    std::clamp(settings.count, RampSettings::MinCount, RampSettings::MaxCount);
  const auto hueShift =
    std::clamp(settings.hueShift, -RampSettings::MaxHueShift, RampSettings::MaxHueShift);
  const auto from = toLab(settings.from);
  const auto to = toLab(settings.to);

  auto result = std::vector<RgbaB>{};
  result.push_back(withAlpha(settings.from, 255));
  for (auto i = 1; i < count - 1; ++i)
  {
    const auto amount = double(i) / double(count - 1);
    const auto mixed = Lab{
      std::lerp(from.l, to.l, amount),
      std::lerp(from.a, to.a, amount),
      std::lerp(from.b, to.b, amount)};
    result.push_back(
      toRgb(turnHue(mixed, hueShift * std::sin(amount * std::numbers::pi))));
  }
  result.push_back(withAlpha(settings.to, 255));
  return result;
}

std::pair<RgbaB, RgbaB> suggestRampEnds(const RgbaB& color)
{
  const auto lab = toLab(color);
  return {
    toRgb(shade(lab, -SuggestedLightness, SuggestedHueShift)),
    toRgb(shade(lab, SuggestedLightness, SuggestedHueShift))};
}

RgbaB shadeColor(const RgbaB& color, const std::vector<RgbaB>& ramp, const bool lighter)
{
  const auto alpha = color.get<ColorChannel::a>();
  if (alpha == 0)
  {
    return color;
  }

  const auto it = std::ranges::find_if(
    ramp, [&](const auto& other) { return isSameColor(color, other); });
  if (it == ramp.end())
  {
    return withAlpha(
      toRgb(shade(toLab(color), lighter ? LightnessStep : -LightnessStep, HueStep)),
      alpha);
  }

  // The user can choose the lighter end first. Neighbours can be equal if both ends are
  // similar.
  const auto step = (toLab(ramp.front()).l <= toLab(ramp.back()).l) == lighter ? 1 : -1;
  for (auto i = it - ramp.begin() + step; i >= 0 && i < std::ssize(ramp); i += step)
  {
    if (!isSameColor(color, ramp[size_t(i)]))
    {
      return withAlpha(ramp[size_t(i)], alpha);
    }
  }
  return color;
}

} // namespace tb::paint
