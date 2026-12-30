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
#include "gl/ResourceManager.h"
#include "gl/Texture.h"
#include "gl/TextureResource.h"
#include "img/DecodeImage.h"
#include "img/EncodeImage.h"
#include "img/Image.h"
#include "mdl/AssetManager.h"
#include "mdl/GameConfig.h"
#include "mdl/GameInfo.h"
#include "mdl/Map.h"
#include "mdl/Map_Assets.h"
#include "mdl/MaterialManager.h"
#include "mdl/SaveTexture.h"
#include "ui/GodotMaterial.h"
#include "ui/MapDocument.h"
#include "ui/OpenRaster.h"
#include "ui/PaintTexture.h"
#include "ui/TextureFiles.h"

#include "kd/contracts.h"
#include "kd/path_utils.h"
#include "kd/result.h"
#include "kd/string_compare.h"
#include "kd/string_format.h"

#include <fmt/format.h>
#include <fmt/std.h>

#include <algorithm>
#include <iterator>
#include <random>
#include <ranges>
#include <system_error>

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

/** All frames side by side. */
img::Image makeStrip(const paint::PaintDocument& document)
{
  constexpr auto PixelSize = size_t(4);
  const auto rowSize = size_t(document.width()) * PixelSize;
  const auto height = size_t(document.height());
  const auto frameCount = document.frameCount();

  auto pixels = std::vector<unsigned char>(rowSize * frameCount * height);
  for (size_t frame = 0; frame < frameCount; ++frame)
  {
    const auto framePixels = document.flatten(document.bounds(), frame);
    for (size_t y = 0; y < height; ++y)
    {
      std::copy_n(
        framePixels.data() + y * rowSize,
        rowSize,
        pixels.data() + (y * frameCount + frame) * rowSize);
    }
  }
  return {
    size_t(document.width()) * frameCount,
    height,
    std::move(pixels),
    alphaDomain(document)};
}

/** Returns nothing if the strip doesn't consist of whole frames of the given size. */
std::vector<paint::PaintImage> splitStrip(
  const img::Image& strip, const paint::PaintRect& bounds)
{
  constexpr auto PixelSize = size_t(4);
  const auto width = size_t(bounds.width);
  const auto height = size_t(bounds.height);
  if (strip.height != height || strip.width == 0 || strip.width % width != 0)
  {
    return {};
  }

  auto result = std::vector<paint::PaintImage>{};
  for (size_t x = 0; x < strip.width; x += width)
  {
    auto pixels = std::vector<unsigned char>{};
    pixels.reserve(width * height * PixelSize);
    for (size_t y = 0; y < height; ++y)
    {
      const auto* row = strip.pixels.data() + (y * strip.width + x) * PixelSize;
      pixels.insert(pixels.end(), row, row + width * PixelSize);
    }
    result.emplace_back(bounds.width, bounds.height, pixels);
  }
  return result;
}

std::filesystem::path godotMaterialPath(const std::filesystem::path& texturePath)
{
  auto result = texturePath;
  return result.replace_extension(".tres");
}

/** Where Godot keeps how it imports an image. */
std::filesystem::path importSettingsPath(const std::filesystem::path& path)
{
  return kdl::path_add_extension(path, ".import");
}

bool fileExists(const std::filesystem::path& path)
{
  return fs::Disk::pathInfo(path) == fs::PathInfo::File;
}

Result<std::string> readFile(const std::filesystem::path& path)
{
  return fs::Disk::openFile(path) | kdl::transform([](const auto& file) {
           return std::string{file->reader().buffer().stringView()};
         });
}

Result<void> saveIfMissing(const std::filesystem::path& path, const std::string& contents)
{
  return fileExists(path) ? Result<void>{kdl::void_success}
                          : mdl::saveFile(path, contents);
}

Result<void> deleteIfExists(const std::filesystem::path& path)
{
  return fileExists(path) ? fs::Disk::deleteFile(path) | kdl::transform([](auto) {})
                          : Result<void>{kdl::void_success};
}

Result<void> checkFrameCount(const paint::PaintDocument& document)
{
  if (document.frameCount() * size_t(document.width()) > size_t(MaxStripWidth))
  {
    return Error{
      fmt::format("All frames together must not be wider than {} pixels", MaxStripWidth)};
  }
  return kdl::void_success;
}

