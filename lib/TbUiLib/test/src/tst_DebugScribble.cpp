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

#include "gl/MockGl.h"
#include "gl/TestUtils.h"
#include "gl/Texture.h"
#include "ui/DebugScribble.h"

#include <set>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

namespace tb::ui
{

TEST_CASE("scribbleOnTexture")
{
  auto gl = gl::MockGl{};
  gl::installTextureUploadSupport(gl);

  auto patchedMipLevels = std::set<GLint>{};
  gl.onTexSubImage2D = [&](
                         GLenum,
                         const GLint mipLevel,
                         GLint,
                         GLint,
                         GLsizei,
                         GLsizei,
                         GLenum,
                         GLenum,
                         const GLvoid*) { patchedMipLevels.insert(mipLevel); };

  SECTION("scribbles on every uploaded mip level")
  {
    // queuePatch checks that every patch lies within the texture
    const auto [width, height] = GENERATE(
      std::pair{size_t(64), size_t(64)},
      std::pair{size_t(16), size_t(128)},
      std::pair{size_t(3), size_t(1)});
    const auto format = GENERATE(GLenum(GL_RGBA), GLenum(GL_BGR));
    const auto stroke = GENERATE(size_t(0), size_t(7), size_t(100));

    auto buffers = gl::TextureBufferList{};
    gl::setMipBufferSize(buffers, 2, width, height, format);

    auto texture = gl::Texture{
      width, height, RgbaF{}, format, gl::NoEmbeddedDefaults{}, std::move(buffers)};
    texture.upload(gl);

    CHECK(scribbleOnTexture(texture, stroke));
    CHECK(texture.uploadPatches(gl));
    CHECK(patchedMipLevels == std::set<GLint>{0, 1});
  }

  SECTION("leaves compressed textures alone")
  {
    const auto format = GLenum(GL_COMPRESSED_RGBA_S3TC_DXT1_EXT);

    auto buffers = gl::TextureBufferList{};
    gl::setMipBufferSize(buffers, 1, 4, 4, format);

    auto texture =
      gl::Texture{4, 4, RgbaF{}, format, gl::NoEmbeddedDefaults{}, std::move(buffers)};
    texture.upload(gl);

    CHECK(!scribbleOnTexture(texture, 0));
    CHECK(!texture.needsPatching());
  }
}

} // namespace tb::ui
