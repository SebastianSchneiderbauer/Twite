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

#include "paint/PaintDocument.h"
#include "ui/DebugScribble.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace tb::ui
{

TEST_CASE("scribble")
{
  const auto [width, height] =
    GENERATE(std::pair{64, 64}, std::pair{16, 128}, std::pair{3, 1});
  const auto stroke = GENERATE(size_t(0), size_t(7), size_t(100));

  auto document = paint::PaintDocument{paint::PaintImage{width, height}};
  const auto original = document.flatten(document.bounds());

  const auto rect = scribble(document, stroke);
  CHECK(!rect.empty());
  CHECK(document.bounds().contains(rect));
  CHECK(document.flatten(document.bounds()) != original);

  CHECK(document.undo() == rect);
  CHECK(document.flatten(document.bounds()) == original);
  CHECK(!document.canUndo());
}

} // namespace tb::ui
