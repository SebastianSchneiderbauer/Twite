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

#include "ui/PaintSession.h"

#include "base/Logger.h"
#include "gl/Material.h"
#include "gl/Texture.h"
#include "gl/TextureResource.h"
#include "mdl/AssetManager.h"
#include "mdl/Map.h"
#include "mdl/MaterialManager.h"
#include "ui/MapDocument.h"
#include "ui/PaintTexture.h"

#include "kd/contracts.h"
#include "kd/result.h"
#include "kd/string_format.h"

#include <fmt/format.h>

#include <algorithm>

namespace tb::ui
{
namespace
{

bool hasUnsavedChanges(const paint::PaintDocument& document)
{
  return document.canUndo() || document.strokeActive();
}

bool canShow(const gl::Texture& texture, const paint::PaintDocument& document)
{
  return !gl::isCompressedFormat(texture.format())
         && texture.width() == size_t(document.width())
         && texture.height() == size_t(document.height());
}

/** Lets erased pixels show up as holes, like they do once the texture is saved. */
void updateAlphaDomain(
  gl::Texture& texture,
  const paint::PaintDocument& document,
  const paint::PaintRect& rect)
{
  if (gl::bytesPerPixelForFormat(texture.format()) != 4)
  {
    return;
  }

  if (!document.strokeActive())
  {
    texture.setAlphaDomain(alphaDomain(document, document.bounds()));
  }
  else if (!rect.empty())
  {
    // Checking all pixels during a stroke could be slow, so this can only add
    // transparency
    texture.setAlphaDomain(std::max(texture.alphaDomain(), alphaDomain(document, rect)));
  }
}

} // namespace

PaintSession::PaintSession(MapDocument& document)
  : m_document{document}
{
  // A replaced texture is loaded in the background, so it's usually not there yet when
  // the assets have changed.
  m_notifierConnection +=
    m_document.assetsDidChangeNotifier.connect([&]() { updateReplacedTextures(); });
  m_notifierConnection +=
    m_document.documentWasLoadedNotifier.connect([&]() { updateReplacedTextures(); });
  m_notifierConnection += m_document.resourcesWereProcessedNotifier.connect(
    [&](const auto&) { updateReplacedTextures(); });
}

Result<const paint::PaintDocument*> PaintSession::open(const std::string& materialName)
{
  if (const auto* existingDocument = document(materialName))
  {
    return existingDocument;
  }

  return loadPaintDocument(materialName) | kdl::transform([&](auto paintDocument) {
           const auto* material =
             m_document.map().assetManager().materialManager().material(materialName);
           contract_assert(material != nullptr);

           const auto [it, inserted] = m_entries.emplace(
             kdl::str_to_lower(materialName),
             std::make_unique<Entry>(
               std::move(paintDocument), material->textureResource().id()));
           return static_cast<const paint::PaintDocument*>(&it->second->document);
         });
}

void PaintSession::close(const std::string& materialName)
{
  const auto it = m_entries.find(kdl::str_to_lower(materialName));
  if (
    it != m_entries.end() && !hasUnsavedChanges(it->second->document)
    && !it->second->document.canRedo())
  {
    m_entries.erase(it);
  }
}

const paint::PaintDocument* PaintSession::document(const std::string& materialName) const
{
  const auto it = m_entries.find(kdl::str_to_lower(materialName));
  return it != m_entries.end() ? &it->second->document : nullptr;
}

bool PaintSession::isModified(const std::string& materialName) const
{
  const auto* paintDocument = document(materialName);
  return paintDocument && hasUnsavedChanges(*paintDocument);
}

paint::PaintRect PaintSession::edit(
  const std::string& materialName,
  const std::function<paint::PaintRect(paint::PaintDocument&)>& edit)
{
  const auto it = m_entries.find(kdl::str_to_lower(materialName));
  contract_pre(it != m_entries.end());

  auto& entry = *it->second;
  const auto rect = edit(entry.document);
  updateTexture(materialName, entry, rect);
  paintDocumentDidChangeNotifier(entry.document, rect);
  return rect;
}

Result<paint::PaintDocument> PaintSession::loadPaintDocument(
  const std::string& materialName) const
{
  return m_document.map().assetManager().loadTexture(materialName)
         | kdl::and_then([](const auto& texture) { return makePaintImage(texture); })
         | kdl::transform(
           [](auto image) { return paint::PaintDocument{std::move(image)}; });
}

void PaintSession::updateTexture(
  const std::string& materialName, Entry& entry, const paint::PaintRect& rect)
{
  auto* material =
    m_document.map().assetManager().materialManager().material(materialName);
  auto* texture = gl::getTexture(material);
  if (!texture)
  {
    if (!rect.empty())
    {
      // The whole document is applied once the texture is there
      entry.textureResourceId = std::nullopt;
    }
    return;
  }

  if (
    entry.textureResourceId == material->textureResource().id()
    && canShow(*texture, entry.document))
  {
    for (auto& patch : makeTexturePatches(
           entry.document, rect, texture->format(), texture->mipLevelCount()))
    {
      texture->queuePatch(std::move(patch));
    }
    updateAlphaDomain(*texture, entry.document, rect);
  }
}

void PaintSession::updateReplacedTextures()
{
  for (auto& [materialName, entry] : m_entries)
  {
    auto* material =
      m_document.map().assetManager().materialManager().material(materialName);
    const auto* texture = gl::getTexture(material);
    if (!texture || entry->textureResourceId == material->textureResource().id())
    {
      continue;
    }

    entry->textureResourceId = material->textureResource().id();
    if (!hasUnsavedChanges(entry->document))
    {
      loadPaintDocument(materialName) | kdl::transform([&](auto paintDocument) {
        entry->document = std::move(paintDocument);
        paintDocumentDidChangeNotifier(entry->document, entry->document.bounds());
      }) | kdl::transform_error([&](const auto& e) {
        m_document.logger().error() << fmt::format(
          "Could not reload texture '{}' for painting: {}", materialName, e.msg);
      });
    }
    else if (canShow(*texture, entry->document))
    {
      updateTexture(materialName, *entry, entry->document.bounds());
    }
    else
    {
      m_document.logger().warn() << fmt::format(
        "Cannot show the unsaved changes to texture '{}' because its size or format has "
        "changed",
        materialName);
    }
  }
}

} // namespace tb::ui
