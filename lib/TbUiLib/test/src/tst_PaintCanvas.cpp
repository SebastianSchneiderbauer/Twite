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

#include <QImage>
#include <QSignalSpy>
#include <QStyle>
#include <QtTest/QTest>

#include "paint/PaintDocument.h"
#include "ui/PaintCanvas.h"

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
      CHECK(colorAt(canvas, {-1, 2}) == canvas.palette().color(QPalette::Base));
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
