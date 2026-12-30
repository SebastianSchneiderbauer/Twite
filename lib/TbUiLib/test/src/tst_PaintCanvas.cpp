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

#include <QApplication>
#include <QImage>
#include <QMouseEvent>
#include <QSignalSpy>
#include <QStyle>
#include <QtTest/QTest>

#include "paint/PaintDocument.h"
#include "ui/PaintCanvas.h"

#include <cmath>
#include <optional>
#include <vector>

#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{
namespace
{

/** A point in the middle of the given pixel, assuming that it's in view. */
QPoint positionOf(const PaintCanvas& canvas, const QPoint& pixel)
{
  auto result = QRect{};
  for (auto y = 0; y < canvas.height(); ++y)
  {
    for (auto x = 0; x < canvas.width(); ++x)
    {
      if (canvas.pixelAt(QPointF(x, y)) == pixel)
      {
        result |= QRect{x, y, 1, 1};
      }
    }
  }
  REQUIRE(!result.isEmpty());
  return result.center();
}

QColor colorAt(PaintCanvas& canvas, const QPoint& pixel)
{
  auto image = QImage{canvas.size(), QImage::Format_RGB32};
  canvas.render(&image);
  return image.pixelColor(positionOf(canvas, pixel));
}

/** QTest moves the actual mouse pointer if no button is pressed. */
void moveMouse(
  PaintCanvas& canvas,
  const QPoint& position,
  const Qt::MouseButtons buttons = {},
  const Qt::KeyboardModifiers modifiers = {})
{
  auto event = QMouseEvent{
    QEvent::MouseMove,
    QPointF{position},
    canvas.mapToGlobal(QPointF{position}),
    Qt::NoButton,
    buttons,
    modifiers};
  QApplication::sendEvent(&canvas, &event);
}

} // namespace

