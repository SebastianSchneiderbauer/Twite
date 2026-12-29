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
#include "fs/DiskIO.h"
#include "fs/File.h"
#include "fs/PathInfo.h"
#include "gl/Material.h"
#include "gl/Texture.h"
#include "gl/TextureResource.h"
#include "img/EncodeImage.h"
#include "img/Image.h"
#include "mdl/AssetManager.h"
#include "mdl/GameConfig.h"
#include "mdl/GameInfo.h"
#include "mdl/Map.h"
#include "mdl/Map_Assets.h"
#include "mdl/MaterialManager.h"
#include "mdl/SaveTexture.h"
#include "ui/MapDocument.h"
#include "ui/OpenRaster.h"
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

img::Image flattenedImage(const paint::PaintDocument& document)
{
  return {
    size_t(document.width()),
    size_t(document.height()),
    document.flatten(document.bounds()),
    alphaDomain(document, document.bounds())};
}

bool haveSamePixels(const paint::PaintDocument& lhs, const paint::PaintDocument& rhs)
{
  return lhs.bounds() == rhs.bounds()
         && lhs.flatten(lhs.bounds()) == rhs.flatten(rhs.bounds());
}

/** Whether a texture file cannot hold everything that the document contains. */
bool needsLayerFile(const paint::PaintDocument& document)
{
  const auto& layer = document.layers().front();
  return document.layers().size() > 1 || !layer.visible() || layer.opacity() != 255
         || layer.name() != paint::PaintDocument::DefaultLayerName;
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

  return loadPaintDocument(materialName) | kdl::transform([&](auto loaded) {
           const auto* material =
             m_document.map().assetManager().materialManager().material(materialName);
           contract_assert(material != nullptr);

           const auto [it, inserted] = m_entries.emplace(
             kdl::str_to_lower(materialName),
             std::make_unique<Entry>(
               std::move(loaded.document),
               material->textureResource().id(),
               std::move(loaded.fileStamp),
               std::move(loaded.layerFileStamp)));
           return static_cast<const paint::PaintDocument*>(&it->second->document);
         });
}

void PaintSession::close(const std::string& materialName)
{
  const auto it = m_entries.find(kdl::str_to_lower(materialName));
  if (
    it != m_entries.end() && !it->second->document.isModified()
    && !it->second->document.canUndo() && !it->second->document.canRedo())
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
  return paintDocument && paintDocument->isModified();
}

std::vector<std::string> PaintSession::modifiedMaterials() const
{
  auto result = std::vector<std::string>{};
  for (const auto& [key, entry] : m_entries)
  {
    if (entry->document.isModified())
    {
      const auto* material =
        m_document.map().assetManager().materialManager().material(key);
      result.push_back(material ? material->name() : key);
    }
  }
  std::ranges::sort(result);
  return result;
}

Result<void> PaintSession::checkSavable(const std::string& materialName) const
{
  return m_document.map().assetManager().textureFilePath(materialName)
         | kdl::and_then([](const auto& path) -> Result<void> {
             if (!img::canEncodeImage(path.extension()))
             {
               return Error{
                 fmt::format("Textures cannot be saved as {} files", path.extension())};
             }
             return kdl::void_success;
           });
}

bool PaintSession::fileWasChanged(const std::string& materialName) const
{
  const auto it = m_entries.find(kdl::str_to_lower(materialName));
  contract_pre(it != m_entries.end());

  const auto& entry = *it->second;
  const auto stamp = fileStamp(materialName);
  if (stamp && stamp != entry.fileStamp)
  {
    return true;
  }

  const auto layerStamp = layerFileStamp(materialName);
  return layerStamp && layerStamp != entry.layerFileStamp
         && (entry.layerFileStamp || needsLayerFile(entry.document));
}

