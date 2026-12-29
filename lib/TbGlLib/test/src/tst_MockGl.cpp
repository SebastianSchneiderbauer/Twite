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

#include "gl/MockGl.h"

#include <array>
#include <tuple>

#include <catch2/catch_test_macros.hpp>

namespace tb::gl
{

TEST_CASE("MockGl")
{
  auto gl = MockGl{};

  SECTION("a call with no slot assigned throws MockGlUnexpectedCall")
  {
    CHECK_THROWS_AS(gl.clear(0), MockGlUnexpectedCall);
  }

  SECTION("a call with a slot assigned delegates to it")
  {
    auto capturedMask = GLbitfield{0};
    gl.onClear = [&](const GLbitfield mask) { capturedMask = mask; };

    gl.clear(0x1234);
    CHECK(capturedMask == 0x1234u);
  }

  SECTION("a slot's return value is passed through")
  {
    gl.onCreateProgram = []() { return GLuint{42}; };
    CHECK(gl.createProgram() == 42u);
  }

  SECTION("texSubImage2D passes its arguments through")
  {
    CHECK_THROWS_AS(
      gl.texSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, nullptr),
      MockGlUnexpectedCall);

    using Args =
      std::tuple<GLenum, GLint, GLint, GLint, GLsizei, GLsizei, GLenum, GLenum>;

    auto capturedArgs = Args{};
    auto capturedData = static_cast<const GLvoid*>(nullptr);
    gl.onTexSubImage2D = [&](
                           const GLenum target,
                           const GLint level,
                           const GLint xoffset,
                           const GLint yoffset,
                           const GLsizei width,
                           const GLsizei height,
                           const GLenum format,
                           const GLenum type,
                           const GLvoid* data) {
      capturedArgs = Args{target, level, xoffset, yoffset, width, height, format, type};
      capturedData = data;
    };

    const auto pixel = std::array<GLubyte, 4>{};
    gl.texSubImage2D(
      GL_TEXTURE_2D, 1, 2, 3, 4, 5, GL_RGBA, GL_UNSIGNED_BYTE, pixel.data());

    CHECK(capturedArgs == Args{GL_TEXTURE_2D, 1, 2, 3, 4, 5, GL_RGBA, GL_UNSIGNED_BYTE});
    CHECK(capturedData == pixel.data());
  }

  SECTION("each function is backed by its own independent slot")
  {
    gl.onClear = [](GLbitfield) {};

    // onClearColor was never assigned, so clearColor must still throw even though
    // clear (a different function) has a slot
    CHECK_THROWS_AS(gl.clearColor(0.0f, 0.0f, 0.0f, 0.0f), MockGlUnexpectedCall);
  }
}

} // namespace tb::gl
