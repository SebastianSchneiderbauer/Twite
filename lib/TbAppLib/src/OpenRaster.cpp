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

#include "ui/OpenRaster.h"

#include "img/DecodeImage.h"
#include "img/EncodeImage.h"
#include "img/Image.h"
#include "paint/PaintDocument.h"

#include "kd/path_utils.h"
#include "kd/result.h"
#include "kd/string_utils.h"

#include <fmt/format.h>
#include <miniz.h>
#include <tinyxml2.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>
#include <vector>

namespace tb::ui
{
namespace
{

constexpr auto MimeType = std::string_view{"image/openraster"};
constexpr auto NormalBlending = std::string_view{"svg:src-over"};
constexpr auto MaxImageSize = 8192;
constexpr auto MaxThumbnailSize = 256;

Result<std::string> encodePng(
  const int width, const int height, std::vector<unsigned char> pixels)
{
  return img::encodeImage(
    img::Image{size_t(width), size_t(height), std::move(pixels)}, ".png");
}

Result<std::string> encodeThumbnail(
  const paint::PaintDocument& document, const std::vector<unsigned char>& pixels)
{
  const auto longSide = std::max(document.width(), document.height());
  const auto scaled = [&](const int size) {
    return longSide > MaxThumbnailSize ? std::max(1, size * MaxThumbnailSize / longSide)
                                       : size;
  };

  const auto width = scaled(document.width());
  const auto height = scaled(document.height());
  auto result = std::vector<unsigned char>{};
  result.reserve(size_t(width) * size_t(height) * 4);
  for (auto y = 0; y < height; ++y)
  {
    for (auto x = 0; x < width; ++x)
    {
      const auto sourceX = size_t(x) * size_t(document.width()) / size_t(width);
      const auto sourceY = size_t(y) * size_t(document.height()) / size_t(height);
      const auto* pixel =
        pixels.data() + (sourceY * size_t(document.width()) + sourceX) * 4;
      result.insert(result.end(), pixel, pixel + 4);
    }
  }
  return encodePng(width, height, std::move(result));
}

std::string layerFileName(const size_t index, const size_t frame)
{
  // Files without an animation keep the names that they always had
  return frame == 0 ? fmt::format("data/layer{}.png", index)
                    : fmt::format("data/frame{}_layer{}.png", frame + 1, index);
}

std::string frameName(const size_t frame)
{
  return fmt::format("Frame {}", frame + 1);
}

void addLayers(
  tinyxml2::XMLElement& stack, const paint::PaintDocument& document, const size_t frame)
{
  // The topmost layer comes first
  for (auto i = document.layers().size(); i > 0; --i)
  {
    const auto& layer = document.layers()[i - 1];
    auto* element = stack.GetDocument()->NewElement("layer");
    element->SetAttribute("name", layer.name().c_str());
    element->SetAttribute("src", layerFileName(i - 1, frame).c_str());
    element->SetAttribute("x", 0);
    element->SetAttribute("y", 0);
    element->SetAttribute(
      "opacity", fmt::format("{:.6f}", double(layer.opacity()) / 255.0).c_str());
    element->SetAttribute("visibility", layer.visible() ? "visible" : "hidden");
    element->SetAttribute("composite-op", std::string{NormalBlending}.c_str());
    stack.InsertEndChild(element);
  }
}

std::string makeStackXml(const paint::PaintDocument& document)
{
  auto xml = tinyxml2::XMLDocument{};
  xml.InsertEndChild(xml.NewDeclaration());

  auto* image = xml.NewElement("image");
  image->SetAttribute("version", "0.0.3");
  image->SetAttribute("w", document.width());
  image->SetAttribute("h", document.height());
  xml.InsertEndChild(image);

  auto* stack = xml.NewElement("stack");
  image->InsertEndChild(stack);

  if (document.frameCount() == 1)
  {
    addLayers(*stack, document, 0);
  }
  else
  {
    for (size_t frame = 0; frame < document.frameCount(); ++frame)
    {
      auto* group = xml.NewElement("stack");
      group->SetAttribute("name", frameName(frame).c_str());
      // Other programs show everything at once, so they should only see the first frame
      group->SetAttribute("visibility", frame == 0 ? "visible" : "hidden");
      addLayers(*group, document, frame);
      stack->InsertEndChild(group);
    }
  }

  auto printer = tinyxml2::XMLPrinter{};
  xml.Print(&printer);
  return printer.CStr();
}

class ZipWriter
{
private:
  mz_zip_archive m_archive;

public:
  ZipWriter()
  {
    mz_zip_zero_struct(&m_archive);
    mz_zip_writer_init_heap(&m_archive, 0, 0);
  }

