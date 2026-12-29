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

#include "paint/PaintPalette.h"

#include "kd/contracts.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <map>
#include <tuple>

namespace tb::paint
{
namespace
{

using Channels = std::array<uint8_t, 3>;

struct WeightedColor
{
  Channels channels;
  size_t count;
};

std::vector<WeightedColor> countColors(const std::span<const unsigned char> pixels)
{
  auto colors = std::vector<Channels>{};
  colors.reserve(pixels.size() / 4);
  for (size_t i = 0; i + 3 < pixels.size(); i += 4)
  {
    if (pixels[i + 3] > 0)
    {
      colors.push_back({pixels[i], pixels[i + 1], pixels[i + 2]});
    }
  }
  std::ranges::sort(colors);

  auto result = std::vector<WeightedColor>{};
  for (const auto& color : colors)
  {
    if (result.empty() || result.back().channels != color)
    {
      result.push_back({color, 0});
    }
    ++result.back().count;
  }
  return result;
}

WeightedColor average(const std::span<const WeightedColor> colors)
{
  auto sums = std::array<size_t, 3>{};
  auto count = size_t(0);
  for (const auto& color : colors)
  {
    count += color.count;
    for (size_t i = 0; i < sums.size(); ++i)
    {
      sums[i] += color.channels[i] * color.count;
    }
  }

  auto result = WeightedColor{{}, count};
  for (size_t i = 0; i < sums.size(); ++i)
  {
    result.channels[i] = uint8_t((sums[i] + count / 2) / count);
  }
  return result;
}

/** Leaves at most 32 values per channel, so that a photo doesn't take long to reduce. */
std::vector<WeightedColor> mergeNeighbours(const std::vector<WeightedColor>& colors)
{
  auto buckets = std::map<Channels, std::vector<WeightedColor>>{};
  for (const auto& color : colors)
  {
    const auto [red, green, blue] = color.channels;
    buckets[{uint8_t(red / 8), uint8_t(green / 8), uint8_t(blue / 8)}].push_back(color);
  }

  auto result = std::vector<WeightedColor>{};
  result.reserve(buckets.size());
  for (const auto& [key, bucket] : buckets)
  {
    result.push_back(average(bucket));
  }
  return result;
}

/** Returns the channel in which the given colours differ the most, and by how much. */
std::tuple<int, size_t> widestChannel(const std::span<const WeightedColor> colors)
{
  auto result = std::tuple{0, size_t(0)};
  for (size_t i = 0; i < 3; ++i)
  {
    const auto [min, max] = std::ranges::minmax(
      colors, {}, [&](const auto& color) { return color.channels[i]; });
    result = std::max(result, std::tuple{max.channels[i] - min.channels[i], i});
  }
  return result;
}

/** Halves the group with the widest range of colours until there are enough groups. */
std::vector<WeightedColor> medianCut(
  std::vector<WeightedColor> colors, const size_t maxCount)
{
  struct Group
  {
    std::span<WeightedColor> colors;
    int range;
    size_t channel;
  };

  const auto makeGroup = [](const std::span<WeightedColor> groupColors) {
    const auto [range, channel] = widestChannel(groupColors);
    return Group{groupColors, range, channel};
  };

  auto groups = std::vector{makeGroup(colors)};
  while (groups.size() < maxCount)
  {
    auto& group = *std::ranges::max_element(groups, {}, &Group::range);
    if (group.range == 0)
    {
      break;
    }

    std::ranges::sort(group.colors, {}, [&](const auto& color) {
      return std::tuple{color.channels[group.channel], color.channels};
    });

    auto total = size_t(0);
    for (const auto& color : group.colors)
    {
      total += color.count;
    }

    auto split = size_t(0);
    for (auto count = size_t(0); split < group.colors.size() - 1 && count * 2 < total;
         ++split)
    {
      count += group.colors[split].count;
    }

    // Neither half can be empty because the range isn't zero
    const auto upper = group.colors.subspan(split);
    group = makeGroup(group.colors.first(split));
    groups.push_back(makeGroup(upper));
  }

  auto result = std::vector<WeightedColor>{};
  for (const auto& group : groups)
  {
    result.push_back(average(group.colors));
  }
  return result;
}

/** Greys have the hue 0, the other colours are divided into twelve hues. */
int hue(const Channels& channels)
{
  const auto [red, green, blue] = channels;
  const auto max = std::max({red, green, blue});
  const auto range = max - std::min({red, green, blue});
  if (range * 8 <= max)
  {
    return 0;
  }

  const auto sector = max == red     ? double(green - blue) / range
                      : max == green ? 2.0 + double(blue - red) / range
                                     : 4.0 + double(red - green) / range;

  // Starts half a step early so that a pure red isn't torn apart
  return int(sector * 2.0 + 12.5) % 12 + 1;
}

int lightness(const Channels& channels)
{
  return channels[0] * 299 + channels[1] * 587 + channels[2] * 114;
}

} // namespace

std::vector<RgbaB> makePalette(
  const std::span<const unsigned char> pixels, const size_t maxCount)
{
  contract_pre(maxCount > 0);

  auto colors = countColors(pixels);
  if (colors.size() > maxCount)
  {
    colors = medianCut(mergeNeighbours(colors), maxCount);
  }

  std::ranges::sort(colors, {}, [](const auto& color) {
    return std::tuple{hue(color.channels), lightness(color.channels), color.channels};
  });

  // Merged groups can have the same average
  const auto duplicates = std::ranges::unique(colors, {}, &WeightedColor::channels);
  colors.erase(duplicates.begin(), duplicates.end());

  auto result = std::vector<RgbaB>{};
  result.reserve(colors.size());
  for (const auto& [channels, count] : colors)
  {
    result.emplace_back(channels[0], channels[1], channels[2], uint8_t(255));
  }
  return result;
}

} // namespace tb::paint