Result<void> saveLayerFile(
  const std::filesystem::path& path, const paint::PaintDocument& document)
{
  return encodeOpenRaster(document) | kdl::and_then([&](const auto& data) {
           return fs::Disk::createDirectory(path.parent_path())
                  | kdl::and_then([&](auto) { return mdl::saveFile(path, data); });
         });
}

bool haveSamePixels(const paint::PaintDocument& lhs, const paint::PaintDocument& rhs)
{
  if (lhs.bounds() != rhs.bounds() || lhs.frameCount() != rhs.frameCount())
  {
    return false;
  }
  for (size_t frame = 0; frame < lhs.frameCount(); ++frame)
  {
    if (lhs.flatten(lhs.bounds(), frame) != rhs.flatten(rhs.bounds(), frame))
    {
      return false;
    }
  }
  return true;
}

/** Whether a texture file cannot hold everything that the document contains. */
bool needsLayerFile(const paint::PaintDocument& document)
{
  const auto& layer = document.layers().front();
  return document.layers().size() > 1 || !layer.visible() || layer.opacity() != 255
         || layer.name() != paint::PaintDocument::DefaultLayerName;
}

bool canShow(const gl::Texture& texture)
{
  return !gl::isCompressedFormat(texture.format());
}

/** Returns false if the texture has the size of the document already. */
bool updateSize(gl::Texture& texture, const paint::PaintDocument& document)
{
  const auto width = size_t(document.width());
  const auto height = size_t(document.height());
  if (texture.width() == width && texture.height() == height)
  {
    return false;
  }
  texture.resize(width, height);
  return true;
}

/** Lets erased pixels show up as holes, like they do once the texture is saved. */
void updateAlphaDomain(
  gl::Texture& texture,
  const paint::PaintDocument& document,
  const paint::PaintRect& rect,
  const size_t frame)
{
  if (gl::bytesPerPixelForFormat(texture.format()) != 4)
  {
    return;
  }

  if (!document.strokeActive())
  {
    texture.setAlphaDomain(alphaDomain(document, document.bounds(), frame));
  }
  else if (!rect.empty())
  {
    // Checking all pixels during a stroke could be slow, so this can only add
    // transparency
    texture.setAlphaDomain(
      std::max(texture.alphaDomain(), alphaDomain(document, rect, frame)));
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
  m_notifierConnection += m_document.documentWasLoadedNotifier.connect([&]() {
    if (!drafts().empty())
    {
      // Otherwise, they could not be seen or saved anymore
      mountDraftFolder() | kdl::transform([&]() { mdl::reloadAssets(m_document.map()); })
        | kdl::transform_error(
          [&](const auto& e) { m_document.logger().error() << e.msg; });
    }
    updateReplacedTextures();
  });
  m_notifierConnection += m_document.resourcesWereProcessedNotifier.connect(
    [&](const auto&) { updateReplacedTextures(); });
  m_notifierConnection +=
    m_document.map().resourceManager().resourcePixelsDidChangeNotifier.connect(
      [&](const auto& resourceIds) { texturesWereUploaded(resourceIds); });
}

PaintSession::~PaintSession()
{
  if (!m_draftFolderPath.empty())
  {
    auto ignored = std::error_code{};
    std::filesystem::remove_all(m_draftFolderPath, ignored);
  }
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
               std::move(loaded.layerFileStamp),
               std::move(loaded.animationStamps)));
           return static_cast<const paint::PaintDocument*>(&it->second->document);
         });
}