  ~ZipWriter() { mz_zip_writer_end(&m_archive); }

  ZipWriter(const ZipWriter&) = delete;
  ZipWriter& operator=(const ZipWriter&) = delete;

  Result<void> add(const std::string& name, const std::string_view data)
  {
    // PNG files are compressed already, and the mime type must not be compressed
    const auto level = name.ends_with(".xml") ? MZ_DEFAULT_LEVEL : MZ_NO_COMPRESSION;
    return mz_zip_writer_add_mem(
             &m_archive, name.c_str(), data.data(), data.size(), mz_uint(level))
             ? Result<void>{kdl::void_success}
             : error();
  }

  Result<std::string> finish()
  {
    auto* data = static_cast<void*>(nullptr);
    auto size = size_t(0);
    if (!mz_zip_writer_finalize_heap_archive(&m_archive, &data, &size))
    {
      return error();
    }
    auto result = std::string{static_cast<const char*>(data), size};
    mz_free(data);
    return result;
  }

private:
  Error error()
  {
    return Error{fmt::format(
      "Could not write the layers: {}",
      mz_zip_get_error_string(mz_zip_get_last_error(&m_archive)))};
  }
};

class ZipReader
{
private:
  mz_zip_archive m_archive;
  bool m_valid;

public:
  explicit ZipReader(const std::string_view contents)
  {
    mz_zip_zero_struct(&m_archive);
    m_valid = mz_zip_reader_init_mem(&m_archive, contents.data(), contents.size(), 0);
  }

  ~ZipReader()
  {
    if (m_valid)
    {
      mz_zip_reader_end(&m_archive);
    }
  }

  ZipReader(const ZipReader&) = delete;
  ZipReader& operator=(const ZipReader&) = delete;

  Result<std::string> read(const std::string& name)
  {
    auto size = size_t(0);
    auto* data =
      m_valid ? mz_zip_reader_extract_file_to_heap(&m_archive, name.c_str(), &size, 0)
              : nullptr;
    if (!data)
    {
      return Error{fmt::format("The file has no readable {}", name)};
    }
    auto result = std::string{static_cast<const char*>(data), size};
    mz_free(data);
    return result;
  }
};

std::string attribute(
  const tinyxml2::XMLElement& element, const char* name, const char* defaultValue)
{
  const auto* value = element.Attribute(name);
  return value ? value : defaultValue;
}

Result<uint8_t> readOpacity(const tinyxml2::XMLElement& element)
{
  const auto opacity = kdl::str_to_double(attribute(element, "opacity", "1"));
  if (!opacity || !(*opacity >= 0.0 && *opacity <= 1.0))
  {
    return Error{"The file contains an invalid opacity"};
  }
  return uint8_t(std::lround(*opacity * 255.0));
}

/** Places an image on a transparent one of the given size and cuts off the rest. */
paint::PaintImage placeImage(
  const img::Image& source,
  const int width,
  const int height,
  const int offsetX,
  const int offsetY)
{
  auto pixels = std::vector<unsigned char>(size_t(width) * size_t(height) * 4);
  for (auto y = 0; y < height; ++y)
  {
    for (auto x = 0; x < width; ++x)
    {
      const auto sourceX = int64_t(x) - offsetX;
      const auto sourceY = int64_t(y) - offsetY;
      if (
        sourceX >= 0 && sourceX < int64_t(source.width) && sourceY >= 0
        && sourceY < int64_t(source.height))
      {
        std::copy_n(
          source.pixels.data() + (size_t(sourceY) * source.width + size_t(sourceX)) * 4,
          4,
          pixels.data() + (size_t(y) * size_t(width) + size_t(x)) * 4);
      }
    }
  }
  return paint::PaintImage{width, height, pixels};
}

class LayerReader
{
private:
  ZipReader& m_zip;
  int m_width;
  int m_height;
  std::vector<paint::PaintLayer> m_layers;

public:
  LayerReader(ZipReader& zip, const int width, const int height)
    : m_zip{zip}
    , m_width{width}
    , m_height{height}
  {
  }

