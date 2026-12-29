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

#include "paint/PaintDocument.h"

#include "kd/contracts.h"
#include "kd/overload.h"

#include <algorithm>
#include <utility>

namespace tb::paint
{

PaintLayer::PaintLayer(
  std::string name, PaintImage image, const bool visible, const uint8_t opacity)
  : m_name{std::move(name)}
  , m_visible{visible}
  , m_opacity{opacity}
  , m_image{std::make_shared<PaintImage>(std::move(image))}
{
}

const std::string& PaintLayer::name() const
{
  return m_name;
}

bool PaintLayer::visible() const
{
  return m_visible;
}

uint8_t PaintLayer::opacity() const
{
  return m_opacity;
}

const PaintImage& PaintLayer::image() const
{
  return *m_image;
}

PaintDocument::PaintDocument(PaintImage image, std::string layerName)
  : m_width{image.width()}
  , m_height{image.height()}
{
  m_layers.push_back(PaintLayer{std::move(layerName), std::move(image)});
}

PaintDocument::PaintDocument(std::vector<PaintLayer> layers)
  : m_layers{std::move(layers)}
{
  contract_pre(!m_layers.empty());

  m_width = m_layers.front().image().width();
  m_height = m_layers.front().image().height();
  contract_pre(std::ranges::all_of(m_layers, [&](const auto& layer) {
    return layer.image().bounds() == bounds();
  }));
}

int PaintDocument::width() const
{
  return m_width;
}

int PaintDocument::height() const
{
  return m_height;
}

PaintRect PaintDocument::bounds() const
{
  return {0, 0, m_width, m_height};
}

const std::vector<PaintLayer>& PaintDocument::layers() const
{
  return m_layers;
}

PaintRect PaintDocument::addLayer(const size_t index, std::string name)
{
  contract_pre(index <= m_layers.size());

  auto layers = m_layers;
  layers.insert(
    layers.begin() + std::ptrdiff_t(index),
    PaintLayer{std::move(name), PaintImage{m_width, m_height}});
  return changeLayers(std::move(layers));
}

PaintRect PaintDocument::removeLayer(const size_t index)
{
  contract_pre(index < m_layers.size());
  contract_pre(m_layers.size() > 1);

  auto layers = m_layers;
  layers.erase(layers.begin() + std::ptrdiff_t(index));
  return changeLayers(std::move(layers));
}

PaintRect PaintDocument::moveLayer(const size_t index, const size_t newIndex)
{
  contract_pre(index < m_layers.size());
  contract_pre(newIndex < m_layers.size());

  if (index == newIndex)
  {
    return {};
  }

  auto layers = m_layers;
  const auto from = layers.begin() + std::ptrdiff_t(index);
  const auto to = layers.begin() + std::ptrdiff_t(newIndex);
  if (index < newIndex)
  {
    std::rotate(from, from + 1, to + 1);
  }
  else
  {
    std::rotate(to, from, from + 1);
  }
  return changeLayers(std::move(layers));
}

PaintRect PaintDocument::mergeLayerDown(const size_t index)
{
  contract_pre(index > 0 && index < m_layers.size());

  const auto& upper = m_layers[index];
  const auto& lower = m_layers[index - 1];
  contract_pre(upper.m_visible && lower.m_visible);

  auto pixels = std::vector<unsigned char>(size_t(m_width) * size_t(m_height) * 4);
  lower.m_image->blendOver(pixels, bounds(), lower.m_opacity);
  upper.m_image->blendOver(pixels, bounds(), upper.m_opacity);

  auto layers = m_layers;
  layers[index - 1] = PaintLayer{lower.m_name, PaintImage{m_width, m_height, pixels}};
  layers.erase(layers.begin() + std::ptrdiff_t(index));
  return changeLayers(std::move(layers));
}

PaintRect PaintDocument::setLayerName(const size_t index, std::string name)
{
  contract_pre(index < m_layers.size());

  if (m_layers[index].m_name != name)
  {
    auto layers = m_layers;
    layers[index].m_name = std::move(name);
    changeLayers(std::move(layers));
  }
  return {};
}

PaintRect PaintDocument::setLayerVisible(const size_t index, const bool visible)
{
  contract_pre(index < m_layers.size());

  if (m_layers[index].m_visible == visible)
  {
    return {};
  }

  auto layers = m_layers;
  layers[index].m_visible = visible;
  return changeLayers(std::move(layers));
}

PaintRect PaintDocument::setLayerOpacity(const size_t index, const uint8_t opacity)
{
  contract_pre(index < m_layers.size());

  if (m_layers[index].m_opacity == opacity)
  {
    return {};
  }

  auto layers = m_layers;
  layers[index].m_opacity = opacity;
  return changeLayers(std::move(layers));
}

bool PaintDocument::strokeActive() const
{
  return m_stroke.has_value();
}

void PaintDocument::beginStroke(const size_t layerIndex)
{
  contract_pre(!strokeActive());
  contract_pre(layerIndex < m_layers.size());

  const auto& image = m_layers[layerIndex].m_image;
  m_stroke = Stroke{image, *image, {}};
}

PaintRect PaintDocument::draw(const std::function<PaintRect(PaintImage&)>& draw)
{
  contract_pre(strokeActive());

  const auto changed = draw(*m_stroke->image);
  contract_assert(bounds().contains(changed));

  m_stroke->changed = merge(m_stroke->changed, changed);
  return changed;
}

PaintRect PaintDocument::redraw(const std::function<PaintRect(PaintImage&)>& draw)
{
  contract_pre(strokeActive());

  const auto restored = std::exchange(m_stroke->changed, PaintRect{});
  m_stroke->image->copyFrom(m_stroke->original, restored);
  return merge(restored, this->draw(draw));
}

PaintRect PaintDocument::restorePixel(const int x, const int y)
{
  contract_pre(strokeActive());

  return bounds().contains(x, y)
           ? m_stroke->image->setPixel(x, y, m_stroke->original.pixel(x, y))
           : PaintRect{};
}

bool PaintDocument::endStroke()
{
  contract_pre(strokeActive());

  const auto stroke = *std::exchange(m_stroke, std::nullopt);
  auto before = stroke.original.pixels(stroke.changed);
  auto after = stroke.image->pixels(stroke.changed);
  if (before != after)
  {
    addStep(PixelStep{stroke.image, stroke.changed, std::move(before), std::move(after)});
    return true;
  }
  return false;
}

PaintRect PaintDocument::cancelStroke()
{
  contract_pre(strokeActive());

  const auto stroke = *std::exchange(m_stroke, std::nullopt);
  stroke.image->setPixels(stroke.changed, stroke.original.pixels(stroke.changed));
  return stroke.changed;
}

bool PaintDocument::isModified() const
{
  return strokeActive() || m_savedPosition != m_position;
}

void PaintDocument::markAsSaved()
{
  contract_pre(!strokeActive());

  m_savedPosition = m_position;
}

bool PaintDocument::canUndo() const
{
  return !strokeActive() && m_position > 0;
}

bool PaintDocument::canRedo() const
{
  return !strokeActive() && m_position < m_steps.size();
}

PaintRect PaintDocument::undo()
{
  contract_pre(canUndo());

  --m_position;
  return std::visit(
    kdl::overload(
      [](const PixelStep& step) {
        step.image->setPixels(step.rect, step.before);
        return step.rect;
      },
      [&](const LayerStep& step) {
        m_layers = step.before;
        return bounds();
      }),
    m_steps[m_position]);
}

PaintRect PaintDocument::redo()
{
  contract_pre(canRedo());

  const auto& step = m_steps[m_position++];
  return std::visit(
    kdl::overload(
      [](const PixelStep& pixelStep) {
        pixelStep.image->setPixels(pixelStep.rect, pixelStep.after);
        return pixelStep.rect;
      },
      [&](const LayerStep& layerStep) {
        m_layers = layerStep.after;
        return bounds();
      }),
    step);
}

std::vector<unsigned char> PaintDocument::flatten(const PaintRect& rect) const
{
  contract_pre(bounds().contains(rect));

  auto result = std::vector<unsigned char>(size_t(rect.width) * size_t(rect.height) * 4);
  for (const auto& layer : m_layers)
  {
    if (layer.m_visible)
    {
      layer.m_image->blendOver(result, rect, layer.m_opacity);
    }
  }
  return result;
}

PaintRect PaintDocument::changeLayers(std::vector<PaintLayer> layers)
{
  contract_pre(!strokeActive());

  addStep(LayerStep{m_layers, layers});
  m_layers = std::move(layers);
  return bounds();
}

void PaintDocument::addStep(Step step)
{
  if (m_savedPosition && *m_savedPosition > m_position)
  {
    m_savedPosition = std::nullopt;
  }

  m_steps.erase(m_steps.begin() + std::ptrdiff_t(m_position), m_steps.end());
  m_steps.push_back(std::move(step));
  m_position = m_steps.size();
}

PaintDocument cropRepeated(const PaintDocument& document, const PaintRect& area)
{
  contract_pre(!area.empty());

  auto layers = std::vector<PaintLayer>{};
  for (const auto& layer : document.layers())
  {
    const auto& source = layer.image();
    auto image = PaintImage{area.width, area.height};
    for (auto y = 0; y < area.height; ++y)
    {
      const auto sourceY = wrapPosition(area.y + y, source.height());
      for (auto x = 0; x < area.width; ++x)
      {
        const auto sourceX = wrapPosition(area.x + x, source.width());
        image.setPixel(x, y, source.pixel(sourceX, sourceY));
      }
    }
    layers.emplace_back(layer.name(), std::move(image), layer.visible(), layer.opacity());
  }
  return PaintDocument{std::move(layers)};
}

} // namespace tb::paint