void PaintSession::close(const std::string& materialName)
{
  const auto it = m_entries.find(kdl::str_to_lower(materialName));
  if (
    it != m_entries.end() && !isModified(materialName) && !it->second->document.canUndo()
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
  const auto it = m_entries.find(kdl::str_to_lower(materialName));
  return it != m_entries.end()
         && (it->second->isDraft || it->second->document.isModified());
}

std::vector<std::string> PaintSession::modifiedMaterials() const
{
  auto result = std::vector<std::string>{};
  for (const auto& [key, entry] : m_entries)
  {
    if (isModified(key))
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

Result<void> PaintSession::checkAnimatable(const std::string& materialName) const
{
  const auto& assetManager = m_document.map().assetManager();
  return checkSavable(materialName) | kdl::and_then([&]() {
           return isDraft(materialName)
                    ? assetManager.draftTargetPath(materialName, materialName)
                    : assetManager.textureFilePath(materialName);
         })
         | kdl::and_then([&](const auto& path) { return animationFiles(path); })
         | kdl::transform([](const auto&) {});
}

bool PaintSession::fileWasChanged(const std::string& materialName) const
{
  const auto it = m_entries.find(kdl::str_to_lower(materialName));
  contract_pre(it != m_entries.end());

  const auto& entry = *it->second;
  if (entry.isDraft)
  {
    return false;
  }

  const auto stamp = fileStamp(materialName);
  if (stamp && stamp != entry.fileStamp)
  {
    return true;
  }

  if (entry.animationStamps || entry.document.animation())
  {
    const auto oldStamps = entry.animationStamps.value_or(AnimationStamps{});
    const auto newStamps = animationStamps(materialName);
    if (
      (newStamps.material && newStamps.material != oldStamps.material)
      || (newStamps.strip && newStamps.strip != oldStamps.strip))
    {
      return true;
    }
  }

  const auto layerStamp = layerFileStamp(materialName);
  return layerStamp && layerStamp != entry.layerFileStamp
         && (entry.layerFileStamp || needsLayerFile(entry.document));
}

Result<void> PaintSession::save(const std::string& materialName)
{
  const auto it = m_entries.find(kdl::str_to_lower(materialName));
  contract_pre(it != m_entries.end());
  contract_pre(!it->second->isDraft);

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
         | kdl::and_then([&]() {
             return entry.animationStamps && !paintDocument.animation()
                      ? deleteAnimation(materialName)
                      : Result<void>{kdl::void_success};
           })
         | kdl::transform([&]() {
             // The map views show these pixels already, so nothing has to be reloaded
             entry.fileStamp = fileStamp(materialName);
             if (entry.layerFileStamp || needsLayerFile(paintDocument))
             {
               entry.layerFileStamp = layerFileStamp(materialName);
             }
             entry.animationStamps = paintDocument.animation()
                                       ? std::optional{animationStamps(materialName)}
                                       : std::nullopt;
             paintDocument.markAsSaved();
             paintDocumentDidChangeNotifier(paintDocument, paint::PaintRect{});
           });
}

Result<void> PaintSession::fork(
  const std::string& materialName, const std::string& draftName)
{
  const auto it = m_entries.find(kdl::str_to_lower(materialName));
  contract_pre(it != m_entries.end());

  auto& entry = *it->second;
  contract_pre(!entry.document.strokeActive());

  const auto createCopy = [&]() {
    return create(draftName, cropRepeated(entry.document, entry.document.bounds()));
  };
  if (entry.isDraft || !entry.document.isModified())
  {
    return createCopy();
  }

  return loadPaintDocument(materialName) | kdl::and_then([&](auto original) {
           return createCopy() | kdl::transform([&]() {
                    auto& draft = *m_entries.at(kdl::str_to_lower(draftName));
                    draft.document = std::move(entry.document);
                    updateTexture(draftName, draft, draft.document.bounds());

                    entry.document = std::move(original.document);
                    entry.fileStamp = std::move(original.fileStamp);
                    entry.layerFileStamp = std::move(original.layerFileStamp);
                    entry.animationStamps = std::move(original.animationStamps);
                    entry.shownFrame = {};
                    updateTexture(materialName, entry, entry.document.bounds());
                    paintDocumentDidChangeNotifier(
                      entry.document, entry.document.bounds());
                  });
         });
}

Result<void> PaintSession::create(
  const std::string& draftName, const int width, const int height)
{
  contract_pre(width > 0 && height > 0);

  auto pixels = std::vector<unsigned char>(size_t(width) * size_t(height) * 4, 128);
  for (size_t i = 3; i < pixels.size(); i += 4)
  {
    pixels[i] = 255;
  }

  return create(draftName, paint::PaintImage{width, height, pixels});
}

Result<void> PaintSession::create(const std::string& draftName, paint::PaintImage image)
{
  return create(draftName, paint::PaintDocument{std::move(image)});
}

Result<void> PaintSession::create(
  const std::string& draftName, paint::PaintDocument document)
{
  auto& map = m_document.map();
  return mountDraftFolder()
         | kdl::and_then([&]() { return map.assetManager().draftFilePath(draftName); })
         | kdl::and_then([&](const auto& path) {
             return fs::Disk::createDirectory(path.parent_path())
                    | kdl::and_then([&](auto) {
                        return mdl::saveTexture(path, flattenedImage(document));
                      });
           })
         | kdl::and_then([&]() -> Result<void> {
             auto entry = std::make_unique<Entry>(std::move(document));
             entry->isDraft = true;
             m_entries.insert_or_assign(kdl::str_to_lower(draftName), std::move(entry));

             mdl::reloadAssets(map);
             if (!map.assetManager().materialManager().material(draftName))
             {
               m_entries.erase(kdl::str_to_lower(draftName));
               return Error{
                 fmt::format("The texture {} could not be loaded.", draftName)};
             }
             return kdl::void_success;
           });
}

bool PaintSession::isDraft(const std::string& materialName) const
{
  const auto it = m_entries.find(kdl::str_to_lower(materialName));
  return it != m_entries.end() && it->second->isDraft;
}

std::vector<std::string> PaintSession::drafts() const
{
  auto result = modifiedMaterials();
  std::erase_if(result, [&](const auto& name) { return !isDraft(name); });
  return result;
}

Result<void> PaintSession::checkDraftName(
  const std::string& draftName, const std::string& materialName) const
{
  return m_document.map().assetManager().draftTargetPath(draftName, materialName)
         | kdl::transform([](const auto&) {});
}

Result<void> PaintSession::saveDraft(
  const std::string& draftName, const std::string& materialName)
{
  contract_pre(isDraft(draftName));

  auto& entry = *m_entries.at(kdl::str_to_lower(draftName));
  auto& paintDocument = entry.document;
  contract_pre(!paintDocument.strokeActive());

  auto& map = m_document.map();
  return map.assetManager().draftTargetPath(draftName, materialName)
         | kdl::and_then([&](const auto& path) {
             return fs::Disk::createDirectory(path.parent_path())
                    | kdl::and_then([&](auto) {
                        return saveFiles(
                          path, paintDocument, needsLayerFile(paintDocument));
                      });
           })
         | kdl::transform([&]() {
             deleteDraftFile(draftName);
             entry.isDraft = false;
             paintDocument.markAsSaved();
             renameEntry(draftName, materialName);
             mdl::reloadAssets(map);
             updateStamps(materialName, entry);
             paintDocumentDidChangeNotifier(paintDocument, paint::PaintRect{});
           });
}

void PaintSession::discardDraft(const std::string& draftName)
{
  contract_pre(isDraft(draftName));

  deleteDraftFile(draftName);
  removeEntry(draftName);
  mdl::reloadAssets(m_document.map());
}

Result<std::filesystem::path> PaintSession::ownTexturePath(
  const std::string& materialName) const
{
  return m_document.map().assetManager().textureFilePath(materialName)
         | kdl::and_then([&](const auto& path) -> Result<std::filesystem::path> {
             // A shader can show the texture of another material
             const auto name = kdl::path_remove_extension(path).generic_string();
             if (!kdl::ci::str_is_suffix(name, "/" + materialName))
             {
               return Error{fmt::format(
                 "{} shows the file {}, which can belong to other textures.",
                 materialName,
                 path.filename().string())};
             }
             return path;
           });
}

Result<std::filesystem::path> PaintSession::renamedTexturePath(
  const std::string& materialName, const std::string& newMaterialName) const
{
  return m_document.map().assetManager().newTextureFilePath(newMaterialName)
         | kdl::and_then([&](const auto&) { return ownTexturePath(materialName); })
         | kdl::and_then([&](const auto& path) -> Result<std::filesystem::path> {
             // The file stays in its mod and keeps its format
             auto root = path;
             for (const auto& component : std::filesystem::path{materialName})
             {
               contract_assert(!component.empty());
               root = root.parent_path();
             }
             const auto result =
               kdl::path_add_extension(root / newMaterialName, path.extension().string());
             if (fs::Disk::pathInfo(result) != fs::PathInfo::Unknown)
             {
               return Error{
                 fmt::format("The file {} exists already.", result.filename().string())};
             }
             return result;
           });
}

Result<void> PaintSession::checkNewName(
  const std::string& materialName, const std::string& newMaterialName) const
{
  return renamedTexturePath(materialName, newMaterialName)
         | kdl::transform([](const auto&) {});
}

Result<void> PaintSession::rename(
  const std::string& materialName, const std::string& newMaterialName)
{
  const auto it = m_entries.find(kdl::str_to_lower(materialName));
  auto* entry = it != m_entries.end() ? it->second.get() : nullptr;
  contract_pre(!entry || !entry->document.strokeActive());

  // Saving must still warn about the changes of another program afterwards
  const auto wasChanged = entry && fileWasChanged(materialName);

  auto& map = m_document.map();
  return renamedTexturePath(materialName, newMaterialName)
         | kdl::and_then([&](const auto& newPath) {
             return ownTexturePath(materialName) | kdl::and_then([&](const auto& path) {
                      return moveTextureFiles(
                        path, newPath, map.gameInfo().gameConfig.materialConfig.root);
                    });
           })
         | kdl::transform([&]() {
             renameEntry(materialName, newMaterialName);
             mdl::reloadAssets(map);
             if (entry && !entry->isDraft && !wasChanged)
             {
               updateStamps(newMaterialName, *entry);
             }
           });
}

Result<void> PaintSession::remove(
  const std::string& materialName,
  const std::function<Result<void>(const std::filesystem::path&)>& deleteFile)
{
  contract_pre(!isDraft(materialName));

  auto& map = m_document.map();
  return ownTexturePath(materialName) | kdl::and_then([&](const auto& path) {
           const auto files =
             textureFiles(path, map.gameInfo().gameConfig.materialConfig.root);
           contract_assert(!files.empty());

           return deleteFile(files.front()) | kdl::transform([&]() {
                    // The texture is gone, so nothing needs the other files anymore
                    for (const auto& file : files | std::views::drop(1))
                    {
                      deleteFile(file) | kdl::transform_error([&](const auto& e) {
                        m_document.logger().warn() << e.msg;
                      });
                    }
                    removeEntry(materialName);
                    mdl::reloadAssets(map);
                  });
         });
}

paint::PaintRect PaintSession::edit(
  const std::string& materialName,
  const std::function<paint::PaintRect(paint::PaintDocument&)>& edit)
{
  const auto it = m_entries.find(kdl::str_to_lower(materialName));
  contract_pre(it != m_entries.end());

  auto& entry = *it->second;
  const auto rect = edit(entry.document);
  entry.shownFrame.frame =
    std::min(entry.shownFrame.frame, entry.document.frameCount() - 1);
  updateTexture(materialName, entry, rect);
  paintDocumentDidChangeNotifier(entry.document, rect);
  return rect;
}

void PaintSession::show(const std::string& materialName, const ShownFrame& shownFrame)
{
  const auto it = m_entries.find(kdl::str_to_lower(materialName));
  contract_pre(it != m_entries.end());

  auto& entry = *it->second;
  contract_pre(shownFrame.frame < entry.document.frameCount());

  if (entry.shownFrame != shownFrame)
  {
    entry.shownFrame = shownFrame;
    updateTexture(materialName, entry, entry.document.bounds());
  }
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
  // Checked first, so that nothing is written if the animation cannot be saved
  using Animation = std::optional<AnimationFiles>;
  return (document.animation()
            ? checkFrameCount(document) | kdl::and_then([&]() {
                return animationFiles(texturePath);
              }) | kdl::transform([](auto files) { return Animation{std::move(files)}; })
            : Result<Animation>{Animation{}})
         | kdl::and_then([&](const auto& animation) {
             return saveFiles(texturePath, document, saveLayers, animation);
           });
}

Result<void> PaintSession::saveFiles(
  const std::filesystem::path& texturePath,
  const paint::PaintDocument& document,
  const bool saveLayers,
  const std::optional<AnimationFiles>& animation) const
{
  // The layers come first because they contain everything if another step fails. The
  // material comes last, so that Godot never finds one whose files are missing.
  const auto noChange = Result<void>{kdl::void_success};
  return (saveLayers ? saveLayerFile(layerFilePath(texturePath), document) : noChange)
         | kdl::and_then(
           [&]() { return animation ? saveStrip(*animation, document) : noChange; })
         | kdl::and_then(
           [&]() { return mdl::saveTexture(texturePath, flattenedImage(document)); })
         | kdl::and_then(
           [&]() { return animation ? saveMaterial(*animation, document) : noChange; });
}

Result<PaintSession::AnimationFiles> PaintSession::animationFiles(
  const std::filesystem::path& texturePath) const
{
  const auto project = findGodotProject(texturePath);
  if (!project)
  {
    return Error{"This texture isn't in a Godot project."};
  }

  auto paths = animationPaths(
    texturePath, m_document.map().gameInfo().gameConfig.materialConfig.root);
  if (!paths)
  {
    return Error{"This texture isn't in the texture folder of the game."};
  }

  auto result = AnimationFiles{
    *project,
    godotMaterialPath(texturePath),
    std::move(paths->folder),
    std::move(paths->strip),
    ""};
  if (fs::Disk::pathInfo(result.material) == fs::PathInfo::Unknown)
  {
    return result;
  }
  return readFile(result.material)
         | kdl::and_then([&](const auto& contents) -> Result<AnimationFiles> {
             auto material = readGodotMaterial(contents);
             if (!material)
             {
               return Error{"This texture has its own Godot material."};
             }
             result.materialUid = std::move(material->uid);
             return result;
           });
}

Result<void> PaintSession::saveStrip(
  const AnimationFiles& files, const paint::PaintDocument& document) const
{
  const auto domain = alphaDomain(document);
  return fs::Disk::createDirectory(files.strip.parent_path()) | kdl::and_then([&](auto) {
           return saveIfMissing(
             files.folder / godotShaderName(domain), godotShader(domain));
         })
         | kdl::and_then([&]() {
             return saveIfMissing(
               importSettingsPath(files.strip), godotStripImportSettings());
           })
         | kdl::and_then(
           [&]() { return mdl::saveTexture(files.strip, makeStrip(document)); });
}

Result<void> PaintSession::saveMaterial(
  const AnimationFiles& files, const paint::PaintDocument& document) const
{
  const auto domain = alphaDomain(document);
  return mdl::saveFile(
    files.material,
    writeGodotMaterial({
      godotResourcePath(files.project, files.folder / godotShaderName(domain)),
      godotResourcePath(files.project, files.strip),
      document.frameCount(),
      *document.animation(),
      domain != img::ImageAlphaDomain::Opaque,
      files.materialUid,
    }));
}

Result<void> PaintSession::deleteAnimation(const std::string& materialName) const
{
  const auto files =
    m_document.map().assetManager().textureFilePath(materialName)
    | kdl::and_then([&](const auto& path) { return animationFiles(path); })
    | kdl::transform([](auto result) { return std::optional{std::move(result)}; })
    | kdl::value_or(std::optional<AnimationFiles>{});
  if (!files)
  {
    // The material was replaced by one that isn't ours
    return kdl::void_success;
  }

  return deleteIfExists(files->material)
         | kdl::and_then([&]() { return deleteIfExists(files->strip); })
         | kdl::and_then(
           [&]() { return deleteIfExists(importSettingsPath(files->strip)); });
}

/** Makes sure that the textures in the folder for drafts can be used. */
Result<void> PaintSession::mountDraftFolder()
{
  if (m_draftFolderPath.empty())
  {
    auto error = std::error_code{};
    const auto tempPath = std::filesystem::temp_directory_path(error);
    if (error)
    {
      return Error{fmt::format("There is no temporary folder: {}", error.message())};
    }

    auto random = std::random_device{};
    auto path = std::filesystem::path{};
    do
    {
      path = tempPath / fmt::format("twite-{:08x}", random());
    } while (fs::Disk::pathInfo(path) != fs::PathInfo::Unknown);

    if (auto result = fs::Disk::createDirectory(path); result.is_error())
    {
      return Error{fmt::format("Could not create the folder {}", path)};
    }
    m_draftFolderPath = std::move(path);
  }

  // The asset manager can be another one than the last time
  m_document.map().assetManager().setDraftFolderPath(m_draftFolderPath);
  return kdl::void_success;
}

void PaintSession::deleteDraftFile(const std::string& draftName) const
{
  ownTexturePath(draftName)
    | kdl::and_then([](const auto& path) { return deleteIfExists(path); })
    | kdl::transform_error([&](const auto& e) { m_document.logger().warn() << e.msg; });
}

void PaintSession::renameEntry(
  const std::string& materialName, const std::string& newMaterialName)
{
  // Also if only the case of the name changes
  if (auto node = m_entries.extract(kdl::str_to_lower(materialName)))
  {
    node.key() = kdl::str_to_lower(newMaterialName);
    m_entries.insert(std::move(node));
  }
  if (materialName != newMaterialName)
  {
    materialWasRenamedNotifier(materialName, newMaterialName);
  }
}

void PaintSession::removeEntry(const std::string& materialName)
{
  materialWillBeRemovedNotifier(materialName);
  m_entries.erase(kdl::str_to_lower(materialName));
}

/** The files contain what the paint document knows. */
void PaintSession::updateStamps(const std::string& materialName, Entry& entry)
{
  entry.fileStamp = fileStamp(materialName);
  if (entry.layerFileStamp || needsLayerFile(entry.document))
  {
    entry.layerFileStamp = layerFileStamp(materialName);
  }
  entry.animationStamps = entry.animationStamps || entry.document.animation()
                            ? std::optional{animationStamps(materialName)}
                            : std::nullopt;
}

Result<PaintSession::LoadedDocument> PaintSession::loadPaintDocument(
  const std::string& materialName) const
{
  // Taken first so that a change while loading isn't missed
  auto stamp = fileStamp(materialName);
  auto layerStamp = layerFileStamp(materialName);
  auto newAnimationStamps = std::optional{animationStamps(materialName)};
  return m_document.map().assetManager().loadTexture(materialName)
         | kdl::and_then([](const auto& texture) { return makePaintImage(texture); })
         | kdl::transform([&](auto image) {
             const auto settings = loadAnimationSettings(materialName);
             if (!settings)
             {
               newAnimationStamps = std::nullopt;
             }

             auto textureLayers = std::vector<paint::PaintLayer>{};
             textureLayers.emplace_back(
               paint::PaintDocument::DefaultLayerName,
               settings ? loadFrames(materialName, std::move(image))
                        : std::vector{std::move(image)});
             auto textureDocument =
               paint::PaintDocument{std::move(textureLayers), settings};
             if (layerStamp)
             {
               if (
                 auto layers =
                   loadLayers(materialName, layerStamp->path, textureDocument))
               {
                 return LoadedDocument{
                   paint::PaintDocument{layers->layers(), settings},
                   std::move(stamp),
                   std::move(layerStamp),
                   std::move(newAnimationStamps)};
               }
             }
             return LoadedDocument{
               std::move(textureDocument),
               std::move(stamp),
               std::nullopt,
               std::move(newAnimationStamps)};
           });
}

std::optional<paint::AnimationSettings> PaintSession::loadAnimationSettings(
  const std::string& materialName) const
{
  return m_document.map().assetManager().textureFilePath(materialName)
         | kdl::and_then([](const auto& path) {
             const auto materialPath = godotMaterialPath(path);
             return fileExists(materialPath) ? readFile(materialPath)
                                             : Result<std::string>{std::string{}};
           })
         | kdl::transform([](const auto& contents) {
             const auto material = readGodotMaterial(contents);
             return material ? std::optional{material->settings} : std::nullopt;
           })
         | kdl::value_or(std::optional<paint::AnimationSettings>{});
}

std::vector<paint::PaintImage> PaintSession::loadFrames(
  const std::string& materialName, paint::PaintImage image) const
{
  const auto warn = [&](const auto& reason) {
    m_document.logger().warn() << fmt::format(
      "Texture '{}' opens with its first frame only: {}", materialName, reason);
  };

  auto frames =
    m_document.map().assetManager().textureFilePath(materialName)
    | kdl::and_then([&](const auto& path) { return animationFiles(path); })
    | kdl::and_then([](const auto& files) { return readFile(files.strip); })
    | kdl::and_then([](const auto& contents) {
        return img::decodeImage(
          reinterpret_cast<const unsigned char*>(contents.data()), contents.size());
      })
    | kdl::transform([&](const auto& strip) {
        auto result = splitStrip(strip, image.bounds());
        if (result.empty())
        {
          warn("The image with all frames doesn't fit its size");
        }
        return result;
      })
    | kdl::transform_error([&](const auto& e) {
        warn(e.msg);
        return std::vector<paint::PaintImage>{};
      })
    | kdl::value();

  // The texture wins if it differs from its frame
  if (frames.empty())
  {
    frames.push_back(std::move(image));
  }
  else
  {
    frames.front() = std::move(image);
  }
  return frames;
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

PaintSession::AnimationStamps PaintSession::animationStamps(
  const std::string& materialName) const
{
  return m_document.map().assetManager().textureFilePath(materialName)
         | kdl::transform([&](const auto& path) {
             const auto paths = animationPaths(
               path, m_document.map().gameInfo().gameConfig.materialConfig.root);
             return AnimationStamps{
               fs::Disk::fileStamp(godotMaterialPath(path)),
               paths ? fs::Disk::fileStamp(paths->strip) : std::nullopt};
           })
         | kdl::value_or(AnimationStamps{});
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

  if (entry.textureResourceId == material->textureResource().id() && canShow(*texture))
  {
    const auto wasResized = updateSize(*texture, entry.document);
    if (wasResized)
    {
      m_resizedTextures.push_back(material->textureResource().id());
    }

    const auto changedRect = wasResized ? entry.document.bounds() : rect;
    for (auto& patch : makeTexturePatches(
           entry.document,
           changedRect,
           texture->format(),
           texture->mipLevelCount(),
           entry.shownFrame))
    {
      texture->queuePatch(std::move(patch));
    }
    updateAlphaDomain(*texture, entry.document, changedRect, entry.shownFrame.frame);
  }
}

/** Lets everything that depends on the size of a texture know when it has changed. */
void PaintSession::texturesWereUploaded(const std::vector<gl::ResourceId>& resourceIds)
{
  auto resizedTextures = std::vector<gl::ResourceId>{};
  std::ranges::copy_if(
    resourceIds, std::back_inserter(resizedTextures), [&](const auto& id) {
      return std::erase(m_resizedTextures, id) > 0;
    });
  if (!resizedTextures.empty())
  {
    m_document.map().resourceManager().resourcesWereProcessedNotifier(resizedTextures);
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
    if (!isModified(materialName))
    {
      loadPaintDocument(materialName) | kdl::transform([&](auto loaded) {
        entry->fileStamp = std::move(loaded.fileStamp);
        entry->animationStamps = std::move(loaded.animationStamps);

        // Other layers can look the same. They are not worth losing the undo history, but
        // keeping the old stamp makes sure that saving doesn't silently replace them.
        const auto hasHistory = entry->document.canUndo() || entry->document.canRedo();
        if (
          haveSamePixels(loaded.document, entry->document)
          && loaded.document.animation() == entry->document.animation()
          && (hasHistory || loaded.layerFileStamp == entry->layerFileStamp))
        {
          return;
        }

        entry->document = std::move(loaded.document);
        entry->layerFileStamp = std::move(loaded.layerFileStamp);
        entry->shownFrame = {};
        paintDocumentDidChangeNotifier(entry->document, entry->document.bounds());
      }) | kdl::transform_error([&](const auto& e) {
        m_document.logger().error() << fmt::format(
          "Could not reload texture '{}' for painting: {}", materialName, e.msg);
      });

      if (entry->shownFrame != ShownFrame{})
      {
        // The file shows the first frame
        updateTexture(materialName, *entry, entry->document.bounds());
      }
    }
    else if (canShow(*texture))
    {
      updateTexture(materialName, *entry, entry->document.bounds());
    }
    else
    {
      m_document.logger().warn() << fmt::format(
        "Cannot show the unsaved changes to texture '{}' because its format has changed",
        materialName);
    }
  }
}

} // namespace tb::ui
