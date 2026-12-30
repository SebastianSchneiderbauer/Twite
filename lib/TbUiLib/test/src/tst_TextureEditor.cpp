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

#include <QClipboard>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QGuiApplication>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QTimer>
#include <QToolButton>
#include <QWindow>
#include <QtTest/QTest>

#include "base/PreferenceManager.h"
#include "fs/TestEnvironment.h"
#include "gl/GlManager.h"
#include "gl/ResourceManager.h"
#include "mdl/BrushBuilder.h"
#include "mdl/BrushFace.h"
#include "mdl/BrushFaceHandle.h"
#include "mdl/BrushNode.h"
#include "mdl/EntityNode.h"
#include "mdl/GameConfigFixture.h"
#include "mdl/Map.h"
#include "mdl/MapFormat.h"
#include "mdl/Map_NodeVisibility.h"
#include "mdl/Map_Nodes.h"
#include "mdl/Map_ReplaceMaterial.h"
#include "mdl/Map_Selection.h"
#include "mdl/TestFactory.h"
#include "mdl/WorldNode.h"
#include "paint/PaintDocument.h"
#include "prefs/Preferences.h"
#include "ui/AnimationPanel.h"
#include "ui/AppController.h"
#include "ui/AppControllerFixture.h"
#include "ui/CatchConfig.h"
#include "ui/ColorRampPanel.h"
#include "ui/ColorTable.h"
#include "ui/ElidedLabel.h"
#include "ui/ImportPreview.h"
#include "ui/MapDocument.h"
#include "ui/MapViewBase.h"
#include "ui/MapWindow.h"
#include "ui/NewTextureForm.h"
#include "ui/PaintCanvas.h"
#include "ui/PaintFrameList.h"
#include "ui/PaintLayerList.h"
#include "ui/PaintLayerPanel.h"
#include "ui/PaintSession.h"
#include "ui/PaintToolOptions.h"
#include "ui/ReadImage.h"
#include "ui/TextureEditor.h"
#include "ui/TextureFileActions.h"
#include "ui/TextureNameDialog.h"
#include "ui/TextureTabBar.h"

#include "kd/ranges/contains.h"
#include "kd/result.h"
#include "kd/vector_utils.h"

#include <array>
#include <cmath>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{
namespace
{

/** An uncompressed TGA image that is filled with blue. */
std::string makeTga(const int width, const int height)
{
  auto result = std::string(18, '\0');
  result[2] = 2;
  result[12] = char(width);
  result[14] = char(height);
  result[16] = 32;
  result[17] = 0x28;
  for (auto i = 0; i < width * height; ++i)
  {
    result += std::string{"\xff\0\0\xff", 4};
  }
  return result;
}

RgbaB pixel(const paint::PaintDocument& document, const int x, const int y)
{
  const auto pixels = document.flatten({x, y, 1, 1});
  return RgbaB{pixels[0], pixels[1], pixels[2], pixels[3]};
}

/** The canvas shows the middle of the document in its own middle. */
QPoint positionOf(const PaintCanvas& canvas, const int x, const int y)
{
  auto result = std::optional<QPoint>{};
  for (auto wy = 0; wy < canvas.height() && !result; ++wy)
  {
    for (auto wx = 0; wx < canvas.width() && !result; ++wx)
    {
      if (canvas.pixelAt(QPointF(wx, wy)) == QPoint{x, y})
      {
        result = QPoint{wx + 1, wy + 1};
      }
    }
  }
  REQUIRE(result != std::nullopt);
  return *result;
}

void drag(PaintCanvas& canvas, const QPoint& from, const QPoint& to)
{
  QTest::mousePress(&canvas, Qt::LeftButton, {}, from);
  QTest::mouseMove(&canvas, to);
  QTest::mouseRelease(&canvas, Qt::LeftButton, {}, to);
}

} // namespace

TEST_CASE("suggestCopyName")
{
  const auto suggest = [](
                         const std::string& name, const std::vector<std::string>& taken) {
    return suggestCopyName(name, [&](const auto& candidate) {
      return kdl::ranges::contains(taken, candidate);
    });
  };

  CHECK(suggest("base/wall", {}) == "base/wall_2");
  CHECK(suggest("wall", {"wall_2", "wall_3"}) == "wall_4");
  CHECK(suggest("wall_2", {}) == "wall_3");
  CHECK(suggest("wall_128", {}) == "wall_128_2");
  CHECK(suggest("wall_", {}) == "wall__2");
  CHECK(suggest("wall1", {}) == "wall1_2");
  CHECK(suggest("_1", {}) == "_1_2");
}

TEST_CASE("suggestForkName")
{
  const auto suggest = [](
                         const std::string& name, const std::vector<std::string>& taken) {
    return suggestForkName(name, [&](const auto& candidate) {
      return kdl::ranges::contains(taken, candidate);
    });
  };

  CHECK(suggest("wall", {}) == "wall_fork");
  CHECK(suggest("wall_2", {}) == "wall_2_fork");
  CHECK(suggest("wall", {"wall_fork"}) == "wall_fork_2");
  CHECK(suggest("wall_fork", {"wall_fork"}) == "wall_fork_2");
  CHECK(suggest("wall_fork_2", {"wall_fork", "wall_fork_2"}) == "wall_fork_3");
  CHECK(suggest("wall_forked", {}) == "wall_forked_fork");
  CHECK(suggest("_fork", {}) == "_fork_fork");
}

TEST_CASE("parseTextureSize")
{
  CHECK(parseTextureSize("64 x 128") == TextureSize{64, 128});
  CHECK(parseTextureSize("64X128") == TextureSize{64, 128});
  CHECK(parseTextureSize(" 32 ") == TextureSize{32, 32});
  CHECK(parseTextureSize("4096x1") == TextureSize{4096, 1});

  CHECK(parseTextureSize("") == std::nullopt);
  CHECK(parseTextureSize("64 x") == std::nullopt);
  CHECK(parseTextureSize("0 x 64") == std::nullopt);
  CHECK(parseTextureSize("4097 x 64") == std::nullopt);
  CHECK(parseTextureSize("-64") == std::nullopt);
  CHECK(parseTextureSize("64 x 64 x 64") == std::nullopt);
}

