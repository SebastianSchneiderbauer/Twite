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

#include "paint/ImportImage.h"

#include "paint/PaintPalette.h"

#include "kd/contracts.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>

namespace tb::paint
{
namespace
{

constexpr auto Channels = size_t(4);

/** The pixels that make up one pixel of the result, along one axis. */
struct Weights
{
  int first;
  std::vector<float> weights;
};

std::vector<Weights> makeWeights(const int sourceSize, const int size, const bool smooth)
{
  const auto scale = double(sourceSize) / double(size);

  auto result = std::vector<Weights>{};
  result.reserve(size_t(size));
  for (auto i = 0; i < size; ++i)
  {
    if (!smooth)
    {
      const auto source = int((double(i) + 0.5) * scale);
      result.push_back({std::min(source, sourceSize - 1), {1.0f}});
    }
    else if (scale > 1.0)
    {
      // The average of the covered pixels
      const auto begin = double(i) * scale;
      const auto end = std::min(begin + scale, double(sourceSize));
      auto weights = Weights{int(begin), {}};
      for (auto j = weights.first; j < sourceSize && double(j) < end; ++j)
      {
        const auto covered = std::min(end, double(j + 1)) - std::max(begin, double(j));
        weights.weights.push_back(float(covered / scale));
      }
      result.push_back(std::move(weights));
    }
    else
    {
      // Between the centers of the two closest pixels
      const auto center =
        std::clamp((double(i) + 0.5) * scale - 0.5, 0.0, double(sourceSize - 1));
      const auto first = std::min(int(center), std::max(sourceSize - 2, 0));
      const auto fraction = float(center - double(first));
      result.push_back(
        sourceSize == 1 ? Weights{0, {1.0f}}
                        : Weights{first, {1.0f - fraction, fraction}});
    }
  }
  return result;
}

std::vector<unsigned char> resize(
  const std::vector<unsigned char>& pixels,
  const int sourceWidth,
  const int sourceHeight,
  const int width,
  const int height,
  const bool smooth)
{
  if (sourceWidth == width && sourceHeight == height)
  {
    return pixels;
  }

  const auto columns = makeWeights(sourceWidth, width, smooth);
  const auto rows = makeWeights(sourceHeight, height, smooth);

  // Transparent pixels must not add their colour, so the colours are multiplied with
  // alpha
  auto resizedRows =
    std::vector<float>(size_t(width) * size_t(sourceHeight) * Channels, 0.0f);
  for (auto y = 0; y < sourceHeight; ++y)
  {
    const auto* source = pixels.data() + size_t(y) * size_t(sourceWidth) * Channels;
    auto* target = resizedRows.data() + size_t(y) * size_t(width) * Channels;
    for (const auto& [first, weights] : columns)
    {
      const auto* pixel = source + size_t(first) * Channels;
      for (const auto weight : weights)
      {
        const auto alpha = float(pixel[3]) * weight;
        target[0] += float(pixel[0]) * alpha;
        target[1] += float(pixel[1]) * alpha;
        target[2] += float(pixel[2]) * alpha;
        target[3] += alpha;
        pixel += Channels;
      }
      target += Channels;
    }
  }

  auto result = std::vector<unsigned char>(size_t(width) * size_t(height) * Channels, 0);
  const auto rowSize = size_t(width) * Channels;
  auto sums = std::vector<float>(rowSize);
  for (auto y = 0; y < height; ++y)
  {
    const auto& [first, weights] = rows[size_t(y)];
    std::ranges::fill(sums, 0.0f);
    for (size_t i = 0; i < weights.size(); ++i)
    {
      const auto* source = resizedRows.data() + (size_t(first) + i) * rowSize;
      for (size_t j = 0; j < rowSize; ++j)
      {
        sums[j] += source[j] * weights[i];
      }
    }

    auto* target = result.data() + size_t(y) * rowSize;
    for (size_t j = 0; j < rowSize; j += Channels)
    {
      const auto alpha = sums[j + 3];
      if (alpha >= 0.5f)
      {
        for (size_t k = 0; k < 3; ++k)
        {
          target[j + k] = uint8_t(std::clamp(std::lround(sums[j + k] / alpha), 0l, 255l));
        }
        target[j + 3] = uint8_t(std::clamp(std::lround(alpha), 0l, 255l));
      }
    }
  }
  return result;
}

using Color = std::array<int, 3>;

/** Finds the most similar colour in a palette. */
class ColorMatcher
{
private:
  static constexpr auto CellSize = 16;
  static constexpr auto CellCount = 256 / CellSize;

  // The eye is the most sensitive to green
  static constexpr auto ChannelWeights = std::array{2, 4, 3};

