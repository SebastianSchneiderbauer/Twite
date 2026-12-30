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

#include "fs/TestEnvironment.h"
#include "gl/Material.h"
#include "gl/MockGl.h"
#include "gl/ResourceManager.h"
#include "gl/TestUtils.h"
#include "gl/Texture.h"
#include "img/DecodeImage.h"
#include "img/Image.h"
#include "mdl/AssetManager.h"
#include "mdl/EnvironmentConfig.h"
#include "mdl/GameConfigFixture.h"
#include "mdl/Map.h"
#include "mdl/MapFormat.h"
#include "mdl/Map_Assets.h"
#include "mdl/MaterialManager.h"
#include "mdl/TestUtils.h"
#include "paint/PaintDocument.h"
#include "ui/GodotMaterial.h"
#include "ui/MapDocument.h"
#include "ui/OpenRaster.h"
#include "ui/PaintSession.h"

#include "kd/result.h"
#include "kd/task_manager.h"

#include <algorithm>
#include <map>
#include <string>
#include <vector>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace tb::ui
{
namespace
{

using Pixels = std::vector<unsigned char>;

const auto Red = RgbaB{255, 0, 0, 255};
const auto Green = RgbaB{0, 255, 0, 255};
const auto Blue = RgbaB{0, 0, 255, 255};

/** An uncompressed TGA image that is filled with one colour. */
std::string makeTga(const int width, const int height, const RgbaB& color)
{
  auto result = std::string(18, '\0');
  result[2] = 2;
  result[12] = char(width);
  result[14] = char(height);
  result[16] = 32;
  result[17] = 0x28;
  for (auto i = 0; i < width * height; ++i)
  {
    result += char(color.get<ColorChannel::b>());
    result += char(color.get<ColorChannel::g>());
    result += char(color.get<ColorChannel::r>());
    result += char(color.get<ColorChannel::a>());
  }
  return result;
}

/** Keeps the pixels of the first mip level of every texture, like a graphics card. */
struct FakeTextures
{
  struct Image
  {
    int width;
    Pixels pixels;
  };

  gl::MockGl gl;
  GLuint current = 0;
  std::map<GLuint, Image> images;

  FakeTextures()
  {
    gl::installTextureUploadSupport(gl);
    gl.onDeleteTextures = [](GLsizei, const GLuint*) {};
    gl.onBindTexture = [&](GLenum, const GLuint id) { current = id; };
    gl.onTexImage2D = [&](
                        GLenum,
                        const GLint mipLevel,
                        GLint,
                        const GLsizei width,
                        const GLsizei height,
                        GLint,
                        GLenum,
                        GLenum,
                        const GLvoid* data) {
      if (mipLevel == 0)
      {
        const auto* bytes = static_cast<const unsigned char*>(data);
        images[current] = {width, Pixels(bytes, bytes + width * height * 4)};
      }
    };
    gl.onTexSubImage2D = [&](
                           GLenum,
                           const GLint mipLevel,
                           const GLint x,
                           const GLint y,
                           const GLsizei width,
                           const GLsizei height,
                           GLenum,
                           GLenum,
                           const GLvoid* data) {
      if (mipLevel == 0)
      {
        const auto* bytes = static_cast<const unsigned char*>(data);
        auto& image = images[current];
        for (auto row = 0; row < height; ++row)
        {
          std::copy_n(
            bytes + row * width * 4,
            width * 4,
            image.pixels.data() + ((y + row) * image.width + x) * 4);
        }
      }
    };
  }

  RgbaB pixel(const gl::Material& material, const int x, const int y)
  {
    material.activate(gl, GL_NEAREST, GL_NEAREST);
    const auto& image = images.at(current);
    const auto* bytes = image.pixels.data() + (y * image.width + x) * 4;
    return RgbaB{bytes[0], bytes[1], bytes[2], bytes[3]};
  }
};

RgbaB documentPixel(const paint::PaintDocument& document, const int x, const int y)
{
  const auto pixels = document.flatten({x, y, 1, 1});
  return RgbaB{pixels[0], pixels[1], pixels[2], pixels[3]};
}

} // namespace

TEST_CASE("PaintSession")
{
  auto env = fs::TestEnvironment{[](auto& e) {
    e.createDirectory("textures");
    e.createFile("textures/wall.tga", makeTga(8, 4, Blue));
    e.createFile("textures/broken.tga", "not an image");
  }};

  auto gameInfo = mdl::DefaultGameInfo;
  gameInfo.gameConfig.materialConfig.extensions = {".tga"};
  gameInfo.gameConfig.materialConfig.palette = std::filesystem::path{};
  gameInfo.gamePathPreference =
    Preference<std::filesystem::path>{"Tests/PaintSession/Path", env.dir()};

  const auto environmentConfig = mdl::EnvironmentConfig{};
  auto taskManager = createTestTaskManager();
  auto resourceManager = gl::ResourceManager{};
  auto textures = FakeTextures{};

  const auto processResources = [&]() {
    gl::processResourcesSync(
      resourceManager, gl::ProcessContext{textures.gl, [](auto, auto) {}});
  };

  auto document = MapDocument::createDocument(
                    environmentConfig,
                    gameInfo,
                    mdl::MapFormat::Valve,
                    vm::bbox3d{8192.0},
                    *taskManager,
                    resourceManager)
                  | kdl::value();

  const auto wall = [&]() -> const gl::Material& {
    const auto* material =
      document->map().assetManager().materialManager().material("wall");
    REQUIRE(material != nullptr);
    return *material;
  };

  const auto paintPixel = [](const int x, const int y, const RgbaB& color) {
    return [=](paint::PaintDocument& paintDocument) {
      paintDocument.beginStroke(0);
      const auto rect =
        paintDocument.draw([&](auto& image) { return image.setPixel(x, y, color); });
      paintDocument.endStroke();
      return rect;
    };
  };
  const auto undo = [](paint::PaintDocument& paintDocument) {
    return paintDocument.undo();
  };

  auto session = PaintSession{*document};

  SECTION("open")
  {
    processResources();

    SECTION("loads the pixels of the texture file")
    {
      const auto* paintDocument = session.open("wall") | kdl::value();
      CHECK(paintDocument->bounds() == paint::PaintRect{0, 0, 8, 4});
      CHECK(documentPixel(*paintDocument, 7, 3) == Blue);
      CHECK(!session.isModified("wall"));
    }

    SECTION("returns the same document again")
    {
      const auto* paintDocument = session.open("wall") | kdl::value();
      CHECK((session.open("WALL") | kdl::value()) == paintDocument);
      CHECK(session.document("wall") == paintDocument);
    }

    SECTION("fails for missing and broken textures")
    {
      CHECK(session.open("missing").is_error());
      CHECK(session.open("broken").is_error());
      CHECK(session.document("broken") == nullptr);
    }
  }

  SECTION("close")
  {
    REQUIRE(session.open("wall").is_success());

    SECTION("forgets a document without changes")
    {
      session.close("WALL");
      CHECK(session.document("wall") == nullptr);
    }

    SECTION("keeps a document with an undo history")
    {
      session.edit("wall", paintPixel(2, 1, Red));
      session.close("wall");
      CHECK(session.document("wall") != nullptr);

      session.edit("wall", undo);
      session.close("wall");
      CHECK(session.document("wall") != nullptr);
    }
  }

  SECTION("paintDocumentDidChangeNotifier")
  {
    processResources();
    const auto* paintDocument = session.open("wall") | kdl::value();

    auto rects = std::vector<paint::PaintRect>{};
    const auto connection =
      NotifierConnection{session.paintDocumentDidChangeNotifier.connect(
        [&](const auto& changedDocument, const auto& rect) {
          CHECK(&changedDocument == paintDocument);
          rects.push_back(rect);
        })};

    session.edit("wall", paintPixel(2, 1, Red));
    CHECK(rects == std::vector{paint::PaintRect{2, 1, 1, 1}});

    session.edit("wall", undo);
    rects.clear();
    env.createFileAtomically("textures/wall.tga", makeTga(4, 4, Green));
    mdl::reloadAssets(document->map());
    processResources();
    CHECK(rects == std::vector{paint::PaintRect{0, 0, 4, 4}});
  }

  SECTION("edit")
  {
    SECTION("updates the texture and nothing else")
    {
      processResources();
      REQUIRE(session.open("wall").is_success());

      session.edit("wall", paintPixel(2, 1, Red));
      CHECK(session.isModified("wall"));
      CHECK(textures.pixel(wall(), 2, 1) == Blue);

      processResources();
      CHECK(textures.pixel(wall(), 2, 1) == Red);
      CHECK(textures.pixel(wall(), 3, 1) == Blue);
      CHECK(textures.pixel(wall(), 2, 2) == Blue);
    }

    SECTION("undo restores the texture")
    {
      processResources();
      REQUIRE(session.open("wall").is_success());

      session.edit("wall", paintPixel(2, 1, Red));
      processResources();
      session.edit("wall", undo);
      processResources();

      CHECK(textures.pixel(wall(), 2, 1) == Blue);
      CHECK(!session.isModified("wall"));
    }

    SECTION("erased pixels turn the texture into a cut-out")
    {
      const auto Clear = RgbaB{0, 0, 0, 0};
      processResources();
      REQUIRE(session.open("wall").is_success());
      REQUIRE(wall().texture()->alphaDomain() == img::ImageAlphaDomain::Opaque);

      SECTION("during the stroke")
      {
        session.edit("wall", [&](auto& paintDocument) {
          paintDocument.beginStroke(0);
          return paintDocument.draw(
            [&](auto& image) { return image.setPixel(2, 1, Clear); });
        });
        CHECK(wall().texture()->alphaDomain() == img::ImageAlphaDomain::Binary);

        session.edit("wall", [&](auto& paintDocument) {
          return paintDocument.draw(
            [&](auto& image) { return image.setPixel(2, 1, Red); });
        });
        session.edit("wall", [](auto& paintDocument) {
          paintDocument.endStroke();
          return paint::PaintRect{};
        });
        CHECK(wall().texture()->alphaDomain() == img::ImageAlphaDomain::Opaque);
      }

      SECTION("until it's undone")
      {
        session.edit("wall", paintPixel(2, 1, Clear));
        CHECK(wall().texture()->alphaDomain() == img::ImageAlphaDomain::Binary);
        session.edit("wall", undo);
        CHECK(wall().texture()->alphaDomain() == img::ImageAlphaDomain::Opaque);
      }

      SECTION("translucent pixels blend instead")
      {
        session.edit("wall", paintPixel(3, 1, RgbaB{255, 0, 0, 128}));
        session.edit("wall", paintPixel(2, 1, Clear));
        CHECK(wall().texture()->alphaDomain() == img::ImageAlphaDomain::Graduated);
      }
    }

    SECTION("changes made before the texture is loaded show up later")
    {
      REQUIRE(wall().texture() == nullptr);
      REQUIRE(session.open("wall").is_success());

      session.edit("wall", paintPixel(2, 1, Red));
      processResources();
      CHECK(textures.pixel(wall(), 2, 1) == Red);
      CHECK(textures.pixel(wall(), 3, 1) == Blue);
    }
  }

  SECTION("resize")
  {
    processResources();
    REQUIRE(session.open("wall").is_success());

    auto processedCount = 0;
    auto connection = NotifierConnection{};
    connection +=
      document->resourcesWereProcessedNotifier.connect([&](const auto& resourceIds) {
        const auto* texture = wall().texture();
        if (
          texture && texture->isReady()
          && std::ranges::count(resourceIds, wall().textureResource().id()) > 0)
        {
          // Faces that are measured now must fit the pixels on the graphics card
          CHECK(int(texture->width()) == session.document("wall")->width());
          CHECK(textures.pixel(wall(), 0, 0) == Blue);
          ++processedCount;
        }
      });

    session.edit("wall", paintPixel(3, 1, Red));
    processResources();
    REQUIRE(processedCount == 0);

    const auto resize = [](const paint::PaintRect& area) {
      return
        [=](paint::PaintDocument& paintDocument) { return paintDocument.resize(area); };
    };
    session.edit("wall", resize({0, 0, 16, 2}));
    processResources();
    CHECK(processedCount == 1);
    CHECK(wall().texture()->width() == 16);
    CHECK(wall().texture()->height() == 2);
    CHECK(wall().texture()->alphaDomain() == img::ImageAlphaDomain::Binary);
    CHECK(textures.pixel(wall(), 3, 1) == Red);
    CHECK(textures.pixel(wall(), 7, 1) == Blue);
    CHECK(textures.pixel(wall(), 8, 1) == RgbaB{0, 0, 0, 0});

    session.edit("wall", paintPixel(15, 1, Green));
    processResources();
    CHECK(processedCount == 1);
    CHECK(textures.pixel(wall(), 15, 1) == Green);

    SECTION("undo")
    {
      session.edit("wall", undo);
      session.edit("wall", undo);
      processResources();
      CHECK(processedCount == 2);
      CHECK(wall().texture()->width() == 8);
      CHECK(textures.pixel(wall(), 7, 3) == Blue);
      CHECK(wall().texture()->alphaDomain() == img::ImageAlphaDomain::Opaque);
    }

    SECTION("reloading the assets before saving")
    {
      mdl::reloadAssets(document->map());
      processResources();
      processResources();
      CHECK(wall().texture()->width() == 16);
      CHECK(textures.pixel(wall(), 15, 1) == Green);
    }

    SECTION("save")
    {
      REQUIRE(session.save("wall").is_success());
      CHECK(!session.isModified("wall"));

      mdl::reloadAssets(document->map());
      processResources();
      CHECK(wall().texture()->width() == 16);
      CHECK(textures.pixel(wall(), 15, 1) == Green);
      CHECK(session.document("wall")->canUndo());

      auto otherSession = PaintSession{*document};
      const auto* savedDocument = otherSession.open("wall") | kdl::value();
      CHECK(savedDocument->bounds() == paint::PaintRect{0, 0, 16, 2});

      // The saved file is still there
      session.edit("wall", undo);
      session.edit("wall", undo);
      processResources();
      CHECK(session.isModified("wall"));
      CHECK(wall().texture()->width() == 8);
    }

    SECTION("a draft")
    {
      REQUIRE(session.create("new", 4, 4).is_success());
      session.edit("new", resize({0, 0, 6, 4}));
      REQUIRE(session.create("other", 4, 4).is_success());
      processResources();
      processResources();
      const auto* draft =
        document->map().assetManager().materialManager().material("new");
      REQUIRE(draft != nullptr);
      CHECK(draft->texture()->width() == 6);
    }
  }

  SECTION("fork")
  {
    processResources();
    REQUIRE(session.open("wall").is_success());

    const auto material = [&](const std::string& name) -> const gl::Material& {
      const auto* result =
        document->map().assetManager().materialManager().material(name);
      REQUIRE(result != nullptr);
      return *result;
    };

    SECTION("moves unsaved changes to the draft")
    {
      session.edit("wall", paintPixel(2, 1, Red));
      processResources();
      REQUIRE(textures.pixel(wall(), 2, 1) == Red);

      REQUIRE(session.fork("wall", "base/wall_2").is_success());
      processResources();

      // the original is as it was before
      CHECK(env.loadBinaryFile("textures/wall.tga") == makeTga(8, 4, Blue));
      CHECK(!session.isModified("wall"));
      CHECK(!session.document("wall")->canUndo());
      CHECK(documentPixel(*session.document("wall"), 2, 1) == Blue);
      CHECK(textures.pixel(wall(), 2, 1) == Blue);

      CHECK(!env.directoryExists("textures/base"));
      CHECK(session.isDraft("base/wall_2"));
      CHECK(session.isModified("base/wall_2"));
      CHECK(textures.pixel(material("base/wall_2"), 2, 1) == Red);
      CHECK(textures.pixel(material("base/wall_2"), 3, 1) == Blue);

      session.edit("base/wall_2", undo);
      processResources();
      CHECK(textures.pixel(material("base/wall_2"), 2, 1) == Blue);
      CHECK(!session.isModified("wall"));
    }

    SECTION("a saved texture keeps its undo history")
    {
      session.edit("wall", paintPixel(2, 1, Red));
      REQUIRE(session.save("wall").is_success());

      REQUIRE(session.fork("wall", "wall_2").is_success());
      processResources();
      CHECK(session.document("wall")->canUndo());
      CHECK(!session.document("wall_2")->canUndo());
      CHECK(documentPixel(*session.document("wall_2"), 2, 1) == Red);
    }

    SECTION("a draft stays as it is")
    {
      REQUIRE(session.fork("wall", "wall_2").is_success());
      session.edit("wall_2", paintPixel(2, 1, Red));
      REQUIRE(session.fork("wall_2", "wall_3").is_success());
      CHECK(session.document("wall_2")->canUndo());
      CHECK(documentPixel(*session.document("wall_3"), 2, 1) == Red);
      CHECK(session.drafts() == std::vector<std::string>{"wall_2", "wall_3"});
    }

    SECTION("changes nothing if the name is in use")
    {
      session.edit("wall", paintPixel(2, 1, Red));
      CHECK(session.fork("wall", "broken").is_error());
      CHECK(session.isModified("wall"));
      CHECK(env.loadBinaryFile("textures/broken.tga") == "not an image");
    }
  }

  SECTION("create")
  {
    CHECK(session.create("wall", 4, 4).is_error());
    CHECK(env.loadBinaryFile("textures/wall.tga") == makeTga(8, 4, Blue));

    REQUIRE(session.create("base/blank", 6, 3).is_success());
    const auto* paintDocument = session.open("base/blank") | kdl::value();
    CHECK(paintDocument->bounds() == paint::PaintRect{0, 0, 6, 3});
    CHECK(documentPixel(*paintDocument, 5, 2) == RgbaB{128, 128, 128, 255});
    CHECK(session.isDraft("base/blank"));
    CHECK(!paintDocument->canUndo());

    auto image = paint::PaintImage{2, 1};
    image.setPixel(1, 0, Red);
    REQUIRE(session.create("base/image", std::move(image)).is_success());
    const auto* imageDocument = session.open("base/image") | kdl::value();
    CHECK(imageDocument->bounds() == paint::PaintRect{0, 0, 2, 1});
    CHECK(documentPixel(*imageDocument, 1, 0) == Red);
    CHECK(documentPixel(*imageDocument, 0, 0) == RgbaB{0, 0, 0, 0});

    auto layers = std::vector<paint::PaintLayer>{};
    layers.emplace_back("Bottom", paint::PaintImage{3, 2});
    layers.emplace_back("Top", paint::PaintImage{3, 2});
    REQUIRE(session.create("base/layers", paint::PaintDocument{std::move(layers)})
              .is_success());
    CHECK(session.document("base/layers")->layers().size() == 2);
    CHECK(!env.directoryExists("textures/base"));
  }

  SECTION("drafts")
  {
    const auto exists = [&](const std::string& name) {
      return document->map().assetManager().materialManager().material(name) != nullptr;
    };

    processResources();
    REQUIRE(session.create("base/new", 4, 4).is_success());
    session.edit("base/new", paintPixel(1, 1, Red));

    SECTION("are never forgotten")
    {
      session.edit("base/new", undo);
      session.close("base/new");
      CHECK(session.isDraft("base/new"));
      CHECK(session.modifiedMaterials() == std::vector<std::string>{"base/new"});
      CHECK(!session.fileWasChanged("base/new"));

      mdl::reloadAssets(document->map());
      processResources();
      CHECK(session.isDraft("base/new"));
      CHECK(exists("base/new"));
    }

    SECTION("are saved under their own name")
    {
      REQUIRE(session.checkDraftName("base/new", "base/new").is_success());
      REQUIRE(session.saveDraft("base/new", "base/new").is_success());
      processResources();

      CHECK(env.fileExists("textures/base/new.tga"));
      CHECK(!session.isDraft("base/new"));
      CHECK(!session.isModified("base/new"));
      CHECK(session.document("base/new")->canUndo());
      CHECK(!session.fileWasChanged("base/new"));

      session.edit("base/new", undo);
      CHECK(session.isModified("base/new"));
      CHECK(session.save("base/new").is_success());
    }

    SECTION("are saved under another name")
    {
      CHECK(session.checkDraftName("base/new", "wall").is_error());
      CHECK(session.saveDraft("base/new", "wall").is_error());
      CHECK(session.isDraft("base/new"));

      auto names = std::vector<std::string>{};
      auto connection = session.materialWasRenamedNotifier.connect(
        [&](const auto& oldName, const auto& newName) { names = {oldName, newName}; });
      REQUIRE(session.saveDraft("base/new", "other/name").is_success());
      processResources();

      CHECK(names == std::vector<std::string>{"base/new", "other/name"});
      CHECK(env.fileExists("textures/other/name.tga"));
      CHECK(!exists("base/new"));
      CHECK(session.document("base/new") == nullptr);
      CHECK(documentPixel(*session.document("other/name"), 1, 1) == Red);
      CHECK(session.document("other/name")->canUndo());
    }

    SECTION("can be discarded")
    {
      auto names = std::vector<std::string>{};
      auto connection = session.materialWillBeRemovedNotifier.connect(
        [&](const auto& name) { names.push_back(name); });
      session.discardDraft("base/new");
      CHECK(names == std::vector<std::string>{"base/new"});
      CHECK(!exists("base/new"));
      CHECK(session.document("base/new") == nullptr);
      CHECK(!env.directoryExists("textures/base"));
    }
  }

  SECTION("rename")
  {
    processResources();
    REQUIRE(session.open("wall").is_success());
    session.edit("wall", paintPixel(2, 1, Red));

    CHECK(session.checkNewName("wall", "broken").is_error());
    CHECK(session.checkNewName("wall", "a b").is_error());
    CHECK(session.rename("wall", "broken").is_error());
    CHECK(env.fileExists("textures/wall.tga"));

    SECTION("keeps unsaved changes")
    {
      REQUIRE(session.rename("wall", "base/brick").is_success());
      processResources();
      CHECK(!env.fileExists("textures/wall.tga"));
      CHECK(env.loadBinaryFile("textures/base/brick.tga") == makeTga(8, 4, Blue));
      CHECK(session.document("wall") == nullptr);
      REQUIRE(session.isModified("base/brick"));
      CHECK(documentPixel(*session.document("base/brick"), 2, 1) == Red);
      CHECK(!session.fileWasChanged("base/brick"));
      CHECK(session.save("base/brick").is_success());
    }

    SECTION("still notices the changes of another program")
    {
      env.createFile("textures/wall.tga", makeTga(8, 4, Red));
      REQUIRE(session.fileWasChanged("wall"));
      REQUIRE(session.rename("wall", "brick").is_success());
      CHECK(session.fileWasChanged("brick"));
    }
  }

  SECTION("remove")
  {
    processResources();
    REQUIRE(session.open("wall").is_success());

    CHECK(
      session.remove("wall", [](const auto&) -> Result<void> { return Error{"In use"}; })
        .is_error());
    CHECK(session.document("wall") != nullptr);

    auto paths = std::vector<std::filesystem::path>{};
    REQUIRE(session
              .remove(
                "wall",
                [&](const auto& path) -> Result<void> {
                  paths.push_back(path.filename());
                  std::filesystem::remove(path);
                  return kdl::void_success;
                })
              .is_success());
    CHECK(paths == std::vector<std::filesystem::path>{"wall.tga"});
    CHECK(session.document("wall") == nullptr);
    CHECK(session.ownTexturePath("wall").is_error());
  }

  SECTION("layers")
  {
    const auto makeLayers = [](const RgbaB& bottomColor) {
      auto bottom = paint::PaintImage{8, 4};
      bottom.fillRect(bottom.bounds(), bottomColor);
      auto layers = std::vector<paint::PaintLayer>{};
      layers.emplace_back("Bottom", std::move(bottom));
      layers.emplace_back("Top", paint::PaintImage{8, 4});
      return encodeOpenRaster(paint::PaintDocument{std::move(layers)}) | kdl::value();
    };
    const auto addLayer = [](paint::PaintDocument& paintDocument) {
      return paintDocument.addLayer(1, "Dirt");
    };
    const auto paintTop = [](paint::PaintDocument& paintDocument) {
      paintDocument.beginStroke(paintDocument.layers().size() - 1);
      const auto rect =
        paintDocument.draw([](auto& image) { return image.setPixel(2, 1, Red); });
      paintDocument.endStroke();
      return rect;
    };
    const auto layerFile = std::filesystem::path{"textures_src/wall.ora"};
    processResources();

    SECTION("a texture without layers has no layer file")
    {
      REQUIRE(session.open("wall").is_success());
      session.edit("wall", paintTop);
      REQUIRE(session.save("wall").is_success());
      CHECK(!env.directoryExists("textures_src"));
    }

    SECTION("a single layer with its own name has a layer file")
    {
      REQUIRE(session.open("wall").is_success());
      session.edit("wall", [](auto& paintDocument) {
        return paintDocument.setLayerName(0, "Bricks");
      });
      REQUIRE(session.save("wall").is_success());

      auto otherSession = PaintSession{*document};
      const auto* otherDocument = otherSession.open("wall") | kdl::value();
      CHECK(otherDocument->layers().front().name() == "Bricks");
    }

    SECTION("are saved and opened again")
    {
      REQUIRE(session.open("wall").is_success());
      session.edit("wall", addLayer);
      session.edit("wall", paintTop);
      REQUIRE(session.save("wall").is_success());
      CHECK(!session.isModified("wall"));
      CHECK(!session.fileWasChanged("wall"));
      CHECK(env.fileExists(layerFile));

      auto otherSession = PaintSession{*document};
      const auto* otherDocument = otherSession.open("wall") | kdl::value();
      REQUIRE(otherDocument->layers().size() == 2);
      CHECK(otherDocument->layers()[1].name() == "Dirt");
      CHECK(otherDocument->layers()[0].image().pixel(2, 1) == Blue);
      CHECK(otherDocument->layers()[1].image().pixel(2, 1) == Red);

      // merging everything into one layer must not leave the old layers behind
      session.edit("wall", undo);
      session.edit("wall", undo);
      REQUIRE(session.save("wall").is_success());
      const auto saved = decodeOpenRaster(env.loadBinaryFile(layerFile)) | kdl::value();
      CHECK(saved.layers().size() == 1);
    }

    SECTION("a failed save changes nothing in the texture")
    {
      REQUIRE(session.open("wall").is_success());
      session.edit("wall", addLayer);
      env.createFile("textures_src", "not a folder");
      CHECK(session.save("wall").is_error());
      CHECK(session.isModified("wall"));
      CHECK(env.loadBinaryFile("textures/wall.tga") == makeTga(8, 4, Blue));
    }

    SECTION("that don't look like the texture are left alone")
    {
      env.createDirectory("textures_src");
      const auto contents = GENERATE_COPY(makeLayers(Green), std::string{"broken"});
      env.createBinaryFile(layerFile, contents);

      const auto* paintDocument = session.open("wall") | kdl::value();
      CHECK(paintDocument->layers().size() == 1);
      CHECK(documentPixel(*paintDocument, 0, 0) == Blue);

      session.edit("wall", paintTop);
      CHECK(!session.fileWasChanged("wall"));
      REQUIRE(session.save("wall").is_success());
      CHECK(env.loadBinaryFile(layerFile) == contents);

      // now the file has to be replaced
      session.edit("wall", addLayer);
      CHECK(session.fileWasChanged("wall"));
      REQUIRE(session.save("wall").is_success());
      CHECK(!session.fileWasChanged("wall"));
      CHECK(env.loadBinaryFile("textures_src/wall.ora.bak") == contents);
    }

    SECTION("changed by another program")
    {
      env.createDirectory("textures_src");
      env.createBinaryFile(layerFile, makeLayers(Blue));
      REQUIRE((session.open("wall") | kdl::value())->layers().size() == 2);

      SECTION("before saving")
      {
        session.edit("wall", paintTop);
        CHECK(!session.fileWasChanged("wall"));
        env.createBinaryFile(layerFile, "changed");
        CHECK(session.fileWasChanged("wall"));
      }

      SECTION("together with the texture")
      {
        env.createBinaryFile(layerFile, makeLayers(Green));
        env.createFileAtomically("textures/wall.tga", makeTga(8, 4, Green));
        mdl::reloadAssets(document->map());
        processResources();
        CHECK(session.document("wall")->layers().size() == 2);
        CHECK(documentPixel(*session.document("wall"), 0, 0) == Green);
        CHECK(!session.fileWasChanged("wall"));
      }
    }

    SECTION("move to a fork")
    {
      REQUIRE(session.open("wall").is_success());
      session.edit("wall", addLayer);
      session.edit("wall", paintTop);
      REQUIRE(session.fork("wall", "base/copy").is_success());
      REQUIRE(session.saveDraft("base/copy", "base/copy").is_success());
      processResources();

      CHECK(session.document("wall")->layers().size() == 1);
      CHECK(!env.fileExists(layerFile));
      CHECK(env.fileExists("textures_src/base/copy.ora"));
      CHECK(session.document("base/copy")->layers().size() == 2);
      CHECK(!session.fileWasChanged("base/copy"));

      auto otherSession = PaintSession{*document};
      CHECK((otherSession.open("base/copy") | kdl::value())->layers().size() == 2);
    }
  }

  SECTION("save")
  {
    const auto redo = [](paint::PaintDocument& paintDocument) {
      return paintDocument.redo();
    };

    processResources();
    REQUIRE(session.open("wall").is_success());
    CHECK(session.checkSavable("wall").is_success());
    session.edit("wall", paintPixel(2, 1, Red));
    CHECK(session.modifiedMaterials() == std::vector<std::string>{"wall"});

    SECTION("writes the pixels and keeps the undo history")
    {
      REQUIRE(session.save("WALL").is_success());
      CHECK(!session.isModified("wall"));
      CHECK(session.modifiedMaterials().empty());
      CHECK(!session.fileWasChanged("wall"));
      CHECK(env.loadBinaryFile("textures/wall.tga.bak") == makeTga(8, 4, Blue));

      const auto* paintDocument = session.document("wall");
      session.close("wall");
      REQUIRE(session.document("wall") == paintDocument);

      const auto oldId = wall().textureResource().id();
      mdl::reloadAssets(document->map());
      processResources();
      REQUIRE(!(wall().textureResource().id() == oldId));
      CHECK(textures.pixel(wall(), 2, 1) == Red);

      session.edit("wall", undo);
      processResources();
      CHECK(session.isModified("wall"));
      CHECK(textures.pixel(wall(), 2, 1) == Blue);

      session.edit("wall", redo);
      CHECK(!session.isModified("wall"));

      // another session reads what was saved
      auto otherSession = PaintSession{*document};
      const auto* otherDocument = otherSession.open("wall") | kdl::value();
      CHECK(documentPixel(*otherDocument, 2, 1) == Red);
      CHECK(documentPixel(*otherDocument, 3, 1) == Blue);
    }

    SECTION("notices if the file was changed")
    {
      CHECK(!session.fileWasChanged("wall"));
      env.createFileAtomically("textures/wall.tga", makeTga(4, 4, Green));
      CHECK(session.fileWasChanged("wall"));

      // reloading keeps the unsaved changes, so the conflict remains
      mdl::reloadAssets(document->map());
      processResources();
      CHECK(session.fileWasChanged("wall"));

      REQUIRE(session.save("wall").is_success());
      CHECK(!session.fileWasChanged("wall"));
    }

    SECTION("stays modified if saving fails")
    {
      std::filesystem::remove(env.dir() / "textures/wall.tga");
      CHECK(session.save("wall").is_error());
      CHECK(session.isModified("wall"));
    }
  }

  SECTION("animation")
  {
    const auto materialFile = "textures/wall.tres";
    const auto stripFile = "textures_anim/wall.png";
    const auto settings = paint::AnimationSettings{4.0, 0.0, 16.0, 0.5};
    const auto foreignMaterial =
      std::string{"[gd_resource type=\"StandardMaterial3D\" format=3]\n\n[resource]\n"};

    const auto animate = [&](paint::PaintDocument& paintDocument) {
      return paintDocument.setAnimation(settings);
    };
    const auto addRedFrame = [](paint::PaintDocument& paintDocument) {
      const auto rect = paintDocument.duplicateFrame(0);
      paintDocument.beginStroke(0, 1);
      paintDocument.draw([](auto& image) { return image.fillRect(image.bounds(), Red); });
      paintDocument.endStroke();
      return rect;
    };
    const auto framePixel = [](const auto& paintDocument, const size_t frame) {
      const auto pixels = paintDocument.flatten({0, 0, 1, 1}, frame);
      return RgbaB{pixels[0], pixels[1], pixels[2], pixels[3]};
    };
    const auto openInOtherSession = [&](const auto& name, const auto& check) {
      auto otherSession = PaintSession{*document};
      check(*(otherSession.open(name) | kdl::value()));
    };

    processResources();

    SECTION("needs a Godot project")
    {
      REQUIRE(session.open("wall").is_success());
      CHECK(session.checkAnimatable("wall").is_error());

      session.edit("wall", animate);
      CHECK(session.save("wall").is_error());
      CHECK(session.isModified("wall"));
      CHECK(!env.directoryExists("textures_anim"));
    }

    env.createFile("project.godot", "");

    SECTION("never touches the materials of others")
    {
      env.createFile(materialFile, foreignMaterial);
      REQUIRE(session.open("wall").is_success());
      CHECK(session.document("wall")->animation() == std::nullopt);
      CHECK(session.checkAnimatable("wall").is_error());

      session.edit("wall", paintPixel(0, 0, Red));
      CHECK(!session.fileWasChanged("wall"));
      CHECK(session.save("wall").is_success());

      session.edit("wall", animate);
      CHECK(session.save("wall").is_error());
      session.edit("wall", undo);
      CHECK(session.save("wall").is_success());
      CHECK(env.loadFile(materialFile) == foreignMaterial);
    }

    SECTION("replaced by the material of someone else")
    {
      REQUIRE(session.open("wall").is_success());
      session.edit("wall", animate);
      REQUIRE(session.save("wall").is_success());

      env.createFileAtomically(materialFile, foreignMaterial);
      CHECK(session.fileWasChanged("wall"));
      CHECK(session.save("wall").is_error());

      session.edit(
        "wall", [](auto& paintDocument) { return paintDocument.removeAnimation(); });
      CHECK(session.save("wall").is_success());
      CHECK(env.loadFile(materialFile) == foreignMaterial);
    }

    SECTION("refuses strips that are too wide")
    {
      REQUIRE(session.open("wall").is_success());
      session.edit("wall", animate);
      session.edit("wall", [](auto& paintDocument) {
        while (paintDocument.frameCount() * 8 <= size_t(MaxStripWidth))
        {
          paintDocument.addFrame(0);
        }
        return paintDocument.bounds();
      });
      CHECK(session.save("wall").is_error());
      session.edit("wall", undo);
      CHECK(session.save("wall").is_success());
    }

    SECTION("saved files")
    {
      REQUIRE(session.open("wall").is_success());
      REQUIRE(session.checkAnimatable("wall").is_success());
      session.edit("wall", animate);
      session.edit("wall", addRedFrame);
      REQUIRE(session.save("wall").is_success());
      CHECK(!session.isModified("wall"));
      CHECK(!session.fileWasChanged("wall"));

      SECTION("contain everything for Godot")
      {
        const auto contents = env.loadBinaryFile(stripFile);
        const auto strip =
          img::decodeImage(
            reinterpret_cast<const unsigned char*>(contents.data()), contents.size())
          | kdl::value();
        CHECK(strip.width == 16);
        CHECK(strip.height == 4);
        // blue, then red
        CHECK(strip.pixels[7 * 4 + 2] == 255);
        CHECK(strip.pixels[8 * 4] == 255);

        // the texture itself is only the first frame
        CHECK(env.loadBinaryFile("textures/wall.tga")[12] == 8);
        CHECK(env.fileExists("textures_anim/twite_solid.gdshader"));
        CHECK(
          env.loadFile("textures_anim/wall.png.import") == godotStripImportSettings());
        CHECK(!env.fileExists("textures_src/wall.ora"));

        const auto material = env.loadFile(materialFile);
        CHECK(
          material.find("res://textures_anim/twite_solid.gdshader") != std::string::npos);
        CHECK(material.find("res://textures_anim/wall.png") != std::string::npos);
        CHECK(readGodotMaterial(material)->frameCount == 2);
      }

      SECTION("can be opened again")
      {
        openInOtherSession("wall", [&](const auto& paintDocument) {
          CHECK(paintDocument.animation() == settings);
          REQUIRE(paintDocument.frameCount() == 2);
          CHECK(framePixel(paintDocument, 0) == Blue);
          CHECK(framePixel(paintDocument, 1) == Red);
          CHECK(!paintDocument.isModified());
        });
      }

      SECTION("keep what Godot has added")
      {
        env.createFile("textures_anim/wall.png.import", "by Godot");
        env.createFile("textures_anim/twite_solid.gdshader", "by the user");
        auto material = env.loadFile(materialFile);
        material.replace(material.find("format=3"), 8, "format=3 uid=\"uid://abc\"");
        env.createFileAtomically(materialFile, material);
        CHECK(session.fileWasChanged("wall"));

        session.edit("wall", undo);
        REQUIRE(session.save("wall").is_success());
        CHECK(env.loadFile("textures_anim/wall.png.import") == "by Godot");
        CHECK(env.loadFile("textures_anim/twite_solid.gdshader") == "by the user");
        CHECK(readGodotMaterial(env.loadFile(materialFile))->uid == "uid://abc");
      }

      SECTION("use another shader once something is transparent")
      {
        session.edit("wall", [](auto& paintDocument) {
          paintDocument.beginStroke(0, 1);
          paintDocument.draw(
            [](auto& image) { return image.setPixel(0, 0, RgbaB{0, 0, 0, 0}); });
          paintDocument.endStroke();
          return paintDocument.bounds();
        });
        REQUIRE(session.save("wall").is_success());
        CHECK(env.fileExists("textures_anim/twite_cutout.gdshader"));
        CHECK(
          env.loadFile(materialFile).find("twite_cutout.gdshader") != std::string::npos);
        CHECK(env.loadFile(materialFile).find("next_pass") != std::string::npos);
      }

      SECTION("are deleted together with the animation")
      {
        session.edit(
          "wall", [](auto& paintDocument) { return paintDocument.removeAnimation(); });
        REQUIRE(session.save("wall").is_success());
        CHECK(!env.fileExists(materialFile));
        CHECK(!env.fileExists(stripFile));
        CHECK(!env.fileExists("textures_anim/wall.png.import"));
        CHECK(env.fileExists("textures_anim/twite_solid.gdshader"));
        CHECK(!session.fileWasChanged("wall"));

        session.edit("wall", undo);
        REQUIRE(session.save("wall").is_success());
        CHECK(env.fileExists(materialFile));
        CHECK(env.fileExists(stripFile));
      }

      SECTION("settings that were changed in Godot")
      {
        auto material = env.loadFile(materialFile);
        material.replace(material.find("fps = 4.0"), 9, "fps = 2.5");
        env.createFileAtomically(materialFile, material);
        CHECK(session.fileWasChanged("wall"));

        mdl::reloadAssets(document->map());
        processResources();
        CHECK(session.document("wall")->animation()->framesPerSecond == 2.5);
        CHECK(session.document("wall")->frameCount() == 2);
        CHECK(!session.fileWasChanged("wall"));
      }

      SECTION("a texture that differs from the first frame wins")
      {
        env.createFileAtomically("textures/wall.tga", makeTga(8, 4, Green));
        mdl::reloadAssets(document->map());
        processResources();
        CHECK(framePixel(*session.document("wall"), 0) == Green);
        CHECK(framePixel(*session.document("wall"), 1) == Red);
      }

      SECTION("a strip that is missing or doesn't fit leaves the first frame")
      {
        if (GENERATE(true, false))
        {
          env.remove(stripFile);
        }
        else
        {
          env.createFileAtomically("textures/wall.tga", makeTga(4, 8, Blue));
          mdl::reloadAssets(document->map());
          processResources();
        }
        openInOtherSession("wall", [&](const auto& paintDocument) {
          CHECK(paintDocument.animation() == settings);
          CHECK(paintDocument.frameCount() == 1);
        });
      }

      SECTION("move to a fork")
      {
        session.edit("wall", undo); // the red pixels
        REQUIRE(session.fork("wall", "base/copy").is_success());
        CHECK(session.checkAnimatable("base/copy").is_success());
        REQUIRE(session.saveDraft("base/copy", "base/copy").is_success());
        processResources();
        CHECK(framePixel(*session.document("wall"), 1) == Red);
        CHECK(session.document("base/copy")->animation() == settings);
        CHECK(framePixel(*session.document("base/copy"), 1) == Blue);
        CHECK(!session.fileWasChanged("base/copy"));
        CHECK(env.fileExists("textures/base/copy.tres"));
        CHECK(env.fileExists("textures_anim/base/copy.png"));
      }
    }

    SECTION("layers of all frames")
    {
      REQUIRE(session.open("wall").is_success());
      session.edit("wall", animate);
      session.edit("wall", addRedFrame);
      session.edit(
        "wall", [](auto& paintDocument) { return paintDocument.addLayer(1, "Top"); });
      REQUIRE(session.save("wall").is_success());
      CHECK(env.fileExists("textures_src/wall.ora"));

      openInOtherSession("wall", [&](const auto& paintDocument) {
        CHECK(paintDocument.layers().size() == 2);
        CHECK(paintDocument.frameCount() == 2);
        CHECK(paintDocument.animation() == settings);
      });

      // the frames don't need the layers
      env.remove("textures_src/wall.ora");
      openInOtherSession("wall", [&](const auto& paintDocument) {
        CHECK(paintDocument.layers().size() == 1);
        CHECK(framePixel(paintDocument, 1) == Red);
      });
    }

    SECTION("show")
    {
      REQUIRE(session.open("wall").is_success());
      session.edit("wall", animate);
      session.edit("wall", addRedFrame);
      processResources();
      CHECK(textures.pixel(wall(), 0, 0) == Blue);

      session.show("wall", {1, 0, 0});
      processResources();
      CHECK(textures.pixel(wall(), 0, 0) == Red);

      session.edit("wall", paintPixel(7, 3, Green));
      session.show("wall", {0, 2, 1});
      processResources();
      CHECK(textures.pixel(wall(), 1, 0) == Green);
      CHECK(textures.pixel(wall(), 7, 3) == Blue);

      // the frame stays after a reload, and must not outlive its document's frames
      session.show("wall", {1, 0, 0});
      mdl::reloadAssets(document->map());
      processResources();
      CHECK(textures.pixel(wall(), 0, 0) == Red);
      session.edit(
        "wall", [](auto& paintDocument) { return paintDocument.removeAnimation(); });
      processResources();
      CHECK(textures.pixel(wall(), 0, 0) == Blue);
    }
  }

  SECTION("reloading the assets")
  {
    processResources();
    REQUIRE(session.open("wall").is_success());

    SECTION("keeps unsaved changes if the texture file is the same")
    {
      session.edit("wall", paintPixel(2, 1, Red));
      processResources();

      mdl::reloadAssets(document->map());
      processResources();
      CHECK(textures.pixel(wall(), 2, 1) == Red);

      session.edit("wall", paintPixel(3, 1, Green));
      processResources();
      CHECK(textures.pixel(wall(), 2, 1) == Red);
      CHECK(textures.pixel(wall(), 3, 1) == Green);
    }

    SECTION("applies unsaved changes to a replaced texture")
    {
      session.edit("wall", paintPixel(2, 1, Red));
      processResources();

      const auto oldId = wall().textureResource().id();
      env.createFileAtomically("textures/wall.tga", makeTga(8, 4, Green));
      mdl::reloadAssets(document->map());
      REQUIRE(!(wall().textureResource().id() == oldId));

      // this change is made while the new texture is still being loaded
      session.edit("wall", paintPixel(3, 1, Red));
      processResources();
      CHECK(textures.pixel(wall(), 2, 1) == Red);
      CHECK(textures.pixel(wall(), 3, 1) == Red);
      CHECK(textures.pixel(wall(), 4, 1) == Blue);

      session.edit("wall", undo);
      session.edit("wall", undo);
      processResources();
      CHECK(textures.pixel(wall(), 2, 1) == Blue);
    }

    SECTION("loads a document without changes again")
    {
      const auto* paintDocument = session.document("wall");

      env.createFileAtomically("textures/wall.tga", makeTga(4, 4, Green));
      mdl::reloadAssets(document->map());
      processResources();

      CHECK(session.document("wall") == paintDocument);
      CHECK(paintDocument->bounds() == paint::PaintRect{0, 0, 4, 4});
      CHECK(documentPixel(*paintDocument, 0, 0) == Green);

      session.edit("wall", paintPixel(1, 1, Red));
      processResources();
      CHECK(textures.pixel(wall(), 1, 1) == Red);
      CHECK(textures.pixel(wall(), 2, 1) == Green);
    }

    SECTION("shows unsaved changes instead of a texture with another size")
    {
      session.edit("wall", paintPixel(2, 1, Red));
      processResources();

      env.createFileAtomically("textures/wall.tga", makeTga(4, 4, Green));
      mdl::reloadAssets(document->map());
      processResources();
      session.edit("wall", paintPixel(7, 1, Red));
      processResources();

      CHECK(session.isModified("wall"));
      CHECK(documentPixel(*session.document("wall"), 2, 1) == Red);
      CHECK(textures.pixel(wall(), 2, 1) == Red);
      CHECK(textures.pixel(wall(), 7, 1) == Red);
      CHECK(textures.pixel(wall(), 3, 1) == Blue);
      CHECK(session.fileWasChanged("wall"));
    }

    SECTION("keeps unsaved changes while the material is missing")
    {
      session.edit("wall", paintPixel(2, 1, Red));
      processResources();

      env.remove("textures/wall.tga");
      mdl::reloadAssets(document->map());
      processResources();
      REQUIRE(
        document->map().assetManager().materialManager().material("wall") == nullptr);
      session.edit("wall", paintPixel(3, 1, Red));

      env.createFileAtomically("textures/wall.tga", makeTga(8, 4, Green));
      mdl::reloadAssets(document->map());
      processResources();
      CHECK(textures.pixel(wall(), 2, 1) == Red);
      CHECK(textures.pixel(wall(), 3, 1) == Red);
    }
  }
}

} // namespace tb::ui