  /** Reads the layers from top to bottom. */
  Result<void> readStack(const tinyxml2::XMLElement& stack, const bool visible)
  {
    for (const auto* element = stack.FirstChildElement(); element;
         element = element->NextSiblingElement())
    {
      const auto type = std::string_view{element->Name()};
      if (type != "stack" && type != "layer")
      {
        continue;
      }

      const auto blending = attribute(*element, "composite-op", "svg:src-over");
      if (blending != NormalBlending)
      {
        return Error{fmt::format("The blend mode {} is not supported", blending)};
      }

      const auto isVisible =
        visible && attribute(*element, "visibility", "visible") != "hidden";
      auto result =
        readOpacity(*element) | kdl::and_then([&](const auto opacity) -> Result<void> {
          if (type == "layer")
          {
            return readLayer(*element, isVisible, opacity);
          }
          if (opacity != 255)
          {
            return Error{"Translucent groups are not supported"};
          }
          return readStack(*element, isVisible);
        });
      if (result.is_error())
      {
        return result;
      }
    }
    return kdl::void_success;
  }

  Result<paint::PaintDocument> finish()
  {
    if (m_layers.empty())
    {
      return Error{"The file has no layers"};
    }
    std::ranges::reverse(m_layers);
    return paint::PaintDocument{std::move(m_layers)};
  }

private:
  Result<void> readLayer(
    const tinyxml2::XMLElement& element, const bool visible, const uint8_t opacity)
  {
    return m_zip.read(attribute(element, "src", ""))
           | kdl::and_then([](const auto& data) {
               return img::decodeImage(
                 reinterpret_cast<const unsigned char*>(data.data()), data.size());
             })
           | kdl::transform([&](const auto& image) {
               m_layers.emplace_back(
                 attribute(element, "name", "Layer"),
                 placeImage(
                   image,
                   m_width,
                   m_height,
                   element.IntAttribute("x"),
                   element.IntAttribute("y")),
                 visible,
                 opacity);
             });
  }
};

/** The groups with the frames of an animation, or nothing if there are other elements. */
std::vector<const tinyxml2::XMLElement*> findFrames(const tinyxml2::XMLElement& stack)
{
  auto result = std::vector<const tinyxml2::XMLElement*>{};
  for (const auto* element = stack.FirstChildElement(); element;
       element = element->NextSiblingElement())
  {
    const auto type = std::string_view{element->Name()};
    if (type == "stack" && attribute(*element, "name", "") == frameName(result.size()))
    {
      result.push_back(element);
    }
    else if (type == "stack" || type == "layer")
    {
      return {};
    }
  }
  return result.size() > 1 ? result : std::vector<const tinyxml2::XMLElement*>{};
}

/** Makes one animated document from one document per frame. */
Result<paint::PaintDocument> combineFrames(
  const std::vector<paint::PaintDocument>& documents)
{
  const auto haveSameLayers = [](const auto& lhs, const auto& rhs) {
    return std::ranges::equal(
      lhs.layers(), rhs.layers(), [](const auto& lhsLayer, const auto& rhsLayer) {
        return lhsLayer.name() == rhsLayer.name()
               && lhsLayer.visible() == rhsLayer.visible()
               && lhsLayer.opacity() == rhsLayer.opacity();
      });
  };
  if (!std::ranges::all_of(documents, [&](const auto& document) {
        return haveSameLayers(document, documents.front());
      }))
  {
    return Error{"The frames have different layers"};
  }

  auto layers = std::vector<paint::PaintLayer>{};
  for (size_t i = 0; i < documents.front().layers().size(); ++i)
  {
    auto images = std::vector<paint::PaintImage>{};
    for (const auto& document : documents)
    {
      images.push_back(document.layers()[i].image());
    }
    const auto& layer = documents.front().layers()[i];
    layers.emplace_back(
      layer.name(), std::move(images), layer.visible(), layer.opacity());
  }
  return paint::PaintDocument{std::move(layers), paint::AnimationSettings{}};
}

Result<paint::PaintDocument> readFrames(
  ZipReader& zip,
  const std::vector<const tinyxml2::XMLElement*>& frames,
  const int width,
  const int height)
{
  auto documents = std::vector<paint::PaintDocument>{};
  auto result = Result<void>{kdl::void_success};
  for (const auto* frame : frames)
  {
    result =
      std::move(result) | kdl::and_then([&]() {
        auto layerReader = LayerReader{zip, width, height};
        return layerReader.readStack(*frame, true)
               | kdl::and_then([&]() { return layerReader.finish(); });
      })
      | kdl::transform([&](auto document) { documents.push_back(std::move(document)); });
  }
  return std::move(result) | kdl::and_then([&]() { return combineFrames(documents); });
}

struct TextureFolderPath
{
  // Up to the texture folder, with the suffix, or empty if the texture isn't in one
  std::filesystem::path folder;
  std::filesystem::path file;
};

/** Puts the texture into a folder beside the texture folder. */
TextureFolderPath replaceTextureFolder(
  const std::filesystem::path& texturePath,
  const std::filesystem::path& textureFolder,
  const std::string& suffix)
{
  const auto folderName = kdl::path_to_lower(textureFolder.filename());
  const auto components =
    std::vector<std::filesystem::path>{texturePath.begin(), texturePath.end()};

  auto folderIndex = components.size();
  for (size_t i = 0; i + 1 < components.size(); ++i)
  {
    if (!folderName.empty() && kdl::path_to_lower(components[i]) == folderName)
    {
      folderIndex = i;
    }
  }

  auto result = TextureFolderPath{};
  for (size_t i = 0; i < components.size(); ++i)
  {
    result.file /= components[i];
    if (i == folderIndex)
    {
      result.file += suffix;
      result.folder = result.file;
    }
  }
  return result;
}

} // namespace

Result<std::string> encodeOpenRaster(const paint::PaintDocument& document)
{
  auto zip = ZipWriter{};
  auto result = zip.add("mimetype", MimeType) | kdl::and_then([&]() {
                  return zip.add("stack.xml", makeStackXml(document));
                });

  for (size_t frame = 0; frame < document.frameCount(); ++frame)
  {
    for (size_t i = 0; i < document.layers().size(); ++i)
    {
      result = std::move(result) | kdl::and_then([&]() {
                 return encodePng(
                   document.width(),
                   document.height(),
                   document.layers()[i].image(frame).pixels(document.bounds()));
               })
               | kdl::and_then(
                 [&](const auto& png) { return zip.add(layerFileName(i, frame), png); });
    }
  }

  const auto mergedPixels = document.flatten(document.bounds());
  return std::move(result) | kdl::and_then([&]() {
           return encodePng(document.width(), document.height(), mergedPixels);
         })
         | kdl::and_then([&](const auto& png) { return zip.add("mergedimage.png", png); })
         | kdl::and_then([&]() { return encodeThumbnail(document, mergedPixels); })
         | kdl::and_then(
           [&](const auto& png) { return zip.add("Thumbnails/thumbnail.png", png); })
         | kdl::and_then([&]() { return zip.finish(); });
}

Result<paint::PaintDocument> decodeOpenRaster(const std::string_view contents)
{
  auto zip = ZipReader{contents};
  return zip.read("stack.xml")
         | kdl::and_then([&](const auto& stackXml) -> Result<paint::PaintDocument> {
             auto xml = tinyxml2::XMLDocument{};
             xml.Parse(stackXml.data(), stackXml.size());

             const auto* image = xml.Error() ? nullptr : xml.FirstChildElement("image");
             const auto* stack = image ? image->FirstChildElement("stack") : nullptr;
             if (!stack)
             {
               return Error{"The file has no valid stack.xml"};
             }

             const auto width = image->IntAttribute("w");
             const auto height = image->IntAttribute("h");
             if (
               width <= 0 || height <= 0 || width > MaxImageSize || height > MaxImageSize)
             {
               return Error{fmt::format("Invalid image size: {} x {}", width, height)};
             }

             if (const auto frames = findFrames(*stack); !frames.empty())
             {
               return readFrames(zip, frames, width, height);
             }

             auto layerReader = LayerReader{zip, width, height};
             return layerReader.readStack(*stack, true)
                    | kdl::and_then([&]() { return layerReader.finish(); });
           });
}

std::filesystem::path layerSourcePath(
  const std::filesystem::path& texturePath, const std::filesystem::path& textureFolder)
{
  return replaceTextureFolder(texturePath, textureFolder, "_src")
    .file.replace_extension(".ora");
}

std::optional<AnimationPaths> animationPaths(
  const std::filesystem::path& texturePath, const std::filesystem::path& textureFolder)
{
  auto result = replaceTextureFolder(texturePath, textureFolder, "_anim");
  return !result.folder.empty()
           ? std::optional{AnimationPaths{
               std::move(result.folder), result.file.replace_extension(".png")}}
           : std::nullopt;
}

} // namespace tb::ui
