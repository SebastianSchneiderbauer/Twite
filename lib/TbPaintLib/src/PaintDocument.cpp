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
  , m_images{std::make_shared<PaintImage>(std::move(image))}
{
}

PaintLayer::PaintLayer(
  std::string name,
  std::vector<PaintImage> frames,
  const bool visible,
  const uint8_t opacity)
  : m_name{std::move(name)}
  , m_visible{visible}
  , m_opacity{opacity}
{
  contract_pre(!frames.empty());

  for (auto& frame : frames)
  {
    m_images.push_back(std::make_shared<PaintImage>(std::move(frame)));
  }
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

const PaintImage& PaintLayer::image(const size_t frame) const
{
  contract_pre(frame < m_images.size());

  return *m_images[frame];
}

size_t PaintLayer::frameCount() const
{
  return m_images.size();
}

PaintDocument::PaintDocument(PaintImage image, std::string layerName)
  : m_width{image.width()}
  , m_height{image.height()}
{
  m_layers.push_back(PaintLayer{std::move(layerName), std::move(image)});
}

PaintDocument::PaintDocument(
  std::vector<PaintLayer> layers, std::optional<AnimationSettings> animation)
  : m_layers{std::move(layers)}
  , m_animation{std::move(animation)}
{
  contract_pre(!m_layers.empty());

  m_width = m_layers.front().image().width();
  m_height = m_layers.front().image().height();
  contract_pre(m_animation || frameCount() == 1);
  contract_pre(std::ranges::all_of(m_layers, [&](const auto& layer) {
    return layer.frameCount() == frameCount()
           && std::ranges::all_of(layer.m_images, [&](const auto& image) {
                return image->bounds() == bounds();
              });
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
    PaintLayer{
      std::move(name), std::vector(frameCount(), PaintImage{m_width, m_height})});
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

  auto frames = std::vector<PaintImage>{};
  for (size_t i = 0; i < frameCount(); ++i)
  {
    auto pixels = std::vector<unsigned char>(size_t(m_width) * size_t(m_height) * 4);
    lower.m_images[i]->blendOver(pixels, bounds(), lower.m_opacity);
    upper.m_images[i]->blendOver(pixels, bounds(), upper.m_opacity);
    frames.emplace_back(m_width, m_height, pixels);
  }

  auto layers = m_layers;
  layers[index - 1] = PaintLayer{lower.m_name, std::move(frames)};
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

PaintRect PaintDocument::resize(const PaintRect& area)
{
  contract_pre(!area.empty());

  if (area == bounds())
  {
    return {};
  }

  // The undo history needs the old images, so they must not be changed
  const auto kept = intersect(area, bounds());
  auto layers = m_layers;
  for (auto& layer : layers)
  {
    for (auto& image : layer.m_images)
    {
      auto resized = std::make_shared<PaintImage>(area.width, area.height);
      if (!kept.empty())
      {
        resized->setPixels(
          {kept.x - area.x, kept.y - area.y, kept.width, kept.height},
          image->pixels(kept));
      }
      image = std::move(resized);
    }
  }
  return changeLayers(std::move(layers));
}

size_t PaintDocument::frameCount() const
{
  return m_layers.front().frameCount();
}

const std::optional<AnimationSettings>& PaintDocument::animation() const
{
  return m_animation;
}

PaintRect PaintDocument::setAnimation(const AnimationSettings& animation)
{
  if (m_animation != animation)
  {
    changeLayers(m_layers, animation);
  }
  return {};
}

PaintRect PaintDocument::removeAnimation()
{
  if (!m_animation)
  {
    return {};
  }

  auto layers = m_layers;
  for (auto& layer : layers)
  {
    layer.m_images.resize(1);
  }
  return changeLayers(std::move(layers), std::nullopt);
}

PaintRect PaintDocument::addFrame(const size_t index)
{
  contract_pre(index <= frameCount());

  return changeFrames([&](auto& images) {
    images.insert(
      images.begin() + std::ptrdiff_t(index),
      std::make_shared<PaintImage>(m_width, m_height));
  });
}

PaintRect PaintDocument::duplicateFrame(const size_t index)
{
  contract_pre(index < frameCount());

  return changeFrames([&](auto& images) {
    images.insert(
      images.begin() + std::ptrdiff_t(index) + 1,
      std::make_shared<PaintImage>(*images[index]));
  });
}

PaintRect PaintDocument::removeFrame(const size_t index)
{
  contract_pre(index < frameCount());
  contract_pre(frameCount() > 1);

  return changeFrames(
    [&](auto& images) { images.erase(images.begin() + std::ptrdiff_t(index)); });
}

PaintRect PaintDocument::moveFrame(const size_t index, const size_t newIndex)
{
  contract_pre(index < frameCount());
  contract_pre(newIndex < frameCount());

  if (index == newIndex)
  {
    return {};
  }

  return changeFrames([&](auto& images) {
    auto image = std::move(images[index]);
    images.erase(images.begin() + std::ptrdiff_t(index));
    images.insert(images.begin() + std::ptrdiff_t(newIndex), std::move(image));
  });
}

bool PaintDocument::strokeActive() const
{
  return m_stroke.has_value();
}

void PaintDocument::beginStroke(
  const size_t layerIndex, const size_t frame, std::optional<PaintMask> clip)
{
  contract_pre(!strokeActive());
  contract_pre(layerIndex < m_layers.size());
  contract_pre(frame < frameCount());

  const auto& image = m_layers[layerIndex].m_images[frame];
  m_stroke = Stroke{image, *image, std::move(clip), {}};
}

PaintRect PaintDocument::draw(const std::function<PaintRect(PaintImage&)>& draw)
{
  contract_pre(strokeActive());

  const auto drawn = draw(*m_stroke->image);
  contract_assert(bounds().contains(drawn));

  const auto changed = m_stroke->clip ? restoreClippedPixels(drawn) : drawn;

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
        return setLayers(step.before, step.animationBefore);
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
        return setLayers(layerStep.after, layerStep.animationAfter);
      }),
    step);
}

std::optional<size_t> PaintDocument::undoFrame() const
{
  return canUndo() ? changedFrame(m_steps[m_position - 1]) : std::nullopt;
}

std::optional<size_t> PaintDocument::redoFrame() const
{
  return canRedo() ? changedFrame(m_steps[m_position]) : std::nullopt;
}

std::vector<unsigned char> PaintDocument::flatten(
  const PaintRect& rect, const size_t frame) const
{
  contract_pre(bounds().contains(rect));
  contract_pre(frame < frameCount());

  auto result = std::vector<unsigned char>(size_t(rect.width) * size_t(rect.height) * 4);
  for (const auto& layer : m_layers)
  {
    if (layer.m_visible)
    {
      layer.m_images[frame]->blendOver(result, rect, layer.m_opacity);
    }
  }
  return result;
}

PaintRect PaintDocument::changeLayers(std::vector<PaintLayer> layers)
{
  return changeLayers(std::move(layers), m_animation);
}

PaintRect PaintDocument::changeLayers(
  std::vector<PaintLayer> layers, std::optional<AnimationSettings> animation)
{
  contract_pre(!strokeActive());

  addStep(LayerStep{m_layers, layers, m_animation, animation});
  return setLayers(std::move(layers), std::move(animation));
}

PaintRect PaintDocument::setLayers(
  std::vector<PaintLayer> layers, std::optional<AnimationSettings> animation)
{
  m_layers = std::move(layers);
  m_animation = std::move(animation);
  m_width = m_layers.front().image().width();
  m_height = m_layers.front().image().height();
  return bounds();
}

/** Changes the images of every layer in the same way. */
PaintRect PaintDocument::changeFrames(
  const std::function<void(std::vector<std::shared_ptr<PaintImage>>&)>& change)
{
  auto layers = m_layers;
  for (auto& layer : layers)
  {
    change(layer.m_images);
  }
  return changeLayers(std::move(layers), m_animation.value_or(AnimationSettings{}));
}

std::optional<size_t> PaintDocument::changedFrame(const Step& step) const
{
  if (const auto* pixelStep = std::get_if<PixelStep>(&step))
  {
    for (const auto& layer : m_layers)
    {
      const auto it = std::ranges::find(layer.m_images, pixelStep->image);
      if (it != layer.m_images.end())
      {
        return size_t(it - layer.m_images.begin());
      }
    }
  }
  return std::nullopt;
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

/** Returns the rectangle that contains the remaining pixels. */
PaintRect PaintDocument::restoreClippedPixels(const PaintRect& rect)
{
  auto remaining = PaintRect{};
  for (auto y = rect.y; y < rect.y + rect.height; ++y)
  {
    for (auto x = rect.x; x < rect.x + rect.width; ++x)
    {
      if (m_stroke->clip->contains(x, y))
      {
        remaining = merge(remaining, PaintRect{x, y, 1, 1});
      }
      else
      {
        restorePixel(x, y);
      }
    }
  }
  return remaining;
}

PaintDocument cropRepeated(const PaintDocument& document, const PaintRect& area)
{
  contract_pre(!area.empty());

  auto layers = std::vector<PaintLayer>{};
  for (const auto& layer : document.layers())
  {
    auto frames = std::vector<PaintImage>{};
    for (size_t i = 0; i < layer.frameCount(); ++i)
    {
      const auto& source = layer.image(i);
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
      frames.push_back(std::move(image));
    }
    layers.emplace_back(
      layer.name(), std::move(frames), layer.visible(), layer.opacity());
  }
  return PaintDocument{std::move(layers), document.animation()};
}

} // namespace tb::paint