Result<void> PaintSession::save(const std::string& materialName)
{
  const auto it = m_entries.find(kdl::str_to_lower(materialName));
  contract_pre(it != m_entries.end());

  auto& entry = *it->second;
  auto& paintDocument = entry.document;
  contract_pre(!paintDocument.strokeActive());

  return checkSavable(materialName) | kdl::and_then([&]() {
           return m_document.map().assetManager().textureFilePath(materialName);
         })
         | kdl::and_then([&](const auto& path) {
             // A layer file that isn't needed anymore must not keep the old layers
             return saveFiles(
               path,
               paintDocument,
               entry.layerFileStamp || needsLayerFile(paintDocument));
           })
         | kdl::transform([&]() {
             // The map views show these pixels already, so nothing has to be reloaded
             entry.fileStamp = fileStamp(materialName);
             if (entry.layerFileStamp || needsLayerFile(paintDocument))
             {
               entry.layerFileStamp = layerFileStamp(materialName);
             }
             paintDocument.markAsSaved();
             paintDocumentDidChangeNotifier(paintDocument, paint::PaintRect{});
           });
}

Result<void> PaintSession::fork(
  const std::string& materialName, const std::string& newMaterialName)
{
  const auto it = m_entries.find(kdl::str_to_lower(materialName));
  contract_pre(it != m_entries.end());

  auto& entry = *it->second;
  contract_pre(!entry.document.strokeActive());

  return loadPaintDocument(materialName) | kdl::and_then([&](auto original) {
           return saveNewTexture(newMaterialName, entry.document) | kdl::transform([&]() {
                    if (entry.document.isModified())
                    {
                      auto newEntry = std::make_unique<Entry>(std::move(entry.document));
                      newEntry->document.markAsSaved();
                      m_entries.insert_or_assign(
                        kdl::str_to_lower(newMaterialName), std::move(newEntry));

                      entry.document = std::move(original.document);
                      entry.fileStamp = std::move(original.fileStamp);
                      entry.layerFileStamp = std::move(original.layerFileStamp);
                      updateTexture(materialName, entry, entry.document.bounds());
                      paintDocumentDidChangeNotifier(
                        entry.document, entry.document.bounds());
                    }
                  });
         })
         | kdl::and_then([&]() { return loadNewMaterial(newMaterialName); })
         | kdl::transform([&]() {
             // The new material must exist before its files can be found
             const auto newIt = m_entries.find(kdl::str_to_lower(newMaterialName));
             if (newIt != m_entries.end() && needsLayerFile(newIt->second->document))
             {
               newIt->second->layerFileStamp = layerFileStamp(newMaterialName);
             }
           });
}

Result<void> PaintSession::create(
  const std::string& materialName, const int width, const int height)
{
  contract_pre(width > 0 && height > 0);

  auto pixels = std::vector<unsigned char>(size_t(width) * size_t(height) * 4, 128);
  for (size_t i = 3; i < pixels.size(); i += 4)
  {
    pixels[i] = 255;
  }

  return create(materialName, paint::PaintImage{width, height, pixels});
}

Result<void> PaintSession::create(
  const std::string& materialName, paint::PaintImage image)
{
  return create(materialName, paint::PaintDocument{std::move(image)});
}

