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

#include "ui/ResizeFrame.h"

#include <catch2/catch_test_macros.hpp>

namespace tb::ui
{

TEST_CASE("frameHandleAt")
{
  const auto frame = QRectF{100, 100, 80, 40};
  CHECK(frameHandleAt(frame, {97, 104}, 7) == FrameHandle{-1, -1});
  CHECK(frameHandleAt(frame, {182, 142}, 7) == FrameHandle{1, 1});
  CHECK(frameHandleAt(frame, {176, 98}, 7) == FrameHandle{1, -1});
  CHECK(frameHandleAt(frame, {125, 95}, 7) == FrameHandle{0, -1});
  CHECK(frameHandleAt(frame, {184, 120}, 7) == FrameHandle{1, 0});
  CHECK(frameHandleAt(frame, {140, 120}, 7) == FrameHandle{0, 0});
  CHECK(frameHandleAt(frame, {190, 120}, 7) == std::nullopt);
  CHECK(frameHandleAt(frame, {140, 150}, 7) == std::nullopt);

  // A small frame can still be moved
  const auto small = QRectF{100, 100, 8, 8};
  CHECK(frameHandleAt(small, {104, 104}, 7) == FrameHandle{0, 0});
  CHECK(frameHandleAt(small, {112, 112}, 7) == FrameHandle{1, 1});
  CHECK(frameHandleAt(small, {96, 104}, 7) == FrameHandle{-1, 0});
}

TEST_CASE("dragFrame")
{
  using Rect = paint::PaintRect;

  const auto frame = Rect{0, 0, 16, 8};
  const auto drag = [&](
                      const FrameHandle& handle,
                      const QPoint& offset,
                      const bool keepProportions = false) {
    return dragFrame(frame, handle, offset, keepProportions, {16, 8}, {64, 64});
  };

  SECTION("corners and sides")
  {
    CHECK(drag({1, 1}, {4, -2}) == Rect{0, 0, 20, 6});
    CHECK(drag({-1, -1}, {4, -2}) == Rect{4, -2, 12, 10});
    CHECK(drag({1, 0}, {4, 5}) == Rect{0, 0, 20, 8});
    CHECK(drag({0, -1}, {4, 5}) == Rect{0, 5, 16, 3});
  }

  SECTION("keeps the size within its limits")
  {
    CHECK(drag({1, 1}, {-100, -100}) == Rect{0, 0, 1, 1});
    CHECK(drag({-1, -1}, {100, 100}) == Rect{15, 7, 1, 1});
    CHECK(drag({-1, 0}, {-100, 0}) == Rect{-48, 0, 64, 8});
  }

  SECTION("keeps the proportions")
  {
    CHECK(drag({1, 1}, {16, 1}, true) == Rect{0, 0, 32, 16});
    CHECK(drag({-1, -1}, {8, 7}, true) == Rect{8, 4, 8, 4});
    CHECK(drag({1, 1}, {100, 0}, true) == Rect{0, 0, 64, 32});
    CHECK(drag({1, 1}, {-100, -100}, true) == Rect{0, 0, 1, 1});
    CHECK(drag({1, 0}, {4, 0}, true) == Rect{0, 0, 20, 8});
  }

  SECTION("moves the frame")
  {
    CHECK(drag({0, 0}, {3, -2}) == Rect{3, -2, 16, 8});
    CHECK(drag({0, 0}, {100, 100}) == Rect{15, 7, 16, 8});
    CHECK(drag({0, 0}, {-100, -100}) == Rect{-15, -7, 16, 8});
  }
}

} // namespace tb::ui