  std::vector<Color> m_colors;

  // The colours that can be the most similar ones to a colour within a cell
  std::vector<std::vector<size_t>> m_candidates;

public:
  explicit ColorMatcher(const std::vector<RgbaB>& palette)
    : m_candidates(size_t(CellCount * CellCount * CellCount))
  {
    m_colors.reserve(palette.size());
    for (const auto& color : palette)
    {
      m_colors.push_back(
        {color.get<ColorChannel::r>(),
         color.get<ColorChannel::g>(),
         color.get<ColorChannel::b>()});
    }
  }

  const Color& color(const size_t index) const { return m_colors[index]; }

  size_t find(const Color& color)
  {
    const auto cell =
      Color{color[0] / CellSize, color[1] / CellSize, color[2] / CellSize};
    auto& candidates =
      m_candidates[size_t((cell[0] * CellCount + cell[1]) * CellCount + cell[2])];
    if (candidates.empty())
    {
      candidates = findCandidates(cell);
    }

    auto result = candidates.front();
    auto minDistance = std::numeric_limits<int>::max();
    for (const auto candidate : candidates)
    {
      auto distance = 0;
      for (size_t i = 0; i < color.size(); ++i)
      {
        const auto difference = color[i] - m_colors[candidate][i];
        distance += ChannelWeights[i] * difference * difference;
      }
      if (distance < minDistance)
      {
        minDistance = distance;
        result = candidate;
      }
    }
    return result;
  }

private:
  std::vector<size_t> findCandidates(const Color& cell) const
  {
    auto nearest = std::vector<int>{};
    nearest.reserve(m_colors.size());
    auto limit = std::numeric_limits<int>::max();
    for (const auto& color : m_colors)
    {
      auto min = 0;
      auto max = 0;
      for (size_t i = 0; i < color.size(); ++i)
      {
        const auto low = cell[i] * CellSize - color[i];
        const auto high = low + CellSize - 1;
        const auto closest = low > 0 ? low : high < 0 ? high : 0;
        const auto farthest = std::max(std::abs(low), std::abs(high));
        min += ChannelWeights[i] * closest * closest;
        max += ChannelWeights[i] * farthest * farthest;
      }
      nearest.push_back(min);
      limit = std::min(limit, max);
    }

    auto result = std::vector<size_t>{};
    for (size_t i = 0; i < nearest.size(); ++i)
    {
      if (nearest[i] <= limit)
      {
        result.push_back(i);
      }
    }
    return result;
  }
};

Color clamped(const Color& color)
{
  return {
    std::clamp(color[0], 0, 255),
    std::clamp(color[1], 0, 255),
    std::clamp(color[2], 0, 255)};
}

Color readColor(const unsigned char* pixel)
{
  return {pixel[0], pixel[1], pixel[2]};
}

void writeColor(unsigned char* pixel, const Color& color)
{
  for (size_t i = 0; i < color.size(); ++i)
  {
    pixel[i] = uint8_t(color[i]);
  }
}

void replaceColors(const std::span<unsigned char> pixels, ColorMatcher& matcher)
{
  for (size_t i = 0; i < pixels.size(); i += Channels)
  {
    if (pixels[i + 3] > 0)
    {
      auto* pixel = pixels.data() + i;
      writeColor(pixel, matcher.color(matcher.find(readColor(pixel))));
    }
  }
}

/**
 * Finds a group of palette colours for every pixel whose average is as close as possible
 * to the pixel's colour. The position of the pixel decides which of them it gets, so
 * colours from the palette stay the way they are.
 */
void ditherPattern(
  const std::span<unsigned char> pixels, const int width, ColorMatcher& matcher)
{
  constexpr auto PatternSize = 4;
  constexpr auto Pattern = std::array<size_t, PatternSize * PatternSize>{
    0, 8, 2, 10, 12, 4, 14, 6, 3, 11, 1, 9, 15, 7, 13, 5};

  const auto lightness = [&](const auto index) {
    const auto& color = matcher.color(index);
    return color[0] * 299 + color[1] * 587 + color[2] * 114;
  };

  auto group = std::array<size_t, Pattern.size()>{};
  auto groupColor = Color{-1, -1, -1};
  for (size_t i = 0; i < pixels.size(); i += Channels)
  {
    if (pixels[i + 3] == 0)
    {
      continue;
    }

    auto* pixel = pixels.data() + i;
    if (const auto color = readColor(pixel); color != groupColor)
    {
      groupColor = color;
      auto error = Color{0, 0, 0};
      for (auto& index : group)
      {
        index = matcher.find(
          clamped({color[0] + error[0], color[1] + error[1], color[2] + error[2]}));
        for (size_t j = 0; j < error.size(); ++j)
        {
          error[j] += color[j] - matcher.color(index)[j];
        }
      }
      std::ranges::sort(group, {}, lightness);
    }

    const auto x = i / Channels % size_t(width);
    const auto y = i / Channels / size_t(width);
    const auto position = y % PatternSize * PatternSize + x % PatternSize;
    writeColor(pixel, matcher.color(group[Pattern[position]]));
  }
}

/** The method of Floyd and Steinberg. */
void ditherDiffusion(
  const std::span<unsigned char> pixels, const int width, ColorMatcher& matcher)
{
  // One more on both sides, so that the edges need no special case
  const auto rowSize = size_t(width) + 2;
  auto errors = std::vector<std::array<float, 3>>(rowSize, {0.0f, 0.0f, 0.0f});
  auto nextErrors = errors;

  for (size_t row = 0; row < pixels.size(); row += size_t(width) * Channels)
  {
    for (size_t x = 1; x <= size_t(width); ++x)
    {
      auto* pixel = pixels.data() + row + (x - 1) * Channels;
      if (pixel[3] == 0)
      {
        continue;
      }

      auto wanted = std::array<float, 3>{};
      for (size_t i = 0; i < wanted.size(); ++i)
      {
        wanted[i] = std::clamp(float(pixel[i]) + errors[x][i], 0.0f, 255.0f);
      }

      const auto& color = matcher.color(matcher.find(
        {int(std::lround(wanted[0])),
         int(std::lround(wanted[1])),
         int(std::lround(wanted[2]))}));
      writeColor(pixel, color);
      for (size_t i = 0; i < wanted.size(); ++i)
      {
        const auto error = (wanted[i] - float(color[i])) / 16.0f;
        errors[x + 1][i] += error * 7.0f;
        nextErrors[x - 1][i] += error * 3.0f;
        nextErrors[x][i] += error * 5.0f;
        nextErrors[x + 1][i] += error;
      }
    }
    std::swap(errors, nextErrors);
    std::ranges::fill(nextErrors, std::array{0.0f, 0.0f, 0.0f});
  }
}

void reduceColors(
  std::vector<unsigned char>& pixels, const int width, const ImportOptions& options)
{
  for (size_t i = 0; i < pixels.size(); i += Channels)
  {
    if (pixels[i + 3] < 128)
    {
      std::fill_n(pixels.data() + i, Channels, uint8_t(0));
    }
    else
    {
      pixels[i + 3] = 255;
    }
  }

  const auto palette =
    options.palette.empty() ? makePalette(pixels, options.maxColors) : options.palette;
  if (palette.empty())
  {
    // All pixels are transparent
    return;
  }

  auto matcher = ColorMatcher{palette};
  switch (options.dithering)
  {
  case Dithering::None:
    replaceColors(pixels, matcher);
    break;
  case Dithering::Pattern:
    ditherPattern(pixels, width, matcher);
    break;
  case Dithering::Diffusion:
    ditherDiffusion(pixels, width, matcher);
    break;
  }
}

} // namespace

PaintRect importedRect(const int width, const int height, const ImportOptions& options)
{
  contract_pre(width > 0 && height > 0);
  contract_pre(options.width > 0 && options.height > 0);

  if (!options.crop)
  {
    return {0, 0, width, height};
  }

  const auto scale = std::min(
    double(width) / double(options.width), double(height) / double(options.height));
  const auto croppedSize = [&](const int size, const int fullSize) {
    return std::clamp(int(std::lround(double(size) * scale)), 1, fullSize);
  };
  const auto position = [](const double center, const int size, const int fullSize) {
    return std::clamp(
      int(std::lround(center * double(fullSize) - double(size) / 2.0)),
      0,
      fullSize - size);
  };

  const auto croppedWidth = croppedSize(options.width, width);
  const auto croppedHeight = croppedSize(options.height, height);
  return {
    position(options.centerX, croppedWidth, width),
    position(options.centerY, croppedHeight, height),
    croppedWidth,
    croppedHeight};
}

PaintImage importImage(const PaintImage& image, const ImportOptions& options)
{
  const auto rect = importedRect(image.width(), image.height(), options);
  auto pixels = resize(
    image.pixels(rect),
    rect.width,
    rect.height,
    options.width,
    options.height,
    options.smooth);
  if (!options.palette.empty() || options.maxColors > 0)
  {
    reduceColors(pixels, options.width, options);
  }
  return PaintImage{options.width, options.height, pixels};
}

} // namespace tb::paint