TEST_CASE("TextureEditor")
{
  const auto Red = RgbaB{255, 0, 0, 255};
  const auto Blue = RgbaB{0, 0, 255, 255};

  auto env = fs::TestEnvironment{[](auto& e) {
    e.createDirectory("textures");
    e.createFile("textures/wall.tga", makeTga(8, 4));
    e.createFile("textures/floor.tga", makeTga(16, 16));
    e.createFile("textures/broken.tga", "not an image");
    e.createFile("project.godot", "");
    e.createFile("textures/floor.tres", "[gd_resource type=\"StandardMaterial3D\"]");
  }};

  auto gameInfo = mdl::DefaultGameInfo;
  gameInfo.gameConfig.materialConfig.extensions = {".tga"};
  gameInfo.gameConfig.materialConfig.palette = std::filesystem::path{};
  gameInfo.gamePathPreference =
    Preference<std::filesystem::path>{"Tests/TextureEditor/Path", env.dir()};

  auto appControllerFixture = AppControllerFixture{};
  auto& appController = appControllerFixture.appController();
  auto document = MapDocument::createDocument(
                    appController.environmentConfig(),
                    gameInfo,
                    mdl::MapFormat::Valve,
                    vm::bbox3d{8192.0},
                    appController.taskManager(),
                    appController.glManager().resourceManager())
                  | kdl::value();
  auto& map = document->map();

  SECTION("on its own")
  {
    auto session = PaintSession{*document};
    auto editor = TextureEditor{*document, session};
    editor.setAttribute(Qt::WA_DontShowOnScreen);
    editor.resize(400, 400);

    auto* message = editor.findChild<QLabel*>("TextureEditor_Message");
    auto* name =
      static_cast<ElidedLabel*>(editor.findChild<QWidget*>("TextureEditor_Name"));
    REQUIRE(message != nullptr);
    REQUIRE(name != nullptr);

    const auto closeTab = [&]() {
      auto* tabBar = editor.findChild<TextureTabBar*>();
      const auto materialName = editor.materialName();
      for (size_t i = 0; i < tabBar->tabs().size(); ++i)
      {
        if (tabBar->tabs()[i].name == materialName)
        {
          emit tabBar->tabCloseRequested(i);
          break;
        }
      }
    };

    SECTION("only reads textures while it's visible")
    {
      map.setCurrentMaterialName("wall");
      CHECK(session.document("wall") == nullptr);

      editor.show();
      CHECK(session.document("wall") != nullptr);
      CHECK(editor.materialName() == "wall");
    }

    SECTION("follows the current material")
    {
      editor.show();
      CHECK(message->isVisible());
      CHECK(!editor.canUndo());

      map.setCurrentMaterialName("wall");
      CHECK(!message->isVisible());
      CHECK(name->text() == "wall");

      map.setCurrentMaterialName("floor");
      CHECK(name->text() == "floor");
      CHECK(session.document("wall") == nullptr);

      map.setCurrentMaterialName("broken");
      CHECK(message->isVisible());
      CHECK(message->text().contains("broken"));
      CHECK(editor.materialName().empty());

      map.setCurrentMaterialName("missing");
      CHECK(message->isVisible());
    }

    SECTION("resizing")
    {
      map.setCurrentMaterialName("wall");
      editor.show();

      using Rect = paint::PaintRect;
      auto& canvas = editor.canvas();
      const auto& paintDocument = *session.document("wall");
      auto* button = editor.findChild<QToolButton*>("TextureEditor_Resize");
      auto* widthBox = editor.findChild<QSpinBox*>("ResizePanel_Width");
      auto* heightBox = editor.findChild<QSpinBox*>("ResizePanel_Height");
      auto* options = editor.findChild<PaintToolOptions*>();
      REQUIRE(button != nullptr);
      REQUIRE(widthBox != nullptr);
      REQUIRE(heightBox != nullptr);
      REQUIRE(options != nullptr);

      editor.setColor(QColor{255, 0, 0});
      editor.setTool(PaintTool::Pencil);
      QTest::mouseClick(&canvas, Qt::LeftButton, {}, positionOf(canvas, 2, 1));
      REQUIRE(pixel(paintDocument, 2, 1) == Red);
      editor.selectAll();

      QTest::keyClick(&canvas, Qt::Key_C);
      REQUIRE(editor.isResizing());
      CHECK(button->isChecked());
      CHECK(widthBox->isVisible());
      CHECK(!options->isVisible());
      CHECK(widthBox->value() == 8);
      CHECK(heightBox->value() == 4);
      CHECK(!editor.canCopy());

      SECTION("dragging a corner")
      {
        const auto zoom = int(std::lround(canvas.zoom()));
        const auto corner = positionOf(canvas, 0, 0) - QPoint{1, 1};
        drag(canvas, corner, corner + QPoint{zoom, -2 * zoom});
        CHECK(widthBox->value() == 7);
        CHECK(heightBox->value() == 6);
        CHECK(paintDocument.bounds() == Rect{0, 0, 8, 4});

        QTest::keyClick(&canvas, Qt::Key_Return);
        CHECK(!editor.isResizing());
        CHECK(!button->isChecked());
        CHECK(options->isVisible());
        CHECK(paintDocument.bounds() == Rect{0, 0, 7, 6});
        CHECK(pixel(paintDocument, 1, 3) == Red);
        CHECK(pixel(paintDocument, 1, 1) == RgbaB{0, 0, 0, 0});
        CHECK(editor.selection().empty());

        // One step brings back the size and what was cut off
        editor.undo();
        CHECK(paintDocument.bounds() == Rect{0, 0, 8, 4});
        CHECK(pixel(paintDocument, 2, 1) == Red);
        CHECK(pixel(paintDocument, 0, 0) == Blue);
        editor.redo();
        CHECK(paintDocument.bounds() == Rect{0, 0, 7, 6});
        QTest::mouseClick(&canvas, Qt::LeftButton, {}, positionOf(canvas, 6, 5));
      }

      SECTION("typing a size")
      {
        widthBox->setFocus();
        widthBox->selectAll();
        QTest::keyClicks(widthBox, "12");
        CHECK(canvas.resizeRect() == Rect{0, 0, 12, 4});
        QTest::keyClick(widthBox, Qt::Key_Return);
        CHECK(!editor.isResizing());
        CHECK(paintDocument.bounds() == Rect{0, 0, 12, 4});
        CHECK(pixel(paintDocument, 2, 1) == Red);
        CHECK(session.isModified("wall"));
      }

      SECTION("can be cancelled")
      {
        heightBox->setValue(9);
        SECTION("with Escape")
        {
          QTest::keyClick(&canvas, Qt::Key_Escape);
        }
        SECTION("with C")
        {
          QTest::keyClick(&canvas, Qt::Key_C);
        }
        SECTION("with the button")
        {
          button->click();
        }
        SECTION("with undo")
        {
          CHECK(editor.canUndo());
          editor.undo();
          CHECK(pixel(paintDocument, 2, 1) == Red);
        }
        SECTION("by choosing a tool")
        {
          QTest::keyClick(&canvas, Qt::Key_E);
          CHECK(editor.tool() == PaintTool::Eraser);
        }
        SECTION("by showing another texture")
        {
          map.setCurrentMaterialName("floor");
          editor.openMaterial("floor");
        }
        CHECK(!editor.isResizing());
        CHECK(!button->isChecked());
        CHECK(!widthBox->isVisible());
        CHECK(paintDocument.bounds() == Rect{0, 0, 8, 4});
      }

      SECTION("is not a step if the size stays the same")
      {
        QTest::keyClick(&canvas, Qt::Key_Return);
        CHECK(!editor.isResizing());
        editor.undo();
        CHECK(pixel(paintDocument, 2, 1) == Blue);
      }
    }

    SECTION("layers")
    {
      map.setCurrentMaterialName("wall");
      editor.show();

      const auto* paintDocument = session.document("wall");
      REQUIRE(paintDocument != nullptr);
      const auto layerNames = [&]() {
        auto result = std::vector<std::string>{};
        for (const auto& layer : paintDocument->layers())
        {
          result.push_back(layer.name());
        }
        return result;
      };
      using Names = std::vector<std::string>;

      auto* layersButton = editor.findChild<QToolButton*>("TextureEditor_Layers");
      auto* panel = editor.findChild<PaintLayerPanel*>();
      auto* list = editor.findChild<PaintLayerList*>();
      auto* addButton = editor.findChild<QToolButton*>("PaintLayerPanel_Add");
      auto* removeButton = editor.findChild<QToolButton*>("PaintLayerPanel_Remove");
      auto* mergeButton = editor.findChild<QToolButton*>("PaintLayerPanel_Merge");
      auto* opacitySlider = editor.findChild<QSlider*>("PaintLayerPanel_Opacity");
      REQUIRE(panel != nullptr);
      REQUIRE(list != nullptr);

      const auto rowPosition = [&](const size_t layer) {
        return QPoint{list->width() / 2, list->rowCenter(layer)};
      };
      const auto widgetOfRow = [&](const size_t layer, const char* objectName) {
        QWidget* result = nullptr;
        for (auto* widget : list->findChildren<QWidget*>(objectName))
        {
          const auto y = widget->mapTo(list, widget->rect().center()).y();
          if (
            widget->isEnabledTo(list)
            && std::abs(y - list->rowCenter(layer)) < PaintLayerList::RowHeight / 2)
          {
            result = widget;
          }
        }
        return result;
      };
      const auto draw = [&]() {
        QTest::mouseClick(
          &editor.canvas(), Qt::LeftButton, {}, editor.canvas().rect().center());
      };

      CHECK(!panel->isVisible());
      layersButton->click();
      CHECK(panel->isVisible());
      CHECK(layersButton->text() == "Layers");
      CHECK(!removeButton->isEnabled());
      CHECK(!mergeButton->isEnabled());

      addButton->click();
      addButton->click();
      CHECK(layerNames() == Names{"Background", "Layer 1", "Layer 2"});
      CHECK(editor.activeLayer() == 2);
      CHECK(layersButton->text() == "Layers (3)");
      CHECK(removeButton->isEnabled());
      CHECK(mergeButton->isEnabled());

      // wait until the rows are in their places
      REQUIRE(QTest::qWaitFor([&]() {
        return panel->height() > 3 * PaintLayerList::RowHeight;
      }));
      QTest::qWait(500);

      SECTION("strokes go to the active layer")
      {
        QTest::mouseClick(list, Qt::LeftButton, {}, rowPosition(1));
        CHECK(editor.activeLayer() == 1);

        const auto before =
          paintDocument->layers()[1].image().pixels(paintDocument->bounds());
        draw();
        CHECK(
          paintDocument->layers()[1].image().pixels(paintDocument->bounds()) != before);
        CHECK(
          paintDocument->layers()[2].image().pixels(paintDocument->bounds()) == before);
      }

      SECTION("hidden layers cannot be drawn on")
      {
        auto* hiddenButton =
          qobject_cast<QToolButton*>(widgetOfRow(2, "PaintLayerList_Hidden"));
        REQUIRE(hiddenButton != nullptr);
        hiddenButton->click();
        CHECK(!paintDocument->layers()[2].visible());
        CHECK(!mergeButton->isEnabled());

        const auto before =
          paintDocument->layers()[2].image().pixels(paintDocument->bounds());
        draw();
        CHECK(!paintDocument->strokeActive());
        CHECK(
          paintDocument->layers()[2].image().pixels(paintDocument->bounds()) == before);

        hiddenButton->click();
        draw();
        CHECK(
          paintDocument->layers()[2].image().pixels(paintDocument->bounds()) != before);
      }

      SECTION("can be dragged")
      {
        QTest::mousePress(list, Qt::LeftButton, {}, rowPosition(2));
        QTest::mouseMove(list, rowPosition(1));
        QTest::mouseMove(list, rowPosition(0));
        QTest::mouseRelease(list, Qt::LeftButton, {}, rowPosition(0));
        CHECK(layerNames() == Names{"Layer 2", "Background", "Layer 1"});
        CHECK(editor.activeLayer() == 0);

        editor.undo();
        CHECK(layerNames() == Names{"Background", "Layer 1", "Layer 2"});
        CHECK(editor.activeLayer() == 2);
      }

      SECTION("can be renamed")
      {
        // Sent to the window, so that the clicks take the way through the widgets of the
        // row
        QTest::mouseDClick(
          editor.windowHandle(),
          Qt::LeftButton,
          {},
          list->mapTo(&editor, rowPosition(1)));
        auto* nameEdit = editor.findChild<QLineEdit*>("PaintLayerList_NameEdit");
        REQUIRE(nameEdit != nullptr);
        CHECK(nameEdit->text() == "Layer 1");

        SECTION("with Return")
        {
          nameEdit->setText(" Rust ");
          QTest::keyClick(nameEdit, Qt::Key_Return);
          CHECK(layerNames() == Names{"Background", "Rust", "Layer 2"});
        }

        SECTION("unless it's cancelled")
        {
          nameEdit->setText("Rust");
          QTest::keyClick(nameEdit, Qt::Key_Escape);
          CHECK(layerNames() == Names{"Background", "Layer 1", "Layer 2"});
        }
      }

      SECTION("can be removed and merged")
      {
        draw();
        const auto before = paintDocument->flatten(paintDocument->bounds());
        mergeButton->click();
        CHECK(layerNames() == Names{"Background", "Layer 1"});
        CHECK(editor.activeLayer() == 1);
        CHECK(paintDocument->flatten(paintDocument->bounds()) == before);

        removeButton->click();
        CHECK(layerNames() == Names{"Background"});
        CHECK(editor.activeLayer() == 0);
        CHECK(!removeButton->isEnabled());

        editor.undo();
        editor.undo();
        CHECK(layerNames() == Names{"Background", "Layer 1", "Layer 2"});
      }

      SECTION("dragging the opacity slider is one undo step")
      {
        // pressed beside the center of the handle, so that the value can already change
        const auto y = opacitySlider->height() / 2;
        const auto width = opacitySlider->width();
        QTest::mousePress(opacitySlider, Qt::LeftButton, {}, QPoint{width - 9, y});
        opacitySlider->setValue(97);
        for (const auto x : {width * 3 / 4, width / 2, width / 3})
        {
          QTest::mouseMove(opacitySlider, QPoint{x, y});
        }
        opacitySlider->setValue(40);
        QTest::mouseRelease(opacitySlider, Qt::LeftButton, {}, QPoint{width / 3, y});
        CHECK(paintDocument->layers()[2].opacity() == 102);

        editor.undo();
        CHECK(paintDocument->layers()[2].opacity() == 255);
        CHECK(opacitySlider->value() == 100);
        CHECK(paintDocument->layers().size() == 3);

        // single steps are not merged
        opacitySlider->setValue(80);
        opacitySlider->setValue(60);
        editor.undo();
        CHECK(paintDocument->layers()[2].opacity() == 204);
      }

      SECTION("can be used with the keyboard")
      {
        list->setFocus();
        QTest::keyClick(list, Qt::Key_Down);
        CHECK(editor.activeLayer() == 1);
        QTest::keyClick(list, Qt::Key_Down, Qt::AltModifier);
        CHECK(layerNames() == Names{"Layer 1", "Background", "Layer 2"});
        CHECK(editor.activeLayer() == 0);
        QTest::keyClick(list, Qt::Key_Space);
        CHECK(!paintDocument->layers()[0].visible());
        QTest::keyClick(list, Qt::Key_Delete);
        CHECK(layerNames() == Names{"Background", "Layer 2"});
      }

      SECTION("the panel follows the texture")
      {
        map.setCurrentMaterialName("floor");
        CHECK(layersButton->text() == "Layers");
        CHECK(editor.activeLayer() == 0);
        CHECK(panel->isVisible());

        map.setCurrentMaterialName("broken");
        CHECK(QTest::qWaitFor([&]() { return !panel->isVisible(); }));

        map.setCurrentMaterialName("wall");
        CHECK(layersButton->text() == "Layers (3)");
        CHECK(QTest::qWaitFor([&]() { return panel->isVisible(); }));

        QTest::keyClick(&editor.canvas(), Qt::Key_L);
        CHECK(!layersButton->isChecked());

        auto otherEditor = TextureEditor{*document, session};
        layersButton->click();
        CHECK(otherEditor.restoreState(editor.saveState()));
        CHECK(otherEditor.findChild<QToolButton*>("TextureEditor_Layers")->isChecked());
      }
    }

    SECTION("animation")
    {
      auto& prefs = PreferenceManager::instance();
      prefs.set(Preferences::AnimatedTextures, false);

      map.setCurrentMaterialName("wall");
      editor.show();

      const auto* paintDocument = session.document("wall");
      REQUIRE(paintDocument != nullptr);
      auto* animateButton = editor.findChild<QToolButton*>("TextureEditor_Animate");
      auto* panel = editor.findChild<AnimationPanel*>();
      auto* frameList = editor.findChild<PaintFrameList*>();
      auto* addButton = editor.findChild<QToolButton*>("AnimationPanel_Add");
      auto* duplicateButton = editor.findChild<QToolButton*>("AnimationPanel_Duplicate");
      auto* removeButton = editor.findChild<QToolButton*>("AnimationPanel_Remove");
      auto* playButton = editor.findChild<QToolButton*>("AnimationPanel_Play");
      auto* removeAnimationButton =
        editor.findChild<QToolButton*>("AnimationPanel_RemoveAnimation");
      auto* speed = editor.findChild<QDoubleSpinBox*>("AnimationPanel_Speed");
      auto* scrollX = editor.findChild<QDoubleSpinBox*>("AnimationPanel_ScrollX");
      REQUIRE(panel != nullptr);
      REQUIRE(frameList != nullptr);

      const auto findPopup = [&]() {
        return editor.findChild<QMessageBox*>("TextureEditor_TurnOnAnimations");
      };
      const auto framePixel = [&](const size_t frame, const int x, const int y) {
        const auto pixels = paintDocument->flatten({x, y, 1, 1}, frame);
        return RgbaB{pixels[0], pixels[1], pixels[2], pixels[3]};
      };
      const auto draw = [&](const int x, const int y) {
        QTest::mouseClick(
          &editor.canvas(), Qt::LeftButton, {}, positionOf(editor.canvas(), x, y));
      };
      const auto framePosition = [&](const size_t frame) {
        return QPoint{frameList->cellCenter(frame), PaintFrameList::CellHeight / 2};
      };

      SECTION("must be turned on first")
      {
        animateButton->click();
        CHECK(!panel->isVisible());
        CHECK(!animateButton->isChecked());
        REQUIRE(findPopup() != nullptr);

        SECTION("which can be cancelled")
        {
          findPopup()->button(QMessageBox::Cancel)->click();
          CHECK(!pref(Preferences::AnimatedTextures));
          CHECK(!panel->isVisible());
        }

        SECTION("only once")
        {
          findPopup()->defaultButton()->click();
          CHECK(pref(Preferences::AnimatedTextures));
          CHECK(panel->isVisible());
          CHECK(animateButton->isChecked());
          QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);

          animateButton->click();
          CHECK(!animateButton->isChecked());
          animateButton->click();
          CHECK(animateButton->isChecked());
          CHECK(findPopup() == nullptr);
        }
        CHECK(paintDocument->animation() == std::nullopt);
        CHECK(!paintDocument->canUndo());
      }

      SECTION("is not possible for a texture with another material")
      {
        CHECK(animateButton->isEnabled());
        map.setCurrentMaterialName("floor");
        CHECK(!animateButton->isEnabled());
        CHECK(animateButton->toolTip().contains("own Godot material"));
      }

      SECTION("when it's turned on")
      {
        prefs.set(Preferences::AnimatedTextures, true);
        animateButton->click();
        REQUIRE(panel->isVisible());
        CHECK(!removeButton->isEnabled());
        CHECK(!playButton->isEnabled());
        CHECK(!removeAnimationButton->isEnabled());

        SECTION("strokes and undo belong to a frame")
        {
          editor.setColor(QColor{255, 0, 0});
          duplicateButton->click();
          CHECK(editor.currentFrame() == 1);
          CHECK(paintDocument->frameCount() == 2);
          CHECK(animateButton->text() == "Animate (2/2)");

          draw(1, 1);
          CHECK(framePixel(0, 1, 1) == Blue);
          CHECK(framePixel(1, 1, 1) == Red);

          editor.setCurrentFrame(0);
          editor.setTool(PaintTool::Eyedropper);
          draw(1, 1);
          CHECK(editor.color() == QColor{0, 0, 255});

          editor.undo();
          CHECK(editor.currentFrame() == 1);
          CHECK(framePixel(1, 1, 1) == Blue);
          editor.setCurrentFrame(0);
          editor.redo();
          CHECK(editor.currentFrame() == 1);

          editor.undo();
          editor.undo();
          CHECK(paintDocument->frameCount() == 1);
          CHECK(paintDocument->animation() == std::nullopt);
          CHECK(editor.currentFrame() == 0);
          CHECK(!editor.canUndo());
        }

        SECTION("frames can be added, moved and removed")
        {
          addButton->click();
          CHECK(framePixel(1, 0, 0).get<ColorChannel::a>() == 0);
          duplicateButton->click();
          CHECK(paintDocument->frameCount() == 3);
          CHECK(editor.currentFrame() == 2);
          QTest::qWait(400);

          // the current frame follows its image
          const auto* image = &paintDocument->layers()[0].image(0);
          QTest::mousePress(frameList, Qt::LeftButton, {}, framePosition(0));
          CHECK(editor.currentFrame() == 0);
          QTest::mouseMove(frameList, framePosition(1));
          QTest::mouseMove(frameList, framePosition(2));
          QTest::mouseRelease(frameList, Qt::LeftButton, {}, framePosition(2));
          CHECK(&paintDocument->layers()[0].image(2) == image);
          CHECK(editor.currentFrame() == 2);

          editor.undo();
          CHECK(editor.currentFrame() == 0);

          removeButton->click();
          CHECK(paintDocument->frameCount() == 2);
          CHECK(editor.currentFrame() == 0);

          QTest::keyClick(&editor.canvas(), Qt::Key_Left);
          CHECK(editor.currentFrame() == 1);
          QTest::keyClick(&editor.canvas(), Qt::Key_Right);
          CHECK(editor.currentFrame() == 0);

          QTest::keyClick(frameList, Qt::Key_Right);
          CHECK(editor.currentFrame() == 1);
          QTest::keyClick(frameList, Qt::Key_Delete);
          CHECK(paintDocument->frameCount() == 1);
          CHECK(editor.currentFrame() == 0);
        }

        SECTION("there is a limit")
        {
          CHECK(AnimationPanel::maxFrameCount(*paintDocument) == 2048);
          const auto wide = paint::PaintDocument{paint::PaintImage{4096, 1}};
          CHECK(AnimationPanel::maxFrameCount(wide) == 4);

          panel->setDocument(&wide, 0);
          CHECK(addButton->isEnabled());

          auto images = std::vector<paint::PaintImage>(4, paint::PaintImage{4096, 1});
          auto layers = std::vector<paint::PaintLayer>{};
          layers.emplace_back("Background", std::move(images));
          const auto full =
            paint::PaintDocument{std::move(layers), paint::AnimationSettings{}};
          panel->setDocument(&full, 0);
          CHECK(!addButton->isEnabled());
          CHECK(!duplicateButton->isEnabled());
          CHECK(addButton->toolTip().contains("16384"));
          panel->setDocument(paintDocument, 0);
        }

        SECTION("changing one value is one undo step")
        {
          speed->stepUp();
          speed->stepUp();
          CHECK(paintDocument->animation()->framesPerSecond == 10.0);
          scrollX->stepDown();
          CHECK(paintDocument->animation()->scrollX == -1.0);

          editor.undo();
          CHECK(paintDocument->animation()->scrollX == 0.0);
          CHECK(speed->value() == 10.0);
          editor.undo();
          CHECK(paintDocument->animation() == std::nullopt);
          CHECK(speed->value() == 8.0);
          CHECK(!editor.canUndo());

          // undone steps are not replaced
          speed->stepUp();
          CHECK(paintDocument->animation()->framesPerSecond == 9.0);
        }

        SECTION("plays")
        {
          duplicateButton->click();
          editor.setColor(QColor{255, 0, 0});
          draw(1, 1);
          editor.setCurrentFrame(0);

          // The preview of the brush must not cover the pixel
          auto leaveEvent = QEvent{QEvent::Leave};
          QCoreApplication::sendEvent(&editor.canvas(), &leaveEvent);

          const auto shownColor = [&]() {
            auto image = QImage{editor.canvas().size(), QImage::Format_RGB32};
            editor.canvas().render(&image);
            return image.pixelColor(positionOf(editor.canvas(), 1, 1));
          };
          CHECK(shownColor() == QColor{0, 0, 255});

          playButton->click();
          CHECK(editor.isPlaying());
          CHECK(QTest::qWaitFor([&]() { return shownColor() == QColor{255, 0, 0}; }));
          CHECK(editor.currentFrame() == 0);

          SECTION("until the user clicks, which doesn't draw")
          {
            draw(3, 3);
            CHECK(!editor.isPlaying());
            CHECK(framePixel(0, 3, 3) == Blue);
            CHECK(framePixel(1, 3, 3) == Blue);
            CHECK(shownColor() == QColor{0, 0, 255});
            draw(3, 3);
            CHECK(framePixel(0, 3, 3) == Red);
          }

          SECTION("until the panel closes")
          {
            animateButton->click();
            CHECK(!editor.isPlaying());
          }

          SECTION("until another texture is shown")
          {
            map.setCurrentMaterialName("floor");
            CHECK(!editor.isPlaying());
          }

          SECTION("until the animation is removed")
          {
            removeAnimationButton->click();
            CHECK(!editor.isPlaying());
            CHECK(paintDocument->frameCount() == 1);
            CHECK(paintDocument->animation() == std::nullopt);
          }

          SECTION("until Return is pressed")
          {
            QTest::keyClick(&editor.canvas(), Qt::Key_Return);
            CHECK(!editor.isPlaying());
            QTest::keyClick(&editor.canvas(), Qt::Key_Return);
            CHECK(editor.isPlaying());
          }

          SECTION("until the pane is hidden")
          {
            editor.hide();
            CHECK(!editor.isPlaying());
          }
        }

        SECTION("turning it off only hides the controls")
        {
          duplicateButton->click();
          prefs.set(Preferences::AnimatedTextures, false);
          CHECK(!animateButton->isChecked());
          CHECK(editor.currentFrame() == 0);
          CHECK(paintDocument->frameCount() == 2);
        }

        SECTION("remembers the open panel")
        {
          const auto state = editor.saveState();
          animateButton->click();
          CHECK(!animateButton->isChecked());
          CHECK(editor.restoreState(state));
          CHECK(animateButton->isChecked());

          prefs.set(Preferences::AnimatedTextures, false);
          CHECK(editor.restoreState(state));
          CHECK(!animateButton->isChecked());
          CHECK(findPopup() == nullptr);
        }
      }

      prefs.set(Preferences::AnimatedTextures, false);
    }

    SECTION("imports an image")
    {
      auto* form = editor.findChild<NewTextureForm*>();
      auto* preview = editor.findChild<ImportPreview*>();
      auto* sizeBox = editor.findChild<QComboBox*>("NewTextureForm_Size");
      auto* cropBox = editor.findChild<QComboBox*>("NewTextureForm_Crop");
      auto* scalingBox = editor.findChild<QComboBox*>("NewTextureForm_Scaling");
      auto* colorsBox = editor.findChild<QComboBox*>("NewTextureForm_Colors");
      auto* ditheringBox = editor.findChild<QComboBox*>("NewTextureForm_Dithering");
      auto* button = editor.findChild<QPushButton*>("NewTextureForm_Accept");
      auto* header = editor.findChild<QWidget*>("TextureEditor_Fork")->parentWidget();
      REQUIRE(preview != nullptr);

      // red on the left, blue on the right
      const auto makeImage = [&](const int width, const int height) {
        auto image = paint::PaintImage{width, height};
        image.fillRect({0, 0, width / 2, height}, Red);
        image.fillRect({width / 2, 0, width - width / 2, height}, Blue);
        return NamedImage{"rust", std::move(image)};
      };
      const auto chooseColors = [&](const int colors) {
        colorsBox->setCurrentIndex(colorsBox->findData(colors));
      };

      map.setCurrentMaterialName("wall");
      editor.show();

      SECTION("and shows it in the meantime")
      {
        editor.startImport(makeImage(16, 8));
        CHECK(form->isVisible());
        CHECK(preview->isVisible());
        CHECK(!editor.canvas().isVisible());
        CHECK(!header->isEnabled());
        CHECK(sizeBox->currentText() == "16 x 8");
        CHECK(!cropBox->isEnabled());
        CHECK(!scalingBox->isEnabled());
        CHECK(!ditheringBox->isEnabled());
        CHECK(preview->result().bounds() == paint::PaintRect{0, 0, 16, 8});

        SECTION("until it's accepted")
        {
          sizeBox->setEditText("8 x 4");
          button->click();
          CHECK(editor.materialName() == "rust");
          CHECK(session.isDraft("rust"));
          CHECK(!env.fileExists("textures/rust.tga"));
          CHECK(editor.canvas().isVisible());
          CHECK(header->isEnabled());

          const auto* paintDocument = session.document("rust");
          REQUIRE(paintDocument != nullptr);
          CHECK(paintDocument->bounds() == paint::PaintRect{0, 0, 8, 4});
          CHECK(paintDocument->layers().front().image().pixel(0, 0) == Red);
          CHECK(paintDocument->layers().front().image().pixel(7, 3) == Blue);
        }

        SECTION("until it's cancelled")
        {
          QTest::keyClick(&preview->canvas(), Qt::Key_Escape);
          CHECK(editor.canvas().isVisible());
          CHECK(header->isEnabled());
          CHECK(editor.materialName() == "wall");
          CHECK(QTest::qWaitFor([&]() { return !form->isVisible(); }));
        }

        SECTION("even if another texture is selected")
        {
          map.setCurrentMaterialName("floor");
          CHECK(preview->isVisible());
          map.setCurrentMaterialName("missing");
          CHECK(preview->isVisible());
          button->click();
          CHECK(editor.materialName() == "rust");
        }

        SECTION("or until a blank one is created instead")
        {
          editor.startNew();
          CHECK(editor.canvas().isVisible());
          CHECK(form->textureSize() == TextureSize{64, 64});
          CHECK(!colorsBox->isVisible());
        }

        SECTION("or until another image is imported")
        {
          editor.startImport(makeImage(6, 6));
          CHECK(preview->result().bounds() == paint::PaintRect{0, 0, 6, 6});
        }

        SECTION("without undoing anything in the texture behind it")
        {
          session.edit("wall", [&](auto& paintDocument) {
            return paintDocument.addLayer(1, "Dirt");
          });
          CHECK(!editor.canUndo());
          QTest::keyClick(&preview->canvas(), Qt::Key_Escape);
          CHECK(editor.canUndo());
        }
      }

      SECTION("and suggests a size for a large one")
      {
        editor.startImport(makeImage(1000, 500));
        CHECK(sizeBox->currentText() == "128 x 64");
        CHECK(sizeBox->findText("1000 x 500") >= 0);
        CHECK(scalingBox->currentText() == "Smooth");

        CHECK(defaultImportSize({4000, 3000}) == TextureSize{128, 128});
        CHECK(defaultImportSize({300, 1200}) == TextureSize{32, 128});
        CHECK(defaultImportSize({5000, 1}) == TextureSize{128, 1});
        CHECK(defaultImportSize({200, 100}) == TextureSize{200, 100});
        CHECK(
          suggestImportSizes({100, 50})
          == std::vector<TextureSize>{
            {32, 16}, {64, 32}, {100, 50}, {128, 64}, {256, 128}, {512, 256}});
      }

      SECTION("and lets the user choose a part")
      {
        editor.startImport(makeImage(32, 16));
        sizeBox->setEditText("16 x 16");
        CHECK(cropBox->isEnabled());
        CHECK(preview->result().pixel(0, 0) == Red);
        CHECK(preview->result().pixel(15, 0) == Blue);

        // to the left, far beyond the edge
        auto& canvas = preview->canvas();
        const auto center = canvas.rect().center();
        const auto zoom = canvas.zoom();
        const auto drag = [&](const int from, const int to) {
          QTest::mousePress(
            &canvas, Qt::LeftButton, {}, center + QPoint{int(from * zoom), 0});
          QTest::mouseMove(&canvas, center + QPoint{int(to * zoom), 0});
          QTest::mouseRelease(
            &canvas, Qt::LeftButton, {}, center + QPoint{int(to * zoom), 0});
        };
        drag(10, -10);
        CHECK(preview->result().pixel(0, 0) == Blue);

        // It comes back at once
        drag(0, 4);
        CHECK(preview->result().pixel(0, 0) == Red);
        CHECK(preview->result().pixel(4, 0) == Blue);

        cropBox->setCurrentText("Stretch");
        CHECK(preview->result().pixel(7, 0) == Red);
        CHECK(preview->result().pixel(8, 0) == Blue);
      }

      SECTION("and reduces its colours")
      {
        // The texture on the wall is blue
        map.setCurrentMaterialName("wall");
        editor.startImport(makeImage(16, 8));
        chooseColors(-1);
        CHECK(colorsBox->currentText().contains("wall"));
        CHECK(ditheringBox->isEnabled());
        const auto wallColor =
          session.document("wall")->layers().front().image().pixel(0, 0);
        CHECK(preview->result().pixel(0, 0) == wallColor);
        CHECK(preview->result().pixel(15, 0) == wallColor);

        chooseColors(4);
        CHECK(preview->result().pixel(0, 0) == Red);
        CHECK(preview->result().pixel(15, 0) == Blue);
      }

      SECTION("only with a valid size")
      {
        editor.startImport(makeImage(16, 8));
        sizeBox->setEditText("nothing");
        CHECK(!button->isEnabled());
        sizeBox->setEditText("8");
        CHECK(button->isEnabled());
      }

      SECTION("from files, the clipboard and other programs")
      {
        const auto wallPath = env.dir() / "textures/Old Wall (2).tga";
        env.createFile("textures/Old Wall (2).tga", makeTga(8, 4));
        const auto urlOf = [](const std::filesystem::path& path) {
          return QUrl::fromLocalFile(QString::fromStdString(path.string()));
        };

        editor.startImport(wallPath);
        CHECK(preview->result().bounds() == paint::PaintRect{0, 0, 8, 4});
        button->click();
        CHECK(editor.materialName() == "old_wall_2");

        auto failure = QString{};
        QObject::connect(
          &editor, &TextureEditor::importFailed, &editor, [&](const auto& failedMessage) {
            failure = failedMessage;
          });
        editor.startImport(env.dir() / "textures/broken.tga");
        CHECK(!failure.isEmpty());

        auto mimeData = QMimeData{};
        CHECK(!hasImage(mimeData));
        mimeData.setText("{ }");
        CHECK(!hasImage(mimeData));
        mimeData.setUrls({urlOf(wallPath), urlOf(wallPath)});
        CHECK(!hasImage(mimeData));
        mimeData.setUrls({urlOf(env.dir() / "a.map")});
        mimeData.setImageData(QImage{2, 2, QImage::Format_RGB32});
        CHECK(!hasImage(mimeData));

        mimeData.setUrls({urlOf(env.dir() / "textures/floor.tga")});
        auto dragEvent = QDragEnterEvent{
          QPoint{5, 5}, Qt::CopyAction, &mimeData, Qt::LeftButton, Qt::NoModifier};
        QGuiApplication::sendEvent(&editor, &dragEvent);
        CHECK(dragEvent.isAccepted());
        auto* dropHint = editor.findChild<QWidget*>("TextureEditor_DropHint");
        CHECK(dropHint->isVisible());
        auto dropEvent = QDropEvent{
          QPointF{5, 5}, Qt::CopyAction, &mimeData, Qt::LeftButton, Qt::NoModifier};
        QGuiApplication::sendEvent(&editor, &dropEvent);
        CHECK(dropEvent.isAccepted());
        CHECK(!dropHint->isVisible());
        CHECK(preview->result().bounds() == paint::PaintRect{0, 0, 16, 16});
        button->click();
        // The name is taken by the texture itself
        CHECK(editor.materialName() == "floor_2");
        editor.startImport(wallPath);

        auto image = QImage{3, 2, QImage::Format_RGB32};
        image.fill(Qt::red);
        QGuiApplication::clipboard()->setImage(image);
        // Text is pasted while the focus is in the form
        sizeBox->setFocus();
        CHECK(!editor.canPaste());
        preview->canvas().setFocus();
        CHECK(editor.canPaste());
        editor.paste();
        CHECK(preview->result().bounds() == paint::PaintRect{0, 0, 3, 2});
        CHECK(preview->result().pixel(2, 1) == Red);
        QGuiApplication::clipboard()->clear();
      }
    }

    SECTION("tabs")
    {
      using Names = std::vector<std::string>;

      auto* wallNode =
        mdl::addNode(map, mdl::parentForNodes(map), mdl::createBrushNode(map, "wall"));
      auto* floorNode =
        mdl::addNode(map, mdl::parentForNodes(map), mdl::createBrushNode(map, "floor"));
      auto* tabBar = editor.findChild<TextureTabBar*>();
      REQUIRE(tabBar != nullptr);

      SECTION("follow the selection")
      {
        editor.show();
        mdl::selectNodes(map, {wallNode});
        CHECK(editor.openMaterials() == Names{"wall"});
        CHECK(editor.materialName() == "wall");
        CHECK(tabBar->tabs().front().temporary);

        mdl::selectNodes(map, {floorNode});
        CHECK(editor.openMaterials() == Names{"wall", "floor"});
        CHECK(editor.materialName() == "floor");

        mdl::deselectAll(map);
        CHECK(editor.openMaterials() == Names{"wall", "floor"});
        mdl::selectNodes(map, {wallNode});
        CHECK(editor.openMaterials() == Names{"wall"});
        CHECK(editor.materialName() == "wall");
      }

      SECTION("open for all selected faces")
      {
        editor.show();
        mdl::selectBrushFaces(
          map,
          {{*dynamic_cast<mdl::BrushNode*>(wallNode), 0},
           {*dynamic_cast<mdl::BrushNode*>(floorNode), 0}});
        CHECK(editor.openMaterials() == Names{"wall", "floor"});
        CHECK(editor.materialName() == "floor");
      }

      SECTION("follow what was selected while the pane was hidden")
      {
        mdl::selectNodes(map, {wallNode});
        CHECK(editor.openMaterials().empty());
        editor.show();
        CHECK(editor.materialName() == "wall");
      }

      SECTION("don't switch while they are locked")
      {
        editor.show();
        mdl::selectNodes(map, {wallNode});
        editor.setLocked(true);
        mdl::deselectAll(map);
        mdl::selectNodes(map, {floorNode});
        CHECK(editor.openMaterials() == Names{"wall", "floor"});
        CHECK(editor.materialName() == "wall");

        map.setCurrentMaterialName("floor");
        CHECK(editor.materialName() == "wall");
        editor.hide();
        editor.show();
        CHECK(editor.materialName() == "wall");

        emit tabBar->tabClicked(1);
        CHECK(editor.materialName() == "floor");

        emit tabBar->tabClicked(0);
        editor.setLocked(false);
        CHECK(editor.materialName() == "floor");
      }

      SECTION("remember their undo steps, layer and view")
      {
        editor.show();
        map.setCurrentMaterialName("wall");
        editor.setColor(QColor{255, 0, 0});
        auto& canvas = editor.canvas();
        const auto at = positionOf(canvas, 1, 1);
        drag(canvas, at, at);
        session.edit("wall", [](auto& doc) { return doc.addLayer(1, "top"); });
        editor.setActiveLayer(0);
        canvas.setViewState({3.0, {2.0, 2.0}, false});

        map.setCurrentMaterialName("floor");
        CHECK(editor.openMaterials() == Names{"wall", "floor"});
        CHECK(!editor.canUndo());

        emit tabBar->tabClicked(0);
        CHECK(editor.materialName() == "wall");
        CHECK(editor.activeLayer() == 0);
        CHECK(canvas.viewState().logZoom == 3.0);
        CHECK(!canvas.viewState().fitted);
        editor.undo();
        editor.undo();
        CHECK(pixel(*session.document("wall"), 1, 1) == Blue);
      }

      SECTION("can be kept and closed")
      {
        editor.show();
        map.setCurrentMaterialName("wall");
        emit tabBar->tabKept(0);
        CHECK(!tabBar->tabs().front().temporary);
        map.setCurrentMaterialName("floor");
        CHECK(editor.openMaterials() == Names{"wall", "floor"});

        emit tabBar->tabCloseRequested(1);
        CHECK(editor.openMaterials() == Names{"wall"});
        CHECK(editor.materialName() == "wall");
        emit tabBar->tabCloseRequested(0);
        CHECK(editor.openMaterials().empty());
        CHECK(editor.materialName().empty());
        CHECK(session.document("wall") == nullptr);
      }

      SECTION("keep unsaved strokes after closing")
      {
        editor.show();
        map.setCurrentMaterialName("wall");
        const auto at = positionOf(editor.canvas(), 1, 1);
        drag(editor.canvas(), at, at);
        emit tabBar->tabCloseRequested(0);
        CHECK(session.isModified("wall"));

        editor.openMaterial("wall");
        CHECK(editor.canUndo());
      }

      SECTION("can always create a texture")
      {
        editor.show();
        map.setCurrentMaterialName("wall");
        editor.setLocked(true);
        emit tabBar->newTabClicked();
        emit tabBar->newTabClicked();
        CHECK(editor.openMaterials() == Names{"wall", ""});
        CHECK(editor.materialName().empty());
        CHECK(editor.findChild<QPushButton*>("TextureEditor_New")->isVisible());
        CHECK(editor.findChild<QPushButton*>("TextureEditor_Import")->isVisible());

        editor.findChild<QPushButton*>("TextureEditor_New")->click();
        editor.findChild<QPushButton*>("NewTextureForm_Accept")->click();
        CHECK(editor.openMaterials() == Names{"wall", "new"});
        CHECK(editor.materialName() == "new");
        CHECK(tabBar->tabs().back().draft);
        CHECK(!tabBar->tabs().front().draft);

        emit tabBar->tabCloseRequested(1);
        CHECK(editor.openMaterials() == Names{"wall"});
        CHECK(session.drafts().empty());
      }

      SECTION("save the lock and the brushes")
      {
        auto* options = editor.findChild<PaintToolOptions*>();
        REQUIRE(options != nullptr);
        editor.setLocked(true);
        options->setBrush(PaintTool::Pencil, {7, 40});
        options->setBrush(PaintTool::Eraser, {3, 100});

        auto other = TextureEditor{*document, session};
        CHECK(!other.locked());
        other.restoreState(editor.saveState());
        CHECK(other.locked());
        auto* otherOptions = other.findChild<PaintToolOptions*>();
        CHECK(otherOptions->brush(PaintTool::Line).size == 7);
        CHECK(otherOptions->brush(PaintTool::Pencil).opacity == 40);
        CHECK(otherOptions->brush(PaintTool::Eraser).size == 3);
      }
    }

    SECTION("forks a single face at its size")
    {
      auto builder = mdl::BrushBuilder{map.worldNode().mapFormat(), map.worldBounds()};
      auto brush = builder.createCuboid(vm::vec3d{48, 80, 24}, "wall") | kdl::value();
      auto* node = mdl::addNode(
        map,
        mdl::parentForNodes(map),
        std::make_unique<mdl::BrushNode>(std::move(brush)));
      auto* brushNode = dynamic_cast<mdl::BrushNode*>(node);
      REQUIRE(brushNode != nullptr);
      const auto topIndex = brushNode->brush().findFace(vm::vec3d{0, 0, 1});
      REQUIRE(topIndex != std::nullopt);

      editor.show();
      mdl::selectBrushFaces(map, {{*brushNode, *topIndex}});
      REQUIRE(editor.materialName() == "wall");
      editor.setColor(QColor{255, 0, 0});
      const auto at = positionOf(editor.canvas(), 1, 1);
      drag(editor.canvas(), at, at);

      const auto offset = brushNode->brush().face(*topIndex).uvAttributes().offset;
      editor.fork();

      REQUIRE(editor.materialName() == "wall_fork");
      CHECK(session.isDraft("wall_fork"));
      const auto& canvas = editor.canvas();
      const auto& copy = *session.document("wall_fork");
      CHECK(copy.bounds() == paint::PaintRect{0, 0, 48, 80});
      CHECK(mdl::facesWithMaterial(map, "wall_fork").size() == 1);

      // The stroke stays in the original, and the copy repeats it
      CHECK(session.isModified("wall"));
      auto redPixels = 0;
      for (auto y = 0; y < copy.height(); ++y)
      {
        for (auto x = 0; x < copy.width(); ++x)
        {
          redPixels += pixel(copy, x, y) == Red;
        }
      }
      CHECK(redPixels == 48 / 8 * 80 / 4);

      // Stays because no other face uses the texture
      mdl::deselectAll(map);
      CHECK(canvas.faceOutline().boundingRect() == QRectF{0, 0, 48, 80});

      SECTION("and undoes it")
      {
        map.undoCommand();
        map.undoCommand();
        CHECK(mdl::facesWithMaterial(map, "wall_fork").empty());
        CHECK(canvas.faceOutline().isEmpty());
      }

      SECTION("and discards it")
      {
        editor.fileActions().discardDraft("wall_fork");
        CHECK(mdl::facesWithMaterial(map, "wall").size() == 6);
        CHECK(brushNode->brush().face(*topIndex).uvAttributes().offset == offset);
        CHECK(map.currentMaterialName() == "wall");
        CHECK(editor.materialName() == "wall");
      }

      SECTION("even if it was forked twice")
      {
        mdl::selectBrushFaces(map, {{*brushNode, *topIndex}});
        editor.fork();
        CHECK(editor.materialName() == "wall_fork_2");

        editor.fileActions().discardDraft("wall_fork");
        CHECK(mdl::facesWithMaterial(map, "wall_fork_2").size() == 1);
        editor.fileActions().discardDraft("wall_fork_2");
        CHECK(mdl::facesWithMaterial(map, "wall").size() == 6);
        CHECK(brushNode->brush().face(*topIndex).uvAttributes().offset == offset);
      }
    }

    SECTION("forks the whole texture of a single face")
    {
      auto* wallNode = dynamic_cast<mdl::BrushNode*>(
        mdl::addNode(map, mdl::parentForNodes(map), mdl::createBrushNode(map, "wall")));
      REQUIRE(wallNode != nullptr);
      editor.show();
      mdl::selectBrushFaces(map, {{*wallNode, 0}});

      editor.fork(ForkTarget::SelectedFaces);
      REQUIRE(editor.materialName() == "wall_fork");
      CHECK(session.document("wall_fork")->bounds() == paint::PaintRect{0, 0, 8, 4});
      CHECK(mdl::facesWithMaterial(map, "wall_fork").size() == 1);

      auto failure = QString{};
      QObject::connect(
        &editor, &TextureEditor::forkFailed, &editor, [&](const auto& failedMessage) {
          failure = failedMessage;
        });
      mdl::deselectAll(map);
      editor.fork(ForkTarget::SelectedFace);
      CHECK(!failure.isEmpty());
      CHECK(editor.materialName() == "wall_fork");
    }

    SECTION("renames and deletes textures")
    {
      auto* wallNode =
        mdl::addNode(map, mdl::parentForNodes(map), mdl::createBrushNode(map, "wall"));
      auto* hiddenNode =
        mdl::addNode(map, mdl::parentForNodes(map), mdl::createBrushNode(map, "wall"));
      mdl::hideNodes(map, {hiddenNode});
      auto& actions = editor.fileActions();
      editor.show();
      map.setCurrentMaterialName("wall");
      REQUIRE(editor.materialName() == "wall");

      SECTION("and everything in the map follows")
      {
        mdl::selectNodes(map, {wallNode});
        REQUIRE(actions.rename("wall", "base/brick").is_success());
        CHECK(env.fileExists("textures/base/brick.tga"));
        CHECK(!env.fileExists("textures/wall.tga"));
        CHECK(mdl::facesWithMaterial(map, "wall").empty());
        CHECK(mdl::facesWithMaterial(map, "base/brick").size() == 12);
        CHECK(map.currentMaterialName() == "base/brick");
        CHECK(editor.openMaterials() == std::vector<std::string>{"base/brick"});
        CHECK(map.selection().nodes == std::vector<mdl::Node*>{wallNode});
        CHECK(hiddenNode->hidden());

        CHECK(actions.rename("base/brick", "floor").is_error());
        CHECK(mdl::facesWithMaterial(map, "base/brick").size() == 12);
      }

      SECTION("and forks remember the new name")
      {
        editor.fork(ForkTarget::AllFaces);
        REQUIRE(actions.rename("wall", "brick").is_success());
        actions.discardDraft("wall_fork");
        CHECK(mdl::facesWithMaterial(map, "brick").size() == 12);
      }

      SECTION("and their faces have no texture")
      {
        const auto deleteFile = [](const auto& path) -> Result<void> {
          std::filesystem::remove(path);
          return kdl::void_success;
        };
        REQUIRE(actions.remove("wall", deleteFile).is_success());
        CHECK(!env.fileExists("textures/wall.tga"));
        CHECK(mdl::facesWithMaterial(map, mdl::BrushFace::NoMaterialName).size() == 12);
        CHECK(editor.materialName().empty());
        CHECK(editor.openMaterials().empty());
        CHECK(map.currentMaterialName() == mdl::BrushFace::NoMaterialName);
      }

      SECTION("only if the user really wants that")
      {
        const auto answer = [&](const bool accept) {
          auto text = QString{};
          QTimer::singleShot(0, &editor, [&]() {
            if (auto* box = editor.findChild<QMessageBox*>("TextureFileActions_Delete"))
            {
              text = box->text();
              for (auto* boxButton : box->buttons())
              {
                if (
                  (box->buttonRole(boxButton) == QMessageBox::DestructiveRole) == accept)
                {
                  boxButton->click();
                  break;
                }
              }
            }
          });
          actions.remove("wall");
          return text;
        };

        CHECK(answer(false).contains("used on 12 faces"));
        CHECK(env.fileExists("textures/wall.tga"));
        CHECK(mdl::facesWithMaterial(map, "wall").size() == 12);
      }

      SECTION("in a menu")
      {
        auto menu = QMenu{};
        actions.addToMenu(menu, "wall");
        actions.addToMenu(menu, "missing");
        const auto menuActions = menu.actions();
        REQUIRE(menuActions.size() == 6);
        CHECK(menuActions[0]->isEnabled());
        CHECK(menuActions[1]->isEnabled());
        CHECK(menuActions[2]->isEnabled());
        CHECK(!menuActions[3]->isEnabled());
        CHECK(!menuActions[4]->isEnabled());
        CHECK(!menuActions[5]->isEnabled());

        editor.fork();
        menu.clear();
        actions.addToMenu(menu, "wall_fork");
        REQUIRE(menu.actions().size() == 2);
        menu.actions()[1]->trigger();
        CHECK(session.drafts().empty());
      }
    }

    SECTION("creates a new texture")
    {
      auto* wallNode =
        mdl::addNode(map, mdl::parentForNodes(map), mdl::createBrushNode(map, "wall"));
      auto* floorNode =
        mdl::addNode(map, mdl::parentForNodes(map), mdl::createBrushNode(map, "floor"));

      auto* form = editor.findChild<NewTextureForm*>();
      auto* sizeBox = editor.findChild<QComboBox*>("NewTextureForm_Size");
      auto* button = editor.findChild<QPushButton*>("NewTextureForm_Accept");
      editor.show();

      // without a current texture
      editor.findChild<QPushButton*>("TextureEditor_New")->click();
      CHECK(form->isVisible());
      CHECK(sizeBox->isVisible());
      CHECK(form->textureSize() == TextureSize{64, 64});
      CHECK(!form->useOnSelectedFaces());

      SECTION("on the selected faces, whatever they show")
      {
        mdl::selectNodes(map, {wallNode, floorNode});
        // selecting a face shows its texture, and the form must stay
        map.setCurrentMaterialName("wall");
        CHECK(editor.materialName() == "wall");
        CHECK(form->isVisible());
        CHECK(form->useOnSelectedFaces());

        sizeBox->setEditText("16 x 8");
        button->click();

        CHECK(!env.fileExists("textures/new.tga"));
        CHECK(editor.materialName() == "new");
        CHECK(session.document("new")->bounds() == paint::PaintRect{0, 0, 16, 8});
        CHECK(mdl::facesWithMaterial(map, "new").size() == 12);
        CHECK(QTest::qWaitFor([&]() { return !form->isVisible(); }));

        SECTION("which get their textures back if it's closed")
        {
          mdl::deselectAll(map);
          closeTab();
          CHECK(session.drafts().empty());
          CHECK(mdl::facesWithMaterial(map, "new").empty());
          CHECK(mdl::facesWithMaterial(map, "wall").size() == 6);
          CHECK(mdl::facesWithMaterial(map, "floor").size() == 6);
          CHECK(map.selection().nodes.empty());
        }

        SECTION("and saves it under another name")
        {
          REQUIRE(editor.fileActions().saveDraft("new", "base/panel").is_success());
          CHECK(env.fileExists("textures/base/panel.tga"));
          CHECK(!session.isDraft("base/panel"));
          CHECK(editor.materialName() == "base/panel");
          CHECK(map.currentMaterialName() == "base/panel");
          CHECK(mdl::facesWithMaterial(map, "base/panel").size() == 12);

          closeTab();
          CHECK(mdl::facesWithMaterial(map, "base/panel").size() == 12);
        }
      }

      SECTION("in the folder that the user chose")
      {
        button->click();
        const auto acceptDialog = [&](const std::filesystem::path& folder) {
          auto accepted = false;
          QTimer::singleShot(0, &editor, [&]() {
            if (auto* dialog = editor.findChild<TextureNameDialog*>())
            {
              dialog->setFolder(folder);
              accepted = true;
              dialog->findChild<QPushButton*>("TextureNameDialog_Accept")->click();
            }
          });
          const auto materialName = editor.materialName();
          return editor.fileActions().saveDraft(materialName) && accepted;
        };

        CHECK(acceptDialog(env.dir() / "textures/metal"));
        CHECK(env.fileExists("textures/metal/new.tga"));
        CHECK(editor.materialName() == "metal/new");

        // Everything new goes there, whatever is shown
        map.setCurrentMaterialName("wall");
        editor.fork();
        CHECK(editor.materialName() == "metal/wall_fork");

        // Back to the folder of the original
        CHECK(acceptDialog(env.dir() / "textures"));
        CHECK(editor.materialName() == "wall_fork");
        map.setCurrentMaterialName("metal/new");
        editor.fork();
        CHECK(editor.materialName() == "metal/new_fork");
      }

      SECTION("checks the size")
      {
        sizeBox->setEditText("big");
        CHECK(!button->isEnabled());
        sizeBox->setEditText("32");
        CHECK(button->isEnabled());

        button->click();
        editor.startNew();
        button->click();
        CHECK(editor.materialName() == "new_2");
      }
    }

    SECTION("draws with the pencil")
    {
      map.setCurrentMaterialName("wall");
      editor.show();
      editor.setColor(QColor{255, 0, 0});

      auto& canvas = editor.canvas();
      const auto from = positionOf(canvas, 1, 1);
      const auto to = positionOf(canvas, 4, 1);

      drag(canvas, from, to);
      const auto& paintDocument = *session.document("wall");
      CHECK(pixel(paintDocument, 0, 1) == Blue);
      CHECK(pixel(paintDocument, 1, 1) == Red);
      CHECK(pixel(paintDocument, 2, 1) == Red);
      CHECK(pixel(paintDocument, 4, 1) == Red);
      CHECK(pixel(paintDocument, 5, 1) == Blue);
      CHECK(name->text() == QString{"\u2022 wall"});

      SECTION("shows that the texture was saved")
      {
        REQUIRE(session.save("wall").is_success());
        CHECK(name->text() == "wall");
        CHECK(editor.canUndo());

        editor.undo();
        CHECK(name->text() == QString{"\u2022 wall"});
      }

      SECTION("fork")
      {
        auto* wallNode =
          mdl::addNode(map, mdl::parentForNodes(map), mdl::createBrushNode(map, "wall"));
        mdl::addNode(map, mdl::parentForNodes(map), mdl::createBrushNode(map, "wall"));

        auto* button = editor.findChild<QToolButton*>("TextureEditor_Fork");

        SECTION("doesn't change any faces without a selection")
        {
          button->click();
          CHECK(mdl::facesWithMaterial(map, "wall").size() == 12);
          CHECK(editor.materialName() == "wall_fork");
          CHECK(name->text().contains("not saved yet"));
        }

        SECTION("changes the selected faces")
        {
          mdl::selectNodes(map, {wallNode});
          button->click();
          CHECK(mdl::facesWithMaterial(map, "wall").size() == 6);
          CHECK(mdl::facesWithMaterial(map, "wall_fork").size() == 6);
          CHECK(map.selection().nodes == std::vector<mdl::Node*>{wallNode});
        }

        SECTION("changes all faces and shows the copy with the strokes")
        {
          editor.fork(ForkTarget::AllFaces);
          CHECK(mdl::facesWithMaterial(map, "wall").empty());
          CHECK(mdl::facesWithMaterial(map, "wall_fork").size() == 12);
          CHECK(!env.fileExists("textures/wall_fork.tga"));

          CHECK(editor.materialName() == "wall_fork");
          CHECK(editor.canUndo());
          CHECK(pixel(*session.document("wall_fork"), 1, 1) == Red);

          SECTION("and the original without them")
          {
            map.setCurrentMaterialName("wall");
            CHECK(name->text() == "wall");
            CHECK(pixel(*session.document("wall"), 1, 1) == Blue);
          }

          SECTION("and undoes the change of the faces")
          {
            map.undoCommand();
            CHECK(mdl::facesWithMaterial(map, "wall").size() == 12);
          }

          SECTION("and nothing changes in the map if the name is kept")
          {
            REQUIRE(
              editor.fileActions().saveDraft("wall_fork", "wall_fork").is_success());
            CHECK(env.fileExists("textures/wall_fork.tga"));
            CHECK(name->text() == "wall_fork");
            CHECK(mdl::facesWithMaterial(map, "wall_fork").size() == 12);
          }

          SECTION("and the original again if it's closed")
          {
            closeTab();
            CHECK(mdl::facesWithMaterial(map, "wall").size() == 12);
            CHECK(editor.materialName() == "wall");
            CHECK(!env.fileExists("textures/wall_fork.tga"));
          }
        }
      }

      SECTION("a drag is one undo step")
      {
        editor.undo();
        CHECK(pixel(paintDocument, 1, 1) == Blue);
        CHECK(pixel(paintDocument, 4, 1) == Blue);
        CHECK(!editor.canUndo());
        CHECK(name->text() == "wall");

        editor.redo();
        CHECK(pixel(paintDocument, 4, 1) == Red);
        CHECK(!editor.canRedo());
      }

      SECTION("undo during a stroke only cancels that stroke")
      {
        QTest::mousePress(&canvas, Qt::LeftButton, {}, positionOf(canvas, 6, 3));
        CHECK(pixel(paintDocument, 6, 3) == Red);

        editor.undo();
        CHECK(pixel(paintDocument, 6, 3) == Blue);
        CHECK(pixel(paintDocument, 1, 1) == Red);
        QTest::mouseRelease(&canvas, Qt::LeftButton, {}, positionOf(canvas, 6, 3));
        CHECK(editor.canUndo());
        CHECK(!editor.canRedo());
      }

      SECTION("eraser")
      {
        QTest::keyClick(&canvas, Qt::Key_E);
        CHECK(editor.tool() == PaintTool::Eraser);

        drag(canvas, from, positionOf(canvas, 2, 1));
        CHECK(pixel(paintDocument, 1, 1) == RgbaB{0, 0, 0, 0});
        CHECK(pixel(paintDocument, 2, 1) == RgbaB{0, 0, 0, 0});
        CHECK(pixel(paintDocument, 3, 1) == Red);

        editor.undo();
        CHECK(pixel(paintDocument, 1, 1) == Red);
      }

      SECTION("fill")
      {
        QTest::keyClick(&canvas, Qt::Key_G);
        editor.setColor(QColor{0, 255, 0});
        const auto Green = RgbaB{0, 255, 0, 255};

        // dragging doesn't fill anything else
        drag(canvas, from, positionOf(canvas, 6, 3));
        CHECK(pixel(paintDocument, 1, 1) == Green);
        CHECK(pixel(paintDocument, 4, 1) == Green);
        CHECK(pixel(paintDocument, 5, 1) == Blue);
        CHECK(pixel(paintDocument, 6, 3) == Blue);

        editor.undo();
        CHECK(pixel(paintDocument, 4, 1) == Red);
      }

      SECTION("shapes and selections")
      {
        const auto green = RgbaB{0, 255, 0, 255};
        const auto pixelOf = [&](const int x, const int y) {
          return session.document("wall")->layers().front().image().pixel(x, y);
        };
        const auto drag = [&](const std::vector<QPoint>& pixels) {
          emit canvas.strokeStarted(pixels.front());
          for (size_t i = 1; i < pixels.size(); ++i)
          {
            emit canvas.strokeContinued(pixels[i - 1], pixels[i]);
          }
          emit canvas.strokeFinished();
        };
        const auto before = pixelOf(2, 2);
        REQUIRE(before != green);
        editor.setColor(QColor{0, 255, 0});

        SECTION("pixel-perfect strokes")
        {
          auto* button = editor.findChild<QToolButton*>("TextureEditor_PixelPerfect");
          drag({{1, 0}, {2, 0}, {2, 1}});
          CHECK(pixelOf(2, 0) != green);
          CHECK(pixelOf(2, 1) == green);

          button->click();
          drag({{1, 0}, {2, 0}, {2, 1}});
          CHECK(pixelOf(2, 0) == green);

          auto otherEditor = TextureEditor{*document, session};
          CHECK(otherEditor.restoreState(editor.saveState()));
          CHECK(!otherEditor.findChild<QToolButton*>("TextureEditor_PixelPerfect")
                   ->isChecked());
        }

        SECTION("line")
        {
          QTest::keyClick(&canvas, Qt::Key_N);
          CHECK(editor.tool() == PaintTool::Line);
          drag({{0, 0}, {5, 3}, {2, 0}});
          CHECK(pixelOf(0, 0) == green);
          CHECK(pixelOf(2, 0) == green);
          CHECK(pixelOf(5, 3) != green);
          editor.undo();
          CHECK(pixelOf(0, 0) != green);
          CHECK(pixel(paintDocument, 1, 1) == Red);
        }

        SECTION("rectangle")
        {
          QTest::keyClick(&canvas, Qt::Key_R);
          CHECK(editor.tool() == PaintTool::Rectangle);
          drag({{1, 1}, {7, 3}, {3, 3}});
          CHECK(pixelOf(3, 3) == green);
          CHECK(pixelOf(2, 2) == before);
          CHECK(pixelOf(7, 3) != green);

          QTest::keyClick(&canvas, Qt::Key_R);
          drag({{3, 3}, {1, 1}});
          CHECK(pixelOf(2, 2) == green);
        }

        SECTION("large and transparent brushes")
        {
          auto* options = editor.findChild<PaintToolOptions*>();
          options->setBrush(PaintTool::Pencil, {3, 100});
          drag({{2, 2}});
          CHECK(pixelOf(1, 2) == green);
          CHECK(pixelOf(3, 3) == green);

          const auto oldPixel = pixelOf(5, 2);
          QTest::keyClick(&canvas, Qt::Key_BracketRight);
          CHECK(options->brush(PaintTool::Pencil).size > 3);
          options->setBrush(PaintTool::Pencil, {1, 50});
          drag({{5, 2}});
          CHECK(pixelOf(5, 2) != oldPixel);
          CHECK(pixelOf(5, 2) != green);

          editor.setTool(PaintTool::Rectangle);
          CHECK(!editor.findChild<QWidget*>("PaintToolOptions_Size")->isVisible());
          const auto corner = pixelOf(6, 1);
          drag({{6, 1}, {7, 2}});
          CHECK(pixelOf(6, 1) != corner);
          CHECK(pixelOf(6, 1) != green);

          options->setBrush(PaintTool::Eraser, {3, 100});
          QTest::keyClick(&canvas, Qt::Key_E);
          drag({{2, 2}});
          CHECK(pixelOf(3, 3) == RgbaB{0, 0, 0, 0});
        }

        SECTION("select")
        {
          drag({{0, 0}});
          QTest::keyClick(&canvas, Qt::Key_S);
          CHECK(editor.tool() == PaintTool::Select);

          drag({{1, 1}, {-3, -3}});
          CHECK(editor.selection() == paint::PaintRect{0, 0, 2, 2});

          SECTION("and move")
          {
            drag({{1, 1}, {2, 1}, {3, 1}});
            CHECK(editor.selection() == paint::PaintRect{2, 0, 2, 2});
            CHECK(pixelOf(2, 0) == green);
            CHECK(pixelOf(0, 0) == RgbaB{0, 0, 0, 0});

            QTest::keyClick(&canvas, Qt::Key_Right);
            CHECK(pixelOf(3, 0) == green);
            CHECK(pixelOf(2, 0) != green);
            CHECK(pixelOf(2, 0) != RgbaB{0, 0, 0, 0});

            editor.undo();
            editor.undo();
            CHECK(editor.selection() == paint::PaintRect{0, 0, 2, 2});
            CHECK(pixelOf(0, 0) == green);
            editor.redo();
            CHECK(editor.selection() == paint::PaintRect{2, 0, 2, 2});
          }

          SECTION("and cancel a move")
          {
            emit canvas.strokeStarted(QPoint{0, 0});
            emit canvas.strokeContinued(QPoint{0, 0}, QPoint{3, 1});
            CHECK(pixelOf(3, 1) == green);
            emit canvas.strokeCancelled();
            CHECK(pixelOf(0, 0) == green);
            CHECK(editor.selection() == paint::PaintRect{0, 0, 2, 2});
          }

          SECTION("and turn, flip and stretch")
          {
            const auto shown = [&]() {
              return std::array{
                pixelOf(0, 0), pixelOf(1, 0), pixelOf(0, 1), pixelOf(1, 1)};
            };
            const auto other = pixelOf(1, 1);
            auto* right = editor.findChild<QToolButton*>("PaintToolOptions_TurnRight");
            REQUIRE(right->isEnabled());
            right->click();
            CHECK(pixelOf(1, 0) == green);
            editor.undo();
            CHECK(pixelOf(0, 0) == green);

            editor.findChild<QToolButton*>("PaintToolOptions_FlipY")->click();
            CHECK(shown()[2] == green);
            editor.undo();

            emit canvas.reshapeStarted();
            emit canvas.reshaped(paint::SelectionShape{paint::PaintRect{0, 0, 4, 4}});
            emit canvas.strokeFinished();
            CHECK(editor.selection() == paint::PaintRect{0, 0, 4, 4});
            CHECK(pixelOf(1, 1) == green);
            CHECK(pixelOf(3, 3) == other);
            editor.undo();
            CHECK(editor.selection() == paint::PaintRect{0, 0, 2, 2});
            CHECK(pixelOf(1, 1) == other);

            emit canvas.reshapeStarted();
            emit canvas.reshaped(paint::SelectionShape{paint::PaintRect{0, 0, 4, 4}});
            emit canvas.strokeCancelled();
            CHECK(editor.selection() == paint::PaintRect{0, 0, 2, 2});
          }

          SECTION("and erase")
          {
            QTest::keyClick(&canvas, Qt::Key_Delete);
            CHECK(pixelOf(0, 0) == RgbaB{0, 0, 0, 0});
            CHECK(pixelOf(2, 0) != RgbaB{0, 0, 0, 0});
            editor.undo();
            CHECK(pixelOf(0, 0) == green);
          }

          SECTION("until something else happens")
          {
            QTest::keyClick(&canvas, Qt::Key_Escape);
            CHECK(editor.selection().empty());

            editor.selectAll();
            CHECK(editor.selection() == session.document("wall")->bounds());
            editor.setTool(PaintTool::Pencil);
            CHECK(!editor.selection().empty());
            QTest::keyClick(&canvas, Qt::Key_Escape);
            CHECK(editor.selection().empty());
          }

          SECTION("and draw only within it")
          {
            const auto outside = pixelOf(3, 1);
            editor.setTool(PaintTool::Line);
            CHECK(editor.selection() == paint::PaintRect{0, 0, 2, 2});
            drag({{0, 1}, {5, 1}});
            CHECK(pixelOf(1, 1) == green);
            CHECK(pixelOf(3, 1) == outside);

            editor.setColor(QColor{255, 0, 255});
            editor.setTool(PaintTool::Fill);
            drag({{0, 1}});
            CHECK(pixelOf(1, 1) == RgbaB{255, 0, 255, 255});
            CHECK(pixelOf(2, 1) == outside);

            // Strokes that start outside of it do nothing
            drag({{4, 2}});
            CHECK(pixelOf(4, 2) == before);

            editor.setTool(PaintTool::Select);
            drag({{0, 0}, {1, 0}});
            CHECK(pixelOf(2, 1) == RgbaB{255, 0, 255, 255});
          }

          SECTION("and add to it with the shift key")
          {
            const auto press = [&](const int x, const int y) {
              QTest::mousePress(
                &canvas, Qt::LeftButton, Qt::ShiftModifier, positionOf(canvas, x, y));
            };
            const auto release = [&](const int x, const int y) {
              QTest::mouseRelease(
                &canvas, Qt::LeftButton, Qt::ShiftModifier, positionOf(canvas, x, y));
            };

            press(5, 1);
            emit canvas.strokeContinued(QPoint{5, 1}, QPoint{6, 3});
            release(6, 3);
            CHECK(editor.selection() == paint::PaintRect{0, 0, 7, 4});

            editor.setTool(PaintTool::Rectangle);
            QTest::keyClick(&canvas, Qt::Key_R);
            drag({{0, 0}, {7, 3}});
            CHECK(pixelOf(1, 1) == green);
            CHECK(pixelOf(4, 1) != green);
            CHECK(pixelOf(5, 1) == green);
            CHECK(pixelOf(6, 3) == green);
          }

          SECTION("and copy")
          {
            auto* clipboard = QGuiApplication::clipboard();
            editor.setTool(PaintTool::Pencil);
            REQUIRE(editor.canCopy());
            editor.copy();
            CHECK(clipboard->image().size() == QSize{2, 2});
            CHECK(clipboard->image().pixelColor(0, 0) == QColor{0, 255, 0});

            SECTION("and paste into the same texture")
            {
              QTest::keyClick(&canvas, Qt::Key_Escape);
              CHECK(!editor.canCopy());
              CHECK(editor.canPaste());
              editor.paste();
              CHECK(editor.tool() == PaintTool::Select);
              CHECK(editor.selection() == paint::PaintRect{0, 0, 2, 2});

              // The copy moves, and what it covered stays
              drag({{0, 0}, {4, 0}});
              CHECK(pixelOf(4, 0) == green);
              CHECK(pixelOf(0, 0) == green);
              editor.undo();
              CHECK(pixelOf(4, 0) != green);
            }

            SECTION("and paste into another texture")
            {
              editor.openMaterial("floor");
              CHECK(editor.selection().empty());
              editor.paste();
              CHECK(editor.selection() == paint::PaintRect{0, 0, 2, 2});
              CHECK(
                session.document("floor")->layers().front().image().pixel(0, 0) == green);
              editor.undo();
              CHECK(!session.isModified("floor"));
            }

            SECTION("and cut")
            {
              editor.cut();
              CHECK(pixelOf(0, 0) == RgbaB{0, 0, 0, 0});
              editor.paste();
              CHECK(pixelOf(0, 0) == green);
            }
            clipboard->clear();
          }

          SECTION("and move over the edges of a repeated texture")
          {
            editor.findChild<QToolButton*>("TextureEditor_Tiles")->click();
            CHECK(editor.selection() == paint::PaintRect{0, 0, 2, 2});
            QTest::keyClick(&canvas, Qt::Key_Escape);
            const auto width = session.document("wall")->width();
            drag({{width, 0}, {width + 1, 1}});
            CHECK(editor.selection() == paint::PaintRect{0, 0, 2, 2});
            drag({{0, 0}, {-1, 0}});
            CHECK(pixelOf(width - 1, 0) == green);
          }

          SECTION("but not move a hidden layer")
          {
            session.edit("wall", [](auto& doc) { return doc.setLayerVisible(0, false); });
            drag({{0, 0}, {3, 1}});
            CHECK(pixelOf(0, 0) == green);
            CHECK(editor.selection() == paint::PaintRect{0, 0, 2, 2});
          }
        }
      }

      SECTION("ellipse, noise, shades and blur")
      {
        // The texture has 8 x 4 pixels
        const auto count = [&](const RgbaB& color) {
          auto result = 0;
          for (auto y = 0; y < 4; ++y)
          {
            for (auto x = 0; x < 8; ++x)
            {
              result += pixel(paintDocument, x, y) == color;
            }
          }
          return result;
        };
        const auto undoAll = [&]() {
          while (editor.canUndo())
          {
            editor.undo();
          }
        };
        undoAll();
        REQUIRE(count(Blue) == 32);
        editor.setColor(QColor{255, 0, 0});
        auto* options = editor.findChild<PaintToolOptions*>();

        SECTION("ellipse")
        {
          QTest::keyClick(&canvas, Qt::Key_O);
          CHECK(editor.tool() == PaintTool::Ellipse);
          drag(canvas, positionOf(canvas, 0, 0), positionOf(canvas, 7, 3));
          CHECK(pixel(paintDocument, 0, 0) == Blue);
          CHECK(pixel(paintDocument, 3, 0) == Red);
          CHECK(pixel(paintDocument, 0, 1) == Red);
          CHECK(pixel(paintDocument, 3, 1) == Blue);
          editor.undo();
          CHECK(count(Blue) == 32);

          QTest::keyClick(&canvas, Qt::Key_O);
          drag(canvas, positionOf(canvas, 0, 0), positionOf(canvas, 7, 3));
          CHECK(pixel(paintDocument, 0, 0) == Blue);
          CHECK(pixel(paintDocument, 3, 1) == Red);
        }

        SECTION("noise")
        {
          QTest::keyClick(&canvas, Qt::Key_D);
          CHECK(editor.tool() == PaintTool::Noise);
          options->setBrush(PaintTool::Noise, {32, 100});
          options->setNoiseDensity(50);
          drag(canvas, from, from);
          CHECK(count(Red) > 0);
          CHECK(count(Blue) > 0);
          CHECK(count(Red) + count(Blue) == 32);
          editor.undo();
          CHECK(count(Blue) == 32);

          options->setNoiseDensity(100);
          options->setNoiseVaries(true);
          drag(canvas, from, from);
          CHECK(count(Blue) == 0);
          CHECK(count(Red) < 32);
        }

        SECTION("shades")
        {
          QTest::keyClick(&canvas, Qt::Key_H);
          CHECK(editor.tool() == PaintTool::Shade);
          options->setBrush(PaintTool::Shade, {1, 100});
          const auto shade = [&](const Qt::KeyboardModifiers modifiers) {
            QTest::mousePress(&canvas, Qt::LeftButton, modifiers, from);
            QTest::mouseRelease(&canvas, Qt::LeftButton, modifiers, from);
          };

          // Blue isn't in the ramp
          shade({});
          CHECK(count(Blue) == 31);
          const auto darker = pixel(paintDocument, 1, 1);
          CHECK(darker.get<ColorChannel::b>() < 255);
          editor.undo();

          auto* panel = editor.findChild<ColorRampPanel*>();
          REQUIRE(panel != nullptr);
          panel->setSettings({RgbaB{0, 0, 80, 255}, Blue, 2, 0});
          shade({});
          CHECK(pixel(paintDocument, 1, 1) == RgbaB{0, 0, 80, 255});
          shade(Qt::ShiftModifier);
          CHECK(pixel(paintDocument, 1, 1) == Blue);

          QTest::keyClick(&canvas, Qt::Key_H);
          CHECK(options->shadesLighter());
        }

        SECTION("blur")
        {
          drag(canvas, from, from);
          REQUIRE(pixel(paintDocument, 1, 1) == Red);
          QTest::keyClick(&canvas, Qt::Key_U);
          CHECK(editor.tool() == PaintTool::Blur);
          options->setBrush(PaintTool::Blur, {1, 100});
          drag(canvas, from, from);
          CHECK(pixel(paintDocument, 1, 1) != Red);
          CHECK(pixel(paintDocument, 1, 1) != Blue);
          CHECK(count(Blue) == 31);
        }

        SECTION("ramp")
        {
          auto* button = editor.findChild<QToolButton*>("TextureEditor_Ramp");
          auto* panel = editor.findChild<ColorRampPanel*>();
          auto* colorTable = editor.findChild<ColorTable*>("TextureEditor_Palette");
          REQUIRE(button != nullptr);
          REQUIRE(panel != nullptr);
          REQUIRE(colorTable != nullptr);

          // It starts with shades of the current colour
          QTest::keyClick(&canvas, Qt::Key_K);
          CHECK(button->isChecked());
          const auto [dark, light] = paint::suggestRampEnds(Red);
          CHECK(panel->settings().from == dark);
          CHECK(panel->settings().to == light);

          panel->setSettings({RgbaB{1, 2, 3, 255}, RgbaB{200, 210, 220, 255}, 4, 0});
          emit panel->colorClicked(QColor{1, 2, 3});
          CHECK(editor.color() == QColor{1, 2, 3});

          // The palette has blue and red
          panel->findChild<QPushButton*>("ColorRampPanel_Add")->click();
          QTest::mouseClick(colorTable, Qt::LeftButton, {}, {5 + 5 * 16, 5});
          CHECK(editor.color() == QColor{200, 210, 220});
        }

        SECTION("are remembered")
        {
          options->setBrush(PaintTool::Noise, {9, 100});
          options->setBrush(PaintTool::Shade, {3, 100});
          options->setBrush(PaintTool::Blur, {5, 40});
          options->setNoiseDensity(77);
          options->setNoiseVaries(true);
          options->setShadesLighter(true);
          const auto ramp = paint::RampSettings{Red, Blue, 7, -12};
          editor.findChild<ColorRampPanel*>()->setSettings(ramp);

          auto otherEditor = TextureEditor{*document, session};
          CHECK(otherEditor.restoreState(editor.saveState()));
          const auto* otherOptions = otherEditor.findChild<PaintToolOptions*>();
          CHECK(otherOptions->brush(PaintTool::Noise) == paint::Brush{9, 100});
          CHECK(otherOptions->brush(PaintTool::Shade) == paint::Brush{3, 100});
          CHECK(otherOptions->brush(PaintTool::Blur) == paint::Brush{5, 40});
          CHECK(otherOptions->noiseDensity() == 77);
          CHECK(otherOptions->noiseVaries());
          CHECK(otherOptions->shadesLighter());
          CHECK(otherEditor.findChild<ColorRampPanel*>()->settings() == ramp);
        }
      }

      SECTION("tiles and mirrored strokes")
      {
        auto* tilesButton = editor.findChild<QToolButton*>("TextureEditor_Tiles");
        auto* mirrorXButton = editor.findChild<QToolButton*>("TextureEditor_MirrorX");
        const auto pixelOf = [&](const int x, const int y) {
          return session.document("wall")->layers().front().image().pixel(x, y);
        };
        const auto drawAt = [&](const QPoint& pixel) {
          emit canvas.strokeStarted(pixel);
          emit canvas.strokeFinished();
        };
        editor.setColor(QColor{0, 255, 0});
        const auto green = RgbaB{0, 255, 0, 255};

        SECTION("strokes stop at the edges")
        {
          drawAt({-1, 0});
          CHECK(pixelOf(7, 0) != green);
        }

        SECTION("strokes on the copies change the texture")
        {
          tilesButton->click();
          CHECK(canvas.tiled());
          drawAt({-1, 5});
          CHECK(pixelOf(7, 1) == green);

          editor.setColor(Qt::black);
          editor.setTool(PaintTool::Eyedropper);
          drawAt({15, -3});
          CHECK(editor.color() == QColor{0, 255, 0});
        }

        SECTION("strokes are mirrored")
        {
          mirrorXButton->click();
          drawAt({0, 3});
          CHECK(pixelOf(0, 3) == green);
          CHECK(pixelOf(7, 3) == green);
          CHECK(pixelOf(0, 0) != green);
          editor.undo();
          CHECK(pixelOf(0, 3) != green);
          CHECK(pixelOf(7, 3) != green);
        }

        SECTION("keys switch them")
        {
          QTest::keyClick(&canvas, Qt::Key_T);
          QTest::keyClick(&canvas, Qt::Key_X);
          CHECK(tilesButton->isChecked());
          CHECK(mirrorXButton->isChecked());
          QTest::keyClick(&canvas, Qt::Key_X);
          CHECK(!mirrorXButton->isChecked());

          auto otherEditor = TextureEditor{*document, session};
          CHECK(otherEditor.restoreState(editor.saveState()));
          CHECK(otherEditor.canvas().tiled());
        }
      }

      SECTION("eyedropper")
      {
        QTest::keyClick(&canvas, Qt::Key_E);
        QTest::keyClick(&canvas, Qt::Key_I);

        SECTION("picks a colour and returns to the previous tool")
        {
          QTest::mousePress(&canvas, Qt::LeftButton, {}, positionOf(canvas, 6, 3));
          CHECK(editor.color() == QColor{0, 0, 255});
          CHECK(editor.tool() == PaintTool::Eyedropper);

          QTest::mouseRelease(&canvas, Qt::LeftButton, {}, positionOf(canvas, 6, 3));
          CHECK(editor.tool() == PaintTool::Eraser);
          CHECK(pixel(paintDocument, 6, 3) == Blue);
        }

        SECTION("ignores what is outside of the texture")
        {
          drag(canvas, {1, 1}, {2, 2});
          CHECK(editor.color() == QColor{255, 0, 0});
          CHECK(editor.tool() == PaintTool::Eyedropper);
        }

        SECTION("Escape restores the colour")
        {
          QTest::mousePress(&canvas, Qt::LeftButton, {}, positionOf(canvas, 6, 3));
          QTest::keyClick(&canvas, Qt::Key_Escape);
          CHECK(editor.color() == QColor{255, 0, 0});
          CHECK(pixel(paintDocument, 1, 1) == Red);
        }
      }

      SECTION("Alt picks a colour with any tool")
      {
        const auto position = positionOf(canvas, 6, 3);
        QTest::mousePress(&canvas, Qt::LeftButton, Qt::AltModifier, position);
        QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::AltModifier, position);
        CHECK(editor.color() == QColor{0, 0, 255});
        CHECK(editor.tool() == PaintTool::Pencil);
        CHECK(pixel(paintDocument, 6, 3) == Blue);
      }

      SECTION("tool buttons")
      {
        const auto buttons =
          editor.findChild<PaintToolBar*>()->findChildren<QToolButton*>();
        REQUIRE(buttons.size() == 11);

        buttons[1]->click();
        CHECK(editor.tool() == PaintTool::Eraser);

        // This is how assistive technology presses a button
        buttons[long(PaintTool::Eyedropper)]->toggle();
        CHECK(editor.tool() == PaintTool::Eyedropper);

        // The eyedropper returns to the eraser, and the buttons follow
        QTest::mouseClick(&canvas, Qt::LeftButton, {}, from);
        CHECK(editor.tool() == PaintTool::Eraser);
        CHECK(buttons[1]->isChecked());
        CHECK(!buttons[long(PaintTool::Eyedropper)]->isChecked());

        // Choosing a shape again fills it
        const auto* toolBar = editor.findChild<PaintToolBar*>();
        for (const auto shape : {PaintTool::Rectangle, PaintTool::Ellipse})
        {
          auto* shapeButton = buttons[long(shape)];
          QTest::mouseClick(shapeButton, Qt::LeftButton);
          CHECK(editor.tool() == shape);
          CHECK(!toolBar->shapeFilled(shape));
          QTest::mouseClick(shapeButton, Qt::LeftButton);
          CHECK(toolBar->shapeFilled(shape));
          QTest::mouseClick(shapeButton, Qt::LeftButton);
          CHECK(!toolBar->shapeFilled(shape));
        }
      }

      SECTION("keys don't change the tool during a stroke")
      {
        QTest::mousePress(&canvas, Qt::LeftButton, {}, from);
        QTest::keyClick(&canvas, Qt::Key_E);
        CHECK(editor.tool() == PaintTool::Pencil);
        QTest::mouseRelease(&canvas, Qt::LeftButton, {}, from);
      }

      SECTION("palette")
      {
        auto* colorTable = editor.findChild<ColorTable*>("TextureEditor_Palette");
        REQUIRE(colorTable != nullptr);
        CHECK(colorTable->isVisible());

        // The colour of the texture comes first, then the colour that was drawn with
        QTest::mouseClick(colorTable, Qt::LeftButton, {}, {5, 5});
        CHECK(editor.color() == QColor{0, 0, 255});
        QTest::mouseClick(colorTable, Qt::LeftButton, {}, {5 + 16, 5});
        CHECK(editor.color() == QColor{255, 0, 0});
        QTest::mouseClick(colorTable, Qt::LeftButton, {}, {5 + 2 * 16, 5});
        CHECK(editor.color() == QColor{255, 0, 0});

        map.setCurrentMaterialName("broken");
        CHECK(!colorTable->isVisible());
      }

      SECTION("strokes are kept while another texture is shown")
      {
        map.setCurrentMaterialName("floor");
        CHECK(!editor.canUndo());
        map.setCurrentMaterialName("wall");
        CHECK(editor.canUndo());
        CHECK(name->text() == QString{"\u2022 wall"});
      }

      SECTION("switching the texture during a stroke ends the stroke")
      {
        QTest::mousePress(&canvas, Qt::LeftButton, {}, positionOf(canvas, 6, 3));
        map.setCurrentMaterialName("floor");
        QTest::mouseMove(&canvas, to);
        QTest::mouseRelease(&canvas, Qt::LeftButton, {}, to);

        CHECK(!session.document("wall")->strokeActive());
        CHECK(!session.isModified("floor"));
      }
    }
  }

  SECTION("in a map window")
  {
    mdl::addNodes(
      map,
      mdl::parentForNodes(map),
      kdl::vec_from<std::unique_ptr<mdl::Node>>(
        std::make_unique<mdl::EntityNode>(mdl::Entity{})));
    map.setCurrentMaterialName("wall");

    // The window isn't shown because the map views cannot render without their shaders
    auto window = MapWindow{appController, std::move(document)};
    auto* editor = window.findChild<TextureEditor*>();
    REQUIRE(editor != nullptr);
    CHECK(editor->isHidden());

    window.toggleTextureEditor();
    CHECK(!editor->isHidden());

    SECTION("undo acts on the pane with the focus")
    {
      REQUIRE(!window.textureEditorHasFocus());
      CHECK(window.canUndo());

      editor->canvas().setFocus();
      REQUIRE(window.textureEditorHasFocus());
      CHECK(!window.canUndo());
      window.undo();
      CHECK(map.canUndoCommand());

      window.currentMapViewBase()->setFocus();
      REQUIRE(!window.textureEditorHasFocus());
      window.undo();
      CHECK(!map.canUndoCommand());
      CHECK(window.canRedo());

      editor->canvas().setFocus();
      CHECK(!window.canRedo());
    }

    SECTION("select all acts on the pane with the focus")
    {
      editor->canvas().setFocus();
      window.selectAll();
      CHECK(!map.selection().hasNodes());

      window.currentMapViewBase()->setFocus();
      window.selectAll();
      CHECK(map.selection().hasNodes());
    }

    SECTION("images are pasted into the pane if it has the focus")
    {
      auto image = QImage{3, 2, QImage::Format_RGB32};
      image.fill(Qt::red);
      QGuiApplication::clipboard()->setImage(image);

      window.currentMapViewBase()->setFocus();
      CHECK(!window.canPasteTexture());

      editor->canvas().setFocus();
      CHECK(window.canPasteTexture());
      window.pasteAtCursorPosition();
      CHECK(!editor->findChild<ImportPreview*>()->isHidden());

      editor->canvas().setFocus();
      QGuiApplication::clipboard()->setText("{ }");
      CHECK(!window.canPasteTexture());
      QGuiApplication::clipboard()->clear();
    }

    SECTION("new textures are saved before the map")
    {
      mdl::addNode(map, mdl::parentForNodes(map), mdl::createBrushNode(map, "wall"));
      REQUIRE(map.saveAs(env.dir() / "test.map").is_success());

      // The pane only reads textures while it's visible, which works without its window
      auto* parent = editor->parentWidget();
      editor->setParent(nullptr);
      editor->setAttribute(Qt::WA_DontShowOnScreen);
      editor->show();
      editor->openMaterial("wall");
      editor->fork(ForkTarget::AllFaces);
      editor->setParent(parent);
      editor->setHidden(false);
      editor->canvas().setFocus();
      REQUIRE(editor->materialName() == "wall_fork");

      auto dialogs = 0;
      auto attempts = 0;
      const std::function<void()> acceptName = [&]() {
        auto* dialog = editor->findChild<TextureNameDialog*>();
        if (!dialog && ++attempts < 500)
        {
          // The message box can still be closing
          QTimer::singleShot(10, &window, acceptName);
        }
        else if (dialog)
        {
          ++dialogs;
          CHECK(dialog->materialName() == "wall_fork");
          dialog->findChild<QPushButton*>("TextureNameDialog_Accept")->click();
        }
      };
      const auto click = [&](const QMessageBox::ButtonRole role) {
        if (auto* box = window.findChild<QMessageBox*>("MapWindow_UnsavedTextures"))
        {
          ++dialogs;
          for (auto* button : box->buttons())
          {
            if (box->buttonRole(button) == role)
            {
              button->click();
              break;
            }
          }
        }
      };

      SECTION("if the user cancels, neither is saved")
      {
        QTimer::singleShot(0, &window, [&]() { click(QMessageBox::RejectRole); });
        CHECK(!window.saveDocument());
        CHECK(dialogs == 1);
        CHECK(map.modified());
      }

      SECTION("if the user wants to save them")
      {
        QTimer::singleShot(0, &window, [&]() {
          QTimer::singleShot(0, &window, acceptName);
          click(QMessageBox::AcceptRole);
        });
        CHECK(window.saveDocument());
        CHECK(dialogs == 2);
        CHECK(env.fileExists("textures/wall_fork.tga"));
        CHECK(!map.modified());
      }

      SECTION("if the user saves only the map")
      {
        QTimer::singleShot(0, &window, [&]() { click(QMessageBox::ActionRole); });
        CHECK(window.saveDocument());
        CHECK(dialogs == 1);
        CHECK(!env.fileExists("textures/wall_fork.tga"));
        CHECK(!map.modified());
      }

      SECTION("or on their own, and then the map doesn't ask")
      {
        QTimer::singleShot(0, &window, acceptName);
        window.save();
        CHECK(dialogs == 1);
        CHECK(env.fileExists("textures/wall_fork.tga"));
        CHECK(map.modified());

        CHECK(window.saveDocument());
        CHECK(dialogs == 1);
      }
    }

    SECTION("hiding the pane gives undo back to the map")
    {
      editor->canvas().setFocus();
      window.toggleTextureEditor();
      CHECK(editor->isHidden());
      CHECK(!window.textureEditorHasFocus());
      CHECK(window.canUndo());
    }
  }
}

} // namespace tb::ui