TEST_CASE("PaintCanvas")
{
  auto image = paint::PaintImage{16, 8};
  image.fillRect(image.bounds(), RgbaB{0, 0, 255, 255});
  image.setPixel(3, 2, RgbaB{255, 0, 0, 255});
  auto document = paint::PaintDocument{std::move(image)};

  auto canvas = PaintCanvas{};
  canvas.setAttribute(Qt::WA_DontShowOnScreen);
  canvas.resize(232, 200);
  canvas.setDocument(&document);

  SECTION("fits the document with the highest whole zoom level")
  {
    CHECK(canvas.zoom() == Catch::Approx(12.0));

    canvas.resize(132, 132);
    canvas.show();
    CHECK(canvas.zoom() == Catch::Approx(6.0));

    canvas.zoomOut();
    canvas.resize(232, 200);
    CHECK(canvas.zoom() == Catch::Approx(4.0));

    canvas.zoomToFit();
    CHECK(canvas.zoom() == Catch::Approx(12.0));
  }

  SECTION("draws the pixels of the document")
  {
    CHECK(colorAt(canvas, {3, 2}) == QColor{255, 0, 0});
    CHECK(colorAt(canvas, {4, 2}) == QColor{0, 0, 255});
    CHECK(colorAt(canvas, {15, 7}) == QColor{0, 0, 255});
  }

  SECTION("outlines the part that a face shows")
  {
    const auto before = canvas.grab().toImage();
    canvas.setFaceOutline(QRectF{4, 2, 6, 4});
    CHECK(canvas.zoom() == Catch::Approx(12.0));
    CHECK(canvas.grab().toImage() != before);

    canvas.setFaceOutline({});
    CHECK(canvas.faceOutline().isEmpty());
    CHECK(canvas.grab().toImage() == before);

    canvas.setFaceOutline(QRectF{4, 2, 6, 4});
    canvas.setDocument(&document);
    CHECK(canvas.faceOutline().isEmpty());
    CHECK(canvas.grab().toImage() == before);
  }

  SECTION("documentDidChange")
  {
    document.beginStroke(0);
    const auto rect = document.draw(
      [](auto& layer) { return layer.setPixel(15, 7, RgbaB{0, 255, 0, 255}); });
    document.endStroke();

    canvas.documentDidChange(rect);
    CHECK(colorAt(canvas, {15, 7}) == QColor{0, 255, 0});

    document = paint::PaintDocument{paint::PaintImage{4, 4}};
    canvas.documentDidChange(document.bounds());
    CHECK(canvas.zoom() == Catch::Approx(32.0));
  }

  SECTION("frames")
  {
    document.duplicateFrame(0);
    document.beginStroke(0, 1);
    document.draw(
      [](auto& layer) { return layer.setPixel(0, 0, RgbaB{0, 255, 0, 255}); });
    document.endStroke();
    CHECK(colorAt(canvas, {0, 0}) == QColor{0, 0, 255});

    canvas.setShownFrame({1});
    CHECK(colorAt(canvas, {0, 0}) == QColor{0, 255, 0});
    CHECK(colorAt(canvas, {3, 2}) == QColor{255, 0, 0});

    canvas.setShownFrame({1, 2, 1});
    CHECK(colorAt(canvas, {2, 1}) == QColor{0, 255, 0});
    CHECK(colorAt(canvas, {5, 3}) == QColor{255, 0, 0});

    canvas.setDocument(&document);
    CHECK(colorAt(canvas, {0, 0}) == QColor{0, 0, 255});
  }

  SECTION("zoom levels")
  {
    for (auto i = 0; i < 30; ++i)
    {
      canvas.zoomIn();
    }
    CHECK(canvas.zoom() == Catch::Approx(PaintCanvas::MaxZoom));

    for (auto i = 0; i < 30; ++i)
    {
      canvas.zoomOut();
    }
    CHECK(canvas.zoom() == Catch::Approx(PaintCanvas::MinZoom));
  }

  SECTION("a mouse wheel zooms around the pointer")
  {
    const auto position = positionOf(canvas, {3, 2});
    auto event = QWheelEvent{
      QPointF{position},
      canvas.mapToGlobal(QPointF{position}),
      QPoint{},
      QPoint{0, 120},
      Qt::NoButton,
      Qt::NoModifier,
      Qt::NoScrollPhase,
      false};
    QApplication::sendEvent(&canvas, &event);

    CHECK(canvas.zoom() == Catch::Approx(16.0));
    CHECK(canvas.pixelAt(QPointF{position}) == QPoint{3, 2});
  }

  SECTION("the zoom moves instead of jumping")
  {
    canvas.show();
    const auto position = QPointF{positionOf(canvas, {0, 0})};
    REQUIRE(canvas.style()->styleHint(QStyle::SH_Widget_Animation_Duration) > 0);

    for (auto i = 0; i < 4; ++i)
    {
      canvas.zoomIn();
    }
    CHECK(canvas.zoom() == Catch::Approx(48.0));
    CHECK(canvas.pixelAt(position) == QPoint{0, 0});
    CHECK(QTest::qWaitFor([&]() { return canvas.pixelAt(position).x() >= 5; }, 2000));

    // turning around works at any time
    canvas.zoomToFit();
    CHECK(
      QTest::qWaitFor([&]() { return canvas.pixelAt(position) == QPoint{0, 0}; }, 2000));
  }

  SECTION("strokes")
  {
    auto started = QSignalSpy{&canvas, &PaintCanvas::strokeStarted};
    auto continued = QSignalSpy{&canvas, &PaintCanvas::strokeContinued};
    auto finished = QSignalSpy{&canvas, &PaintCanvas::strokeFinished};
    auto cancelled = QSignalSpy{&canvas, &PaintCanvas::strokeCancelled};

    const auto from = positionOf(canvas, {3, 2});
    const auto to = positionOf(canvas, {6, 4});

    QTest::mousePress(&canvas, Qt::LeftButton, {}, from);
    REQUIRE(started.size() == 1);
    CHECK(started[0][0].toPoint() == QPoint{3, 2});
    CHECK(canvas.strokeActive());

    SECTION("report each pixel once")
    {
      QTest::mouseMove(&canvas, from + QPoint{1, 0});
      CHECK(continued.empty());

      QTest::mouseMove(&canvas, to);
      REQUIRE(continued.size() == 1);
      CHECK(continued[0][0].toPoint() == QPoint{3, 2});
      CHECK(continued[0][1].toPoint() == QPoint{6, 4});

      QTest::mouseRelease(&canvas, Qt::LeftButton, {}, to);
      CHECK(finished.size() == 1);
      CHECK(cancelled.empty());
    }

    SECTION("are cancelled by escape")
    {
      QTest::keyClick(&canvas, Qt::Key_Escape);
      CHECK(cancelled.size() == 1);

      QTest::mouseMove(&canvas, to);
      QTest::mouseRelease(&canvas, Qt::LeftButton, {}, to);
      CHECK(continued.empty());
      CHECK(finished.empty());
    }

    SECTION("end when the document changes")
    {
      canvas.setDocument(nullptr);
      CHECK(finished.size() == 1);
      CHECK(!canvas.strokeActive());
    }
  }

  SECTION("tiles")
  {
    canvas.setTiled(true);
    CHECK(canvas.tiled());
    // half a copy fits on each side
    CHECK(canvas.zoom() == Catch::Approx(6.0));

    SECTION("repeat the pixels of the document")
    {
      CHECK(colorAt(canvas, {3, 2}) == QColor{255, 0, 0});
      CHECK(colorAt(canvas, {3, -6}) == QColor{255, 0, 0});
      CHECK(colorAt(canvas, {3, 10}) == QColor{255, 0, 0});
      CHECK(colorAt(canvas, {19, 2}) == QColor{255, 0, 0});
      CHECK(colorAt(canvas, {20, 2}) == QColor{0, 0, 255});
      CHECK(colorAt(canvas, {-1, -1}) == QColor{0, 0, 255});
    }

    SECTION("show changes")
    {
      document.beginStroke(0);
      const auto rect = document.draw(
        [](auto& layer) { return layer.setPixel(0, 0, RgbaB{0, 255, 0, 255}); });
      document.endStroke();
      canvas.documentDidChange(rect);
      CHECK(colorAt(canvas, {16, 8}) == QColor{0, 255, 0});
    }

    SECTION("can be drawn on")
    {
      auto pixels = std::vector<QPoint>{};
      QObject::connect(
        &canvas, &PaintCanvas::strokeStarted, &canvas, [&](const auto& pixel) {
          pixels.push_back(pixel);
        });
      QTest::mouseClick(&canvas, Qt::LeftButton, {}, positionOf(canvas, {-2, 9}));
      CHECK(pixels == std::vector<QPoint>{{-2, 9}});
    }

    SECTION("go on forever, and turning them off returns to the document")
    {
      const auto drag = [&](const QPoint& from, const QPoint& to) {
        QTest::mousePress(&canvas, Qt::MiddleButton, {}, from);
        QTest::mouseMove(&canvas, to);
        QTest::mouseRelease(&canvas, Qt::MiddleButton, {}, to);
      };
      for (auto i = 0; i < 5; ++i)
      {
        drag({10, 100}, {200, 100});
      }
      const auto center = canvas.pixelAt(QRectF{canvas.rect()}.center());
      CHECK(center.x() >= 0);
      CHECK(center.x() < 16);

      canvas.setTiled(false);
      CHECK(canvas.pixelAt(QRectF{canvas.rect()}.center()) == center);
    }

    SECTION("disappear again")
    {
      canvas.setTiled(false);
      CHECK(canvas.zoom() == Catch::Approx(12.0));
      // The colours of the system can be more precise than those of an image
      CHECK(
        colorAt(canvas, {-1, 2}).rgb() == canvas.palette().color(QPalette::Base).rgb());
    }
  }

  SECTION("mirror lines")
  {
    canvas.setMirrorLines(true, false);
    auto shown = QImage{canvas.size(), QImage::Format_RGB32};
    canvas.render(&shown);
    canvas.setMirrorLines(false, false);
    auto hidden = QImage{canvas.size(), QImage::Format_RGB32};
    canvas.render(&hidden);
    CHECK(shown != hidden);
    CHECK(shown.copy(0, 0, 100, 200) == hidden.copy(0, 0, 100, 200));
  }

  SECTION("selection handles")
  {
    // 12 times 12 pixels for each pixel, and the image starts at 20, 52
    REQUIRE(canvas.zoom() == Catch::Approx(12.0));
    const auto start = paint::SelectionShape{paint::PaintRect{4, 2, 6, 4}};
    canvas.setSelection(start);
    const auto pixels = [](const double x, const double y) {
      return QPoint{20 + int(x * 12.0), 52 + int(y * 12.0)};
    };

    auto shapes = std::vector<paint::SelectionShape>{};
    QObject::connect(&canvas, &PaintCanvas::reshaped, &canvas, [&](const auto& shape) {
      shapes.push_back(shape);
      canvas.setSelection(shape);
    });
    auto reshapeStarted = QSignalSpy{&canvas, &PaintCanvas::reshapeStarted};
    auto started = QSignalSpy{&canvas, &PaintCanvas::strokeStarted};
    auto finished = QSignalSpy{&canvas, &PaintCanvas::strokeFinished};
    auto cancelled = QSignalSpy{&canvas, &PaintCanvas::strokeCancelled};

    const auto drag =
      [&](const QPoint& from, const QPoint& to, const Qt::KeyboardModifiers modifiers) {
        QTest::mousePress(&canvas, Qt::LeftButton, modifiers, from);
        CHECK(canvas.strokeActive());
        moveMouse(canvas, to, Qt::LeftButton, modifiers);
        QTest::mouseRelease(&canvas, Qt::LeftButton, modifiers, to);
        CHECK(!canvas.strokeActive());
        CHECK(started.empty());
        CHECK(reshapeStarted.size() == 1);
        CHECK(finished.size() == 1);
        REQUIRE(!shapes.empty());
        return shapes.back();
      };

    SECTION("stretch from an edge")
    {
      CHECK(
        drag(pixels(10, 4), pixels(12, 7), {}).bounds() == paint::PaintRect{4, 2, 8, 4});
    }

    SECTION("stretch from a corner")
    {
      CHECK(
        drag(pixels(4, 2), pixels(1, 1), {}).bounds() == paint::PaintRect{1, 1, 9, 5});
    }

    SECTION("stop at one pixel")
    {
      CHECK(
        drag(pixels(4, 2), pixels(15, 7), {}).bounds() == paint::PaintRect{9, 5, 1, 1});
    }

    SECTION("keep the proportions with shift")
    {
      CHECK(
        drag(pixels(10, 6), pixels(13, 6), Qt::ShiftModifier).bounds()
        == paint::PaintRect{4, 2, 9, 6});
    }

    SECTION("keep the opposite side of a rotated selection")
    {
      auto rotated = start;
      rotated.angle = 90.0;
      canvas.setSelection(rotated);

      // The right side is at the bottom now
      const auto shape = drag(pixels(7, 7), pixels(7, 8), {});
      CHECK(shape.width == 7);
      CHECK(shape.height == 4);
      CHECK(shape.angle == 90.0);
      CHECK(shape.centerX == Catch::Approx(7.0));
      CHECK(shape.centerY == Catch::Approx(4.5));
    }

    SECTION("rotate")
    {
      const auto handle = pixels(7, 2) - QPoint{0, 20};
      auto expected = start;

      SECTION("and snap to right angles")
      {
        expected.angle = 90.0;
        CHECK(drag(handle, pixels(12, 4) + QPoint{0, 1}, {}) == expected);
      }

      SECTION("to any angle")
      {
        expected.angle = 45.0;
        const auto shape = drag(handle, pixels(10, 1), {});
        CHECK(shape.angle == Catch::Approx(45.0).margin(0.5));
        CHECK(shape.centerX == start.centerX);
        CHECK(shape.width == start.width);
      }

      SECTION("counterclockwise")
      {
        CHECK(drag(handle, pixels(4, 1), {}).angle == Catch::Approx(315.0).margin(0.5));
      }

      SECTION("in steps with shift")
      {
        CHECK(drag(handle, pixels(9, 0), Qt::ShiftModifier).angle == 30.0);
      }

      SECTION("and back to exactly nothing")
      {
        QTest::mousePress(&canvas, Qt::LeftButton, {}, handle);
        QTest::mouseMove(&canvas, pixels(10, 1));
        QTest::mouseMove(&canvas, handle - QPoint{1, 0});
        CHECK(shapes.back() == start);
        canvas.finishStroke();
      }
    }

    SECTION("can be cancelled")
    {
      QTest::mousePress(&canvas, Qt::LeftButton, {}, pixels(10, 4));
      QTest::mouseMove(&canvas, pixels(12, 4));
      QTest::keyClick(&canvas, Qt::Key_Escape);
      CHECK(!canvas.strokeActive());
      CHECK(cancelled.size() == 1);
      CHECK(finished.empty());
    }

    SECTION("don't jump when the shape is wrapped")
    {
      canvas.setTiled(true);
      canvas.setViewState({std::log2(12.0), {8.0, 4.0}, false});
      QTest::mousePress(&canvas, Qt::LeftButton, {}, pixels(4, 4));
      QTest::mouseMove(&canvas, pixels(-1, 4));
      CHECK(shapes.back().bounds() == paint::PaintRect{-1, 2, 11, 4});
      auto wrapped = shapes.back();
      wrapped.centerX += 16.0;
      canvas.setSelection(wrapped);
      QTest::mouseMove(&canvas, pixels(-2, 4));
      CHECK(shapes.back().bounds() == paint::PaintRect{-2, 2, 12, 4});
    }

    SECTION("have cursors, and hide the brush")
    {
      canvas.setBrushPreview(BrushPreview{1, QColor{0, 255, 0}});
      const auto cursorAt = [&](const QPoint& position) {
        moveMouse(canvas, position);
        return canvas.cursor().shape();
      };
      CHECK(cursorAt(pixels(10, 4)) == Qt::SizeHorCursor);
      CHECK(colorAt(canvas, {10, 4}) == QColor{0, 0, 255});
      CHECK(cursorAt(pixels(7, 6)) == Qt::SizeVerCursor);
      CHECK(cursorAt(pixels(4, 2)) == Qt::SizeFDiagCursor);
      CHECK(cursorAt(pixels(10, 2)) == Qt::SizeBDiagCursor);
      CHECK(cursorAt(pixels(7, 2) - QPoint{0, 20}) == Qt::PointingHandCursor);
      CHECK(cursorAt(pixels(7, 4)) == Qt::SizeAllCursor);
      CHECK(cursorAt(pixels(14, 7)) == Qt::CrossCursor);

      auto rotated = start;
      rotated.angle = 90.0;
      canvas.setSelection(rotated);
      CHECK(cursorAt(pixels(7, 7)) == Qt::SizeVerCursor);
    }

    SECTION("leave the inside alone")
    {
      QTest::mouseClick(&canvas, Qt::LeftButton, {}, pixels(7, 4));
      CHECK(started.size() == 1);
      CHECK(reshapeStarted.empty());

      // A small selection consists of handles only, but must still be possible to move
      canvas.setSelection(paint::SelectionShape{paint::PaintRect{4, 2, 1, 1}});
      QTest::mouseClick(&canvas, Qt::LeftButton, {}, pixels(4.5, 2.5));
      CHECK(started.size() == 2);
      CHECK(reshapeStarted.empty());
    }

    SECTION("are only there while the selection can be changed")
    {
      const auto withHandles = canvas.grab().toImage();
      canvas.setSelectionHandlesVisible(false);
      CHECK(canvas.grab().toImage() != withHandles);
      QTest::mouseClick(&canvas, Qt::LeftButton, {}, pixels(10, 4));
      CHECK(reshapeStarted.empty());
      CHECK(started.size() == 1);
    }

    SECTION("don't belong to the line around the selected pixels")
    {
      canvas.setSelectionHandlesVisible(false);
      const auto box = canvas.grab().toImage();
      const auto rect = paint::PaintRect{4, 2, 6, 4};
      canvas.setSelection(
        paint::SelectionShape{rect},
        paint::PaintMask{rect, [](const int x, const int y) { return x < 6 || y < 4; }});
      const auto corner = canvas.grab().toImage();

      // The line goes around the missing corner
      const auto inside = QRect{pixels(6, 4) - QPoint{3, 3}, QSize{7, 7}};
      const auto outside = QRect{pixels(10, 6) - QPoint{3, 3}, QSize{7, 7}};
      CHECK(corner.copy(inside) != box.copy(inside));
      CHECK(corner.copy(outside) != box.copy(outside));
    }

    SECTION("disappear with the selection")
    {
      canvas.setSelection({});
      QTest::mouseClick(&canvas, Qt::LeftButton, {}, pixels(10, 4));
      CHECK(reshapeStarted.empty());
    }
  }

  SECTION("brush preview")
  {
    const auto Blue = QColor{0, 0, 255};
    const auto Green = QColor{0, 255, 0};
    canvas.setBrushPreview(BrushPreview{3, Green});
    CHECK(colorAt(canvas, {8, 4}) == Blue);

    moveMouse(canvas, positionOf(canvas, {8, 4}));
    CHECK(colorAt(canvas, {8, 4}) == Green);
    CHECK(colorAt(canvas, {7, 3}) == Green);
    CHECK(colorAt(canvas, {9, 5}) == Green);
    CHECK(colorAt(canvas, {10, 4}) == Blue);

    SECTION("has an outline")
    {
      auto picture = QImage{canvas.size(), QImage::Format_RGB32};
      canvas.render(&picture);
      const auto left = 20 + 7 * 12;
      const auto y = positionOf(canvas, {8, 4}).y();
      CHECK(picture.pixelColor(left, y).red() > 200);
      CHECK(picture.pixelColor(left - 1, y).blue() < 100);
    }

    SECTION("follows the pointer")
    {
      moveMouse(canvas, positionOf(canvas, {2, 4}));
      CHECK(colorAt(canvas, {8, 4}) == Blue);
      CHECK(colorAt(canvas, {2, 4}) == Green);
    }

    SECTION("shows only the outline during a stroke")
    {
      QTest::mousePress(&canvas, Qt::LeftButton, {}, positionOf(canvas, {8, 4}));
      CHECK(colorAt(canvas, {8, 4}) == Blue);
      QTest::mouseRelease(&canvas, Qt::LeftButton, {}, positionOf(canvas, {8, 4}));
      CHECK(colorAt(canvas, {8, 4}) == Green);
    }

    SECTION("disappears")
    {
      SECTION("when the pointer leaves")
      {
        auto event = QEvent{QEvent::Leave};
        QApplication::sendEvent(&canvas, &event);
      }

      SECTION("while space is pressed")
      {
        QTest::keyPress(&canvas, Qt::Key_Space);
      }

      SECTION("without a brush")
      {
        canvas.setBrushPreview(std::nullopt);
      }

      CHECK(colorAt(canvas, {8, 4}) == Blue);
    }
  }

  SECTION("view state")
  {
    const auto fitted = canvas.viewState();
    CHECK(fitted.fitted);

    canvas.setViewState({3.0, {2.0, 1.0}, false});
    CHECK(canvas.zoom() == Catch::Approx(8.0));
    CHECK(canvas.pixelAt(QRectF{canvas.rect()}.center()) == QPoint{2, 1});
    CHECK(!canvas.viewState().fitted);

    canvas.setViewState(fitted);
    CHECK(canvas.zoom() == Catch::Approx(12.0));
  }

  SECTION("panning")
  {
    auto started = QSignalSpy{&canvas, &PaintCanvas::strokeStarted};
    const auto position = positionOf(canvas, {8, 4});

    SECTION("with the middle mouse button")
    {
      QTest::mousePress(&canvas, Qt::MiddleButton, {}, position);
      QTest::mouseMove(&canvas, position + QPoint{24, 12});
      QTest::mouseRelease(&canvas, Qt::MiddleButton, {}, position + QPoint{24, 12});
    }

    SECTION("with the space key")
    {
      QTest::keyPress(&canvas, Qt::Key_Space);
      QTest::mousePress(&canvas, Qt::LeftButton, {}, position);
      QTest::mouseMove(&canvas, position + QPoint{24, 12});
      QTest::mouseRelease(&canvas, Qt::LeftButton, {}, position + QPoint{24, 12});
      QTest::keyRelease(&canvas, Qt::Key_Space);
    }

    CHECK(started.empty());
    CHECK(canvas.pixelAt(position + QPoint{24, 12}) == QPoint{8, 4});
  }

  SECTION("resizing")
  {
    using Rect = paint::PaintRect;
    qRegisterMetaType<Rect>();

    // With space around the image, which is 16 x 8 pixels large
    canvas.resize(400, 300);
    canvas.setTiled(true);
    canvas.startResizing({64, 64});
    canvas.show();
    canvas.setBrushPreview(BrushPreview{});
    CHECK(canvas.resizing());
    CHECK(canvas.resizeRect() == document.bounds());

    auto started = QSignalSpy{&canvas, &PaintCanvas::strokeStarted};
    auto changed = QSignalSpy{&canvas, &PaintCanvas::resizeRectChanged};
    const auto zoom = int(std::lround(canvas.zoom()));

    // The corners of the image
    const auto topLeft = positionOf(canvas, {0, 0}) - QPoint{zoom / 2, zoom / 2};
    const auto bottomRight = topLeft + QPoint{16 * zoom, 8 * zoom};

    SECTION("dragging a corner")
    {
      QTest::mousePress(&canvas, Qt::LeftButton, {}, bottomRight);
      moveMouse(canvas, bottomRight + QPoint{3 * zoom, -2 * zoom}, Qt::LeftButton);
      CHECK(canvas.resizeRect() == Rect{0, 0, 19, 6});
      REQUIRE(changed.size() == 1);
      CHECK(changed[0][0].value<Rect>() == Rect{0, 0, 19, 6});

      SECTION("until the button is released")
      {
        QTest::mouseRelease(&canvas, Qt::LeftButton);
        moveMouse(canvas, topLeft);
        CHECK(canvas.resizeRect() == Rect{0, 0, 19, 6});
      }

      SECTION("Escape brings the old frame back")
      {
        QTest::keyClick(&canvas, Qt::Key_Escape);
        CHECK(canvas.resizeRect() == Rect{0, 0, 16, 8});
        CHECK(canvas.resizing());
      }
      CHECK(changed.back()[0].value<Rect>() == canvas.resizeRect());
      CHECK(started.empty());
    }

    SECTION("dragging a side or the frame")
    {
      const auto left = QPoint{topLeft.x(), topLeft.y() + 3 * zoom};
      QTest::mousePress(&canvas, Qt::LeftButton, {}, left);
      moveMouse(canvas, left + QPoint{2 * zoom, zoom}, Qt::LeftButton);
      QTest::mouseRelease(&canvas, Qt::LeftButton);
      CHECK(canvas.resizeRect() == Rect{2, 0, 14, 8});

      const auto inside = positionOf(canvas, {8, 4});
      const auto newZoom = int(std::lround(canvas.zoom()));
      QTest::mousePress(&canvas, Qt::LeftButton, {}, inside);
      moveMouse(canvas, inside + QPoint{newZoom, -newZoom}, Qt::LeftButton);
      QTest::mouseRelease(&canvas, Qt::LeftButton);
      CHECK(canvas.resizeRect() == Rect{3, -1, 14, 8});
      CHECK(started.empty());
    }

    SECTION("shows the result")
    {
      canvas.setTiled(false);
      canvas.setResizeRect({0, 0, 14, 10});
      CHECK(changed.empty());
      CHECK(colorAt(canvas, {3, 2}) == QColor{255, 0, 0});
      // Cut off, so it's paler than the rest
      CHECK(colorAt(canvas, {15, 5}) != QColor{0, 0, 255});
      // New, so it's a part of the checkerboard
      const auto added = colorAt(canvas, {5, 9});
      CHECK(added.red() == added.blue());
      CHECK(added != canvas.palette().color(QPalette::Base));
    }

    SECTION("a large size fits into the view")
    {
      canvas.setResizeRect({0, 0, 64, 64});
      CHECK(canvas.zoom() * 64 < 300);
    }

    SECTION("ends when the document has the new size")
    {
      canvas.setTiled(false);
      canvas.setResizeRect({3, 2, 10, 4});
      SECTION("and keeps the pixels where they are")
      {
        canvas.setViewState({std::log2(8.0), {8.0, 4.0}, false});
        const auto oldPosition = positionOf(canvas, {5, 4});
        document.resize({3, 2, 10, 4});
        canvas.documentDidChange(document.bounds());
        CHECK(positionOf(canvas, {2, 2}) == oldPosition);
      }

      SECTION("and fits the document again")
      {
        document.resize({3, 2, 10, 4});
        canvas.documentDidChange(document.bounds());
        CHECK(canvas.viewState().fitted);
        CHECK(canvas.zoom() == Catch::Approx(32.0));
      }

      CHECK(!canvas.resizing());
      CHECK(colorAt(canvas, {0, 0}) == QColor{255, 0, 0});
      QTest::mouseClick(&canvas, Qt::LeftButton, {}, positionOf(canvas, {1, 1}));
      CHECK(started.size() == 1);
    }

    SECTION("ends with another document")
    {
      canvas.setDocument(&document);
      CHECK(!canvas.resizing());
    }
  }

  SECTION("keeps plain keys from triggering shortcuts of the map")
  {
    auto plainKey = QKeyEvent{QEvent::ShortcutOverride, Qt::Key_Delete, Qt::NoModifier};
    plainKey.ignore();
    QApplication::sendEvent(&canvas, &plainKey);
    CHECK(plainKey.isAccepted());

    auto undoKey = QKeyEvent{QEvent::ShortcutOverride, Qt::Key_Z, Qt::ControlModifier};
    undoKey.ignore();
    QApplication::sendEvent(&canvas, &undoKey);
    CHECK(!undoKey.isAccepted());
  }

  SECTION("works without a document")
  {
    canvas.setDocument(nullptr);
    canvas.zoomIn();
    canvas.zoomToFit();
    QTest::mouseClick(&canvas, Qt::LeftButton);
    CHECK(!canvas.strokeActive());
    CHECK(!canvas.grab().isNull());
  }
}

} // namespace tb::ui
