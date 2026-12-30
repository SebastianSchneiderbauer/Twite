/*
 Copyright (C) 2026 Kristian Duske

 This file is part of TrenchBroom.

 TrenchBroom is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 TrenchBroom is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with TrenchBroom. If not, see <http://www.gnu.org/licenses/>.
 */

#include "TestEnvironment.h"
#include "TestLogger.h"
#include "fs/TestEnvironment.h"
#include "gl/ResourceManager.h"
#include "gl/TestGl.h"
#include "gl/TestUtils.h"
#include "gl/Texture.h"
#include "mdl/AssetManager.h"
#include "mdl/CatchConfig.h"
#include "mdl/EntityDefinitionManager.h"
#include "mdl/EntityModel.h"
#include "mdl/EntityModelManager.h"
#include "mdl/EnvironmentConfig.h"
#include "mdl/GameConfigFixture.h"
#include "mdl/MaterialManager.h"
#include "mdl/TestUtils.h"

#include "kd/result.h"
#include "kd/task_manager.h"

#include <filesystem>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace tb::mdl
{

TEST_CASE("AssetManager")
{
  const auto imagePath =
    getFixtureRoot()
    / "test/mdl/LoadMaterialCollections/shaders/shader_with_missing_image/fallback/"
      "textures/__TB_empty.png";

  auto env = fs::TestEnvironment{[&](auto& e) {
    e.createDirectory("textures");
    e.createDirectory("mod/textures");
    e.createDirectory("mod/progs");
    std::filesystem::copy_file(imagePath, e.dir() / "textures/game.png");
    std::filesystem::copy_file(imagePath, e.dir() / "mod/textures/mod.png");
    std::filesystem::copy_file(
      getFixtureRoot() / "test/mdl/LoadMdlModel/armor.mdl",
      e.dir() / "mod/progs/armor.mdl");
    std::filesystem::copy_file(
      getFixtureRoot() / "test/mdl/Map/folder/cr8_a_excerpt.wad", e.dir() / "test.wad");
    e.createFile("Test.fgd", R"(@PointClass = item_test : "Test" [])");
  }};

  auto gameInfo = DefaultGameInfo;
  gameInfo.gameConfig.materialConfig.extensions = {".png", ".D"};
  gameInfo.gameConfig.materialConfig.palette = std::filesystem::path{};

  const auto environmentConfig = EnvironmentConfig{};
  auto taskManager = createTestTaskManager();
  auto resourceManager = gl::ResourceManager{};
  auto logger = TestLogger{};

  auto assetManager =
    AssetManager{environmentConfig, gameInfo, *taskManager, resourceManager, logger};

  const auto& definitions = assetManager.entityDefinitionManager();
  const auto& materials = assetManager.materialManager();

  auto gl = gl::TestGl{};
  const auto processContext = gl::ProcessContext{gl, [](auto, auto) {}};

  SECTION("reload")
  {
    const auto config = AssetConfig{
      .gamePath = env.dir(),
      .searchPaths = {"mod"},
      .wadSearchPaths = {env.dir()},
      .wadPaths = {"test.wad"},
      .entityDefinitionFile = EntityDefinitionFileSpec::makeExternal("Test.fgd"),
      .entityDefinitionSearchPaths = {env.dir()},
    };

    assetManager.reload(config);

    SECTION("loads the entity definitions")
    {
      CHECK(definitions.definition("item_test") != nullptr);
    }

    SECTION("loads materials from the game path, the mods and the wads")
    {
      CHECK(materials.material("game") != nullptr);
      CHECK(materials.material("mod") != nullptr);
      CHECK(materials.material("added") != nullptr);
    }

    SECTION("loads entity models from the mods")
    {
      const auto* model = assetManager.entityModelManager().model("progs/armor.mdl");
      REQUIRE(model != nullptr);

      gl::processResourcesSync(resourceManager, processContext);
      CHECK(model->data() != nullptr);
    }

    SECTION("replaces the assets if the config has changed")
    {
      // load the model from the mod so that it is cached
      const auto* oldModel = assetManager.entityModelManager().model("progs/armor.mdl");
      REQUIRE(oldModel != nullptr);

      gl::processResourcesSync(resourceManager, processContext);
      REQUIRE(oldModel->data() != nullptr);

      assetManager.reload(AssetConfig{
        .gamePath = env.dir(),
        .searchPaths = {},
        .wadSearchPaths = {},
        .wadPaths = {},
        .entityDefinitionFile = std::nullopt,
        .entityDefinitionSearchPaths = {},
      });

      CHECK(definitions.definitions().empty());
      CHECK(materials.material("game") != nullptr);
      CHECK(materials.material("mod") == nullptr);
      CHECK(materials.material("added") == nullptr);

      const auto* model = assetManager.entityModelManager().model("progs/armor.mdl");
      REQUIRE(model != nullptr);

      gl::processResourcesSync(resourceManager, processContext);
      CHECK(model->data() == nullptr);
    }

    SECTION("clears the entity definitions if they cannot be loaded")
    {
      auto otherConfig = config;
      otherConfig.entityDefinitionFile =
        EntityDefinitionFileSpec::makeExternal("does_not_exist.fgd");

      const auto errorCount = logger.countMessages(LogLevel::Error);
      assetManager.reload(otherConfig);

      CHECK(definitions.definitions().empty());
      CHECK(logger.countMessages(LogLevel::Error) == errorCount + 1);
    }
  }

  SECTION("loadTexture")
  {
    CHECK(assetManager.loadTexture("game").is_error());

    assetManager.reload(
      AssetConfig{
        .gamePath = env.dir(),
        .searchPaths = {"mod"},
        .wadSearchPaths = {env.dir()},
        .wadPaths = {"test.wad"},
        .entityDefinitionFile = std::nullopt,
        .entityDefinitionSearchPaths = {},
      });
    gl::processResourcesSync(resourceManager, processContext);

    SECTION("returns the pixels of a texture that was already uploaded")
    {
      const auto name = GENERATE("game", "GAME", "mod");
      CAPTURE(name);

      const auto* uploadedTexture = materials.material(name)->texture();
      REQUIRE(uploadedTexture != nullptr);
      REQUIRE(uploadedTexture->buffersIfLoaded().empty());

      const auto texture = assetManager.loadTexture(name) | kdl::value();
      CHECK(texture.width() == uploadedTexture->width());
      CHECK(texture.height() == uploadedTexture->height());
      CHECK(!texture.buffersIfLoaded().empty());
    }

    SECTION("fails for an unknown material")
    {
      CHECK(assetManager.loadTexture("missing").is_error());
    }

    SECTION("fails instead of returning a default texture")
    {
      // this texture needs a palette, but there is none
      const auto error = assetManager.loadTexture("added")
                         | kdl::transform([](auto) { return std::string{}; })
                         | kdl::transform_error([](const auto& e) { return e.msg; })
                         | kdl::value();
      CHECK(error.find("Missing palette") != std::string::npos);

      env.createFile("textures/game.png", "not an image");
      CHECK(assetManager.loadTexture("game").is_error());
    }
  }

  SECTION("newTextureFilePath")
  {
    auto& materialConfig = gameInfo.gameConfig.materialConfig;
    auto config = AssetConfig{
      .gamePath = env.dir(),
      .searchPaths = {"mod"},
      .wadSearchPaths = {env.dir()},
      .wadPaths = {"test.wad"},
      .entityDefinitionFile = std::nullopt,
      .entityDefinitionSearchPaths = {},
    };

    const auto newPath = [&](const std::string& name) {
      auto newAssetManager =
        AssetManager{environmentConfig, gameInfo, *taskManager, resourceManager, logger};
      newAssetManager.reload(config);
      return newAssetManager.newTextureFilePath(name);
    };

    SECTION("uses the last mod, or the game path if there is no mod")
    {
      CHECK(
        (newPath("base/new") | kdl::value()) == env.dir() / "mod/textures/base/new.png");

      config.searchPaths = {};
      CHECK(
        std::filesystem::weakly_canonical(newPath("{new") | kdl::value())
        == std::filesystem::weakly_canonical(env.dir() / "textures/{new.png"));
    }

    SECTION("uses TGA if the game cannot load PNG")
    {
      materialConfig.extensions = {".tga", ".D"};
      CHECK((newPath("new") | kdl::value()) == env.dir() / "mod/textures/new.tga");

      materialConfig.extensions = {".D"};
      CHECK(newPath("new").is_error());
    }

    SECTION("refuses invalid names")
    {
      const auto name = GENERATE(
        "",
        "a b",
        "a\"b",
        "a\\b",
        "a:b",
        "/new",
        "new/",
        "a//b",
        "..",
        "../new",
        "a/../b",
        ".new",
        "new.");
      CAPTURE(name);
      CHECK(newPath(name).is_error());
    }

    SECTION("refuses names that are in use")
    {
      CHECK(newPath("GAME").is_error());
      CHECK(newPath("added").is_error());

      env.createDirectory("mod/textures/file.png");
      CHECK(newPath("file").is_error());
    }

    SECTION("refuses names that would be hidden")
    {
      materialConfig.excludes = {"*_glow"};
      CHECK(newPath("base/new_glow").is_error());
    }

    SECTION("needs a game path")
    {
      config.gamePath.clear();
      CHECK(newPath("new").is_error());
    }

    SECTION("drafts are used from another folder")
    {
      assetManager.reload(config);

      const auto draftDir = env.dir() / "drafts";
      assetManager.setDraftFolderPath(draftDir);
      CHECK(assetManager.draftFilePath("game").is_error());

      const auto draftPath = assetManager.draftFilePath("wall") | kdl::value();
      CHECK(draftPath == draftDir / "textures/wall.png");
      std::filesystem::create_directories(draftPath.parent_path());
      std::filesystem::copy_file(imagePath, draftPath);
      assetManager.reload(AssetConfig{.gamePath = env.dir()});
      CHECK(materials.material("wall") != nullptr);

      CHECK(
        assetManager.draftTargetPath("wall", "wall")
        == Result<std::filesystem::path>{env.dir() / "textures/wall.png"});
      CHECK(assetManager.draftTargetPath("wall", "game").is_error());
    }

    SECTION("newTextureFolder")
    {
      auto newAssetManager =
        AssetManager{environmentConfig, gameInfo, *taskManager, resourceManager, logger};
      newAssetManager.reload(config);
      const auto root = env.dir() / "mod/textures";
      CHECK((newAssetManager.newTextureRootPath() | kdl::value()) == root);

      const auto folder = [&](const std::filesystem::path& path) {
        return newAssetManager.newTextureFolder(path);
      };
      CHECK((folder(root) | kdl::value()) == "");
      CHECK((folder(root / "metal") | kdl::value()) == "metal");
      CHECK((folder(root / "metal/old/") | kdl::value()) == "metal/old");
      CHECK((folder(root / "metal/../wood") | kdl::value()) == "wood");

      env.createDirectory("mod/textures/real");
      std::filesystem::create_directory_symlink(root / "real", env.dir() / "link");
      CHECK((folder(env.dir() / "link") | kdl::value()) == "real");

      CHECK(folder(env.dir()).is_error());
      CHECK(folder(env.dir() / "mod").is_error());
      CHECK(folder(env.dir() / "mod/textures_anim").is_error());
      CHECK(folder(root / "my metal").is_error());

      config.gamePath.clear();
      newAssetManager.reload(config);
      CHECK(newAssetManager.newTextureRootPath().is_error());
      CHECK(folder(root).is_error());
    }
  }

  SECTION("textureFilePath")
  {
    // The shader's image has another name than the material
    env.createDirectory("scripts");
    env.createDirectory("defaults/assets/textures");
    std::filesystem::copy_file(imagePath, env.dir() / "textures/Other.png");
    std::filesystem::copy_file(
      imagePath, env.dir() / "defaults/assets/textures/builtin.png");
    env.createFile(
      "scripts/test.shader",
      "textures/shaded\n{\nqer_editorimage textures/other.png\n}\n");

    gameInfo.gameConfig.materialConfig.shaderSearchPath = "scripts";
    const auto defaultsConfig = EnvironmentConfig{{}, {}, {}, {env.dir() / "defaults"}};
    auto fileAssetManager =
      AssetManager{defaultsConfig, gameInfo, *taskManager, resourceManager, logger};
    fileAssetManager.reload(
      AssetConfig{
        .gamePath = env.dir(),
        .searchPaths = {"mod"},
        .wadSearchPaths = {env.dir()},
        .wadPaths = {"test.wad"},
        .entityDefinitionFile = std::nullopt,
        .entityDefinitionSearchPaths = {},
      });

    const auto filePath = [&](const std::string& name) {
      REQUIRE(fileAssetManager.materialManager().material(name) != nullptr);
      return fileAssetManager.textureFilePath(name);
    };

    CHECK((filePath("GAME") | kdl::value()) == env.dir() / "textures/game.png");
    CHECK((filePath("mod") | kdl::value()) == env.dir() / "mod/textures/mod.png");
    CHECK((filePath("shaded") | kdl::value()) == env.dir() / "textures/Other.png");

    // inside of a wad, and a default asset
    CHECK(filePath("added").is_error());
    CHECK(filePath("builtin").is_error());
    CHECK(fileAssetManager.textureFilePath("missing").is_error());

    std::filesystem::remove(env.dir() / "textures/game.png");
    CHECK(filePath("game").is_error());
  }
}

} // namespace tb::mdl