Result<void> PaintSession::create(
  const std::string& materialName, const paint::PaintDocument& document)
{
  return saveNewTexture(materialName, document)
         | kdl::and_then([&]() { return loadNewMaterial(materialName); });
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

std::filesystem::path PaintSession::layerFilePath(
  const std::filesystem::path& texturePath) const
{
  return layerSourcePath(
    texturePath, m_document.map().gameInfo().gameConfig.materialConfig.root);
}

Result<void> PaintSession::saveFiles(
  const std::filesystem::path& texturePath,
  const paint::PaintDocument& document,
  const bool saveLayers) const
{
  // The layers come first because they contain everything if the second step fails
  const auto layerPath = layerFilePath(texturePath);
  return (saveLayers ? encodeOpenRaster(document) | kdl::and_then([&](const auto& data) {
                         return fs::Disk::createDirectory(layerPath.parent_path())
                                | kdl::and_then(
                                  [&](auto) { return mdl::saveFile(layerPath, data); });
                       })
                     : Result<void>{kdl::void_success})
         | kdl::and_then(
           [&]() { return mdl::saveTexture(texturePath, flattenedImage(document)); });
}

Result<void> PaintSession::saveNewTexture(
  const std::string& materialName, const paint::PaintDocument& document) const
{
  return m_document.map().assetManager().newTextureFilePath(materialName)
         | kdl::and_then([&](const auto& path) {
             return fs::Disk::createDirectory(path.parent_path())
                    | kdl::and_then([&](auto) {
                        return saveFiles(path, document, needsLayerFile(document));
                      });
           });
}

Result<void> PaintSession::loadNewMaterial(const std::string& materialName)
{
  auto& map = m_document.map();
  mdl::reloadAssets(map);
  if (!map.assetManager().materialManager().material(materialName))
  {
    return Error{
      fmt::format("The texture {} was saved, but it could not be loaded.", materialName)};
  }
  return kdl::void_success;
}

Result<PaintSession::LoadedDocument> PaintSession::loadPaintDocument(
  const std::string& materialName) const
{
  // Taken first so that a change while loading isn't missed
  auto stamp = fileStamp(materialName);
  auto layerStamp = layerFileStamp(materialName);
  return m_document.map().assetManager().loadTexture(materialName)
         | kdl::and_then([](const auto& texture) { return makePaintImage(texture); })
         | kdl::transform([&](auto image) {
             auto textureDocument = paint::PaintDocument{std::move(image)};
             if (layerStamp)
             {
               if (
                 auto layers =
                   loadLayers(materialName, layerStamp->path, textureDocument))
               {
                 return LoadedDocument{
                   std::move(*layers), std::move(stamp), std::move(layerStamp)};
               }
             }
             return LoadedDocument{
               std::move(textureDocument), std::move(stamp), std::nullopt};
           });
}

std::optional<paint::PaintDocument> PaintSession::loadLayers(
  const std::string& materialName,
  const std::filesystem::path& path,
  const paint::PaintDocument& textureDocument) const
{
  const auto warn = [&](const auto& reason) {
    m_document.logger().warn() << fmt::format(
      "Texture '{}' opens without its layers from {}: {}",
      materialName,
      path.string(),
      reason);
  };

  return fs::Disk::openFile(path) | kdl::and_then([](const auto& file) {
           return decodeOpenRaster(file->reader().buffer().stringView());
         })
         | kdl::transform([&](auto layers) -> std::optional<paint::PaintDocument> {
             if (!haveSamePixels(layers, textureDocument))
             {
               warn("They do not look like the texture");
               return std::nullopt;
             }
             return std::move(layers);
           })
         | kdl::transform_error(
           [&](const auto& e) -> std::optional<paint::PaintDocument> {
             warn(e.msg);
             return std::nullopt;
           })
         | kdl::value();
}

std::optional<fs::DiskFileStamp> PaintSession::fileStamp(
  const std::string& materialName) const
{
  return m_document.map().assetManager().textureFilePath(materialName)
         | kdl::transform([](const auto& path) { return fs::Disk::fileStamp(path); })
         | kdl::value_or(std::optional<fs::DiskFileStamp>{});
}

std::optional<fs::DiskFileStamp> PaintSession::layerFileStamp(
  const std::string& materialName) const
{
  return m_document.map().assetManager().textureFilePath(materialName)
         | kdl::transform(
           [&](const auto& path) { return fs::Disk::fileStamp(layerFilePath(path)); })
         | kdl::value_or(std::optional<fs::DiskFileStamp>{});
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
    if (!entry->document.isModified())
    {
      loadPaintDocument(materialName) | kdl::transform([&](auto loaded) {
        entry->fileStamp = std::move(loaded.fileStamp);

        // Other layers can look the same. They are not worth losing the undo history, but
        // keeping the old stamp makes sure that saving doesn't silently replace them.
        const auto hasHistory = entry->document.canUndo() || entry->document.canRedo();
        if (
          haveSamePixels(loaded.document, entry->document)
          && (hasHistory || loaded.layerFileStamp == entry->layerFileStamp))
        {
          return;
        }

        entry->document = std::move(loaded.document);
        entry->layerFileStamp = std::move(loaded.layerFileStamp);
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
