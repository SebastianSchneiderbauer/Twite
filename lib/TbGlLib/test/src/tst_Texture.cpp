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
#include "gl/TestUtils.h"
#include "gl/Texture.h"

#include "kd/reflection_impl.h"

#include <algorithm>
#include <array>
#include <utility>
#include <vector>

#include <catch2/catch_test_macros.hpp>

namespace tb::gl
{
namespace
{

using TexParam = std::pair<GLenum, GLint>;

struct SubImageCall
{
  GLuint textureId;
  GLint mipLevel;
  GLint x;
  GLint y;
  GLsizei width;
  GLsizei height;
  GLenum format;
  std::vector<unsigned char> pixels;

  kdl_reflect_inline(
    SubImageCall, textureId, mipLevel, x, y, width, height, format, pixels);
};

TexturePatch makePatch(
  const size_t mipLevel,
  const size_t x,
  const size_t y,
  const size_t width,
  const size_t height,
  const unsigned char value)
{
  auto buffer = TextureBuffer{width * height * 4};
  std::fill_n(buffer.data(), buffer.size(), value);
  return {mipLevel, x, y, width, height, std::move(buffer)};
}

} // namespace

TEST_CASE("Texture")
{
  // NOLINTBEGIN(bugprone-use-after-move)

  auto buffers = TextureBufferList{};
  setMipBufferSize(buffers, 1, 4, 4, GL_RGBA);

  SECTION("constructor with buffers")
  {
    const auto texture = Texture{
      4,
      4,
      RgbaF{1.0f, 0.0f, 0.0f, 1.0f},
      GL_RGBA,
      Q2EmbeddedDefaults{1, 2, 3},
      std::move(buffers)};

    CHECK(texture.width() == 4u);
    CHECK(texture.height() == 4u);
    CHECK(texture.sizef() == vm::vec2f{4.0f, 4.0f});
    CHECK(texture.averageColor() == Color{RgbaF{1.0f, 0.0f, 0.0f, 1.0f}});
    CHECK(texture.format() == GL_RGBA);
    CHECK(texture.alphaDomain() == img::ImageAlphaDomain::Opaque);
    CHECK(texture.embeddedDefaults() == EmbeddedDefaults{Q2EmbeddedDefaults{1, 2, 3}});
    CHECK(texture.buffersIfLoaded().size() == 1u);
    CHECK(!texture.isReady());
  }

  SECTION("alphaDomain defaults to Opaque and round-trips through setAlphaDomain")
  {
    auto texture =
      Texture{4, 4, RgbaF{}, GL_RGBA, NoEmbeddedDefaults{}, std::move(buffers)};

    CHECK(texture.alphaDomain() == img::ImageAlphaDomain::Opaque);

    texture.setAlphaDomain(img::ImageAlphaDomain::Binary);
    CHECK(texture.alphaDomain() == img::ImageAlphaDomain::Binary);
  }

  SECTION("constructor with a single buffer")
  {
    const auto texture =
      Texture{4, 4, RgbaF{}, GL_RGBA, NoEmbeddedDefaults{}, std::move(buffers.front())};

    CHECK(texture.width() == 4u);
    CHECK(texture.buffersIfLoaded().size() == 1u);
  }

  SECTION("constructor with only a width and height")
  {
    const auto texture = Texture{8, 4};

    CHECK(texture.width() == 8u);
    CHECK(texture.height() == 4u);
    CHECK(texture.format() == GL_RGBA);
    CHECK(texture.alphaDomain() == img::ImageAlphaDomain::Opaque);
    CHECK(texture.buffersIfLoaded().empty());
  }

  SECTION("isReady, activate, deactivate, upload and drop")
  {
    auto gl = MockGl{};
    installTextureUploadSupport(gl);

    auto texture =
      Texture{4, 4, RgbaF{}, GL_RGBA, NoEmbeddedDefaults{}, std::move(buffers)};

    CHECK(!texture.isReady());
    CHECK(!texture.activate(gl, GL_LINEAR, GL_LINEAR));
    CHECK(!texture.deactivate(gl));
    CHECK(texture.buffersIfLoaded().size() == 1u);

    texture.upload(gl);
    CHECK(texture.isReady());
    CHECK(texture.buffersIfLoaded().empty());

    auto boundTextures = std::vector<GLuint>{};
    gl.onBindTexture = [&](GLenum, const GLuint id) { boundTextures.push_back(id); };

    CHECK(texture.activate(gl, GL_LINEAR, GL_LINEAR));
    CHECK(texture.deactivate(gl));

    REQUIRE(boundTextures.size() == 2u);
    CHECK(boundTextures[0] != 0u);
    CHECK(boundTextures[1] == 0u);

    // uploading an already-ready texture is a no-op that leaves it ready
    texture.upload(gl);
    CHECK(texture.isReady());

    texture.drop(gl);
    CHECK(!texture.isReady());
    CHECK(!texture.activate(gl, GL_LINEAR, GL_LINEAR));
    CHECK(!texture.deactivate(gl));
    CHECK(texture.buffersIfLoaded().empty());

    // dropping an already-dropped texture is a no-op
    texture.drop(gl);
    CHECK(!texture.isReady());

    // uploading an already-dropped texture is also a no-op
    texture.upload(gl);
    CHECK(!texture.isReady());
  }

  SECTION("mipLevelCount")
  {
    auto gl = MockGl{};
    installTextureUploadSupport(gl);
    gl.onDeleteTextures = [](GLsizei, const GLuint*) {};

    auto mipBuffers = TextureBufferList{};
    setMipBufferSize(mipBuffers, 3, 4, 4, GL_RGBA);
    auto texture =
      Texture{4, 4, RgbaF{}, GL_RGBA, NoEmbeddedDefaults{}, std::move(mipBuffers)};

    SECTION("counts the uploaded mip levels")
    {
      CHECK(texture.mipLevelCount() == 3);
      texture.upload(gl);
      CHECK(texture.mipLevelCount() == 3);
    }

    SECTION("doesn't count the skipped mip levels of a masked texture")
    {
      texture.setAlphaDomain(img::ImageAlphaDomain::Binary);
      texture.upload(gl);
      CHECK(texture.mipLevelCount() == 1);
    }

    SECTION("is zero for a dropped texture")
    {
      texture.upload(gl);
      texture.drop(gl);
      CHECK(texture.mipLevelCount() == 0);
    }
  }

  SECTION("activate selects the mipmap or masked filter mode")
  {
    auto gl = MockGl{};
    installTextureUploadSupport(gl);

    auto filterParams = std::vector<TexParam>{};
    gl.onTexParameteri = [&](GLenum, const GLenum pname, const GLint param) {
      if (pname == GL_TEXTURE_MIN_FILTER || pname == GL_TEXTURE_MAG_FILTER)
      {
        filterParams.emplace_back(pname, param);
      }
    };

    SECTION("uploads mipmaps for an unmasked, multi-level texture")
    {
      auto multiLevelBuffers = TextureBufferList{};
      setMipBufferSize(multiLevelBuffers, 2, 4, 4, GL_RGBA);

      auto texture = Texture{
        4, 4, RgbaF{}, GL_RGBA, NoEmbeddedDefaults{}, std::move(multiLevelBuffers)};

      texture.upload(gl);
      // upload() itself may already have written filter params (e.g. for a masked
      // texture); only the ones from activate() are under test here
      filterParams.clear();
      CHECK(texture.activate(gl, GL_LINEAR_MIPMAP_LINEAR, GL_NEAREST_MIPMAP_NEAREST));

      CHECK(
        filterParams
        == std::vector<TexParam>{
          {GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR},
          {GL_TEXTURE_MAG_FILTER, GL_NEAREST_MIPMAP_NEAREST}});
    }

    SECTION("falls back to the non-mipmap filter for a single-level texture")
    {
      auto texture =
        Texture{4, 4, RgbaF{}, GL_RGBA, NoEmbeddedDefaults{}, std::move(buffers)};

      texture.upload(gl);
      filterParams.clear();
      CHECK(texture.activate(gl, GL_LINEAR_MIPMAP_LINEAR, GL_NEAREST_MIPMAP_NEAREST));

      // useMipmap is false here (only one mip level), so each requested filter
      // collapses to its non-mipmap equivalent
      CHECK(
        filterParams
        == std::vector<TexParam>{
          {GL_TEXTURE_MIN_FILTER, GL_LINEAR}, {GL_TEXTURE_MAG_FILTER, GL_NEAREST}});
    }

    SECTION("forces nearest filtering for a masked texture")
    {
      auto texture =
        Texture{4, 4, RgbaF{}, GL_RGBA, NoEmbeddedDefaults{}, std::move(buffers)};
      texture.setAlphaDomain(img::ImageAlphaDomain::Binary);

      texture.upload(gl);
      filterParams.clear();
      CHECK(texture.activate(gl, GL_LINEAR_MIPMAP_LINEAR, GL_LINEAR_MIPMAP_LINEAR));

      // masked textures always force GL_NEAREST, regardless of the requested filter
      CHECK(
        filterParams
        == std::vector<TexParam>{
          {GL_TEXTURE_MIN_FILTER, GL_NEAREST}, {GL_TEXTURE_MAG_FILTER, GL_NEAREST}});
    }
  }

  SECTION("upload of a compressed texture")
  {
    auto compressedBuffers = TextureBufferList{};
    setMipBufferSize(compressedBuffers, 1, 4, 4, GL_COMPRESSED_RGBA_S3TC_DXT1_EXT);

    auto gl = MockGl{};
    installTextureUploadSupport(gl);

    auto capturedFormat = GLenum{0};
    gl.onCompressedTexImage2D = [&](
                                  GLenum,
                                  GLint,
                                  const GLenum internalformat,
                                  GLsizei,
                                  GLsizei,
                                  GLint,
                                  GLsizei,
                                  const GLvoid*) { capturedFormat = internalformat; };

    auto texture = Texture{
      4,
      4,
      RgbaF{},
      GL_COMPRESSED_RGBA_S3TC_DXT1_EXT,
      NoEmbeddedDefaults{},
      std::move(compressedBuffers)};

    texture.upload(gl);
    CHECK(texture.isReady());
    CHECK(capturedFormat == GL_COMPRESSED_RGBA_S3TC_DXT1_EXT);
  }

  SECTION("queuePatch, needsPatching and uploadPatches")
  {
    auto gl = MockGl{};
    installTextureUploadSupport(gl);

    auto boundTexture = GLuint{0};
    gl.onBindTexture = [&](GLenum, const GLuint id) { boundTexture = id; };

    auto calls = std::vector<SubImageCall>{};
    gl.onTexSubImage2D = [&](
                           GLenum,
                           const GLint mipLevel,
                           const GLint x,
                           const GLint y,
                           const GLsizei width,
                           const GLsizei height,
                           const GLenum format,
                           GLenum,
                           const GLvoid* data) {
      const auto* bytes = static_cast<const unsigned char*>(data);
      calls.push_back(
        {boundTexture,
         mipLevel,
         x,
         y,
         width,
         height,
         format,
         {bytes, bytes + width * height * 4}});
    };

    auto mipBuffers = TextureBufferList{};
    setMipBufferSize(mipBuffers, 2, 4, 4, GL_RGBA);

    auto texture =
      Texture{4, 4, RgbaF{}, GL_RGBA, NoEmbeddedDefaults{}, std::move(mipBuffers)};

    const auto pixels = [](const size_t count, const unsigned char value) {
      return std::vector<unsigned char>(count * 4, value);
    };

    SECTION("without patches, there is nothing to upload")
    {
      CHECK(!texture.needsPatching());
      CHECK(!texture.uploadPatches(gl));

      texture.upload(gl);
      CHECK(!texture.needsPatching());
      CHECK(!texture.uploadPatches(gl));
      CHECK(calls.empty());
    }

    SECTION("several patches are uploaded in order into the same texture")
    {
      texture.upload(gl);
      const auto textureId = boundTexture;
      REQUIRE(textureId != 0u);

      texture.queuePatch(makePatch(0, 1, 2, 2, 1, 10));
      texture.queuePatch(makePatch(1, 0, 1, 1, 1, 20));
      texture.queuePatch(makePatch(0, 1, 2, 3, 2, 30));
      CHECK(texture.needsPatching());
      CHECK(calls.empty());

      CHECK(texture.uploadPatches(gl));
      CHECK(
        calls
        == std::vector<SubImageCall>{
          {textureId, 0, 1, 2, 2, 1, GL_RGBA, pixels(2, 10)},
          {textureId, 1, 0, 1, 1, 1, GL_RGBA, pixels(1, 20)},
          {textureId, 0, 1, 2, 3, 2, GL_RGBA, pixels(6, 30)}});
      CHECK(boundTexture == 0u);

      CHECK(texture.isReady());
      CHECK(!texture.needsPatching());
      CHECK(!texture.uploadPatches(gl));
      CHECK(calls.size() == 3u);

      texture.activate(gl, GL_NEAREST, GL_NEAREST);
      CHECK(boundTexture == textureId);
    }

    SECTION("patches queued before the texture is ready wait for the upload")
    {
      texture.queuePatch(makePatch(0, 0, 0, 1, 1, 10));
      CHECK(!texture.needsPatching());
      CHECK(!texture.uploadPatches(gl));

      texture.upload(gl);
      CHECK(texture.needsPatching());
      CHECK(texture.uploadPatches(gl));
      CHECK(calls.size() == 1u);
    }

    SECTION("patches for mip levels that were not uploaded are discarded")
    {
      // only the first mip level of a masked texture is uploaded
      texture.setAlphaDomain(img::ImageAlphaDomain::Binary);
      texture.upload(gl);

      texture.queuePatch(makePatch(1, 0, 0, 1, 1, 10));
      CHECK(!texture.uploadPatches(gl));
      CHECK(!texture.needsPatching());

      texture.queuePatch(makePatch(0, 0, 0, 1, 1, 10));
      texture.queuePatch(makePatch(1, 0, 0, 1, 1, 10));
      CHECK(texture.uploadPatches(gl));
      REQUIRE(calls.size() == 1u);
      CHECK(calls[0].mipLevel == 0);
    }

    SECTION("resize")
    {
      using Size = std::array<int, 3>;
      auto sizes = std::vector<Size>{};
      gl.onTexImage2D = [&](
                          GLenum,
                          const GLint mipLevel,
                          GLint,
                          const GLsizei width,
                          const GLsizei height,
                          GLint,
                          GLenum,
                          GLenum,
                          const GLvoid*) { sizes.push_back({mipLevel, width, height}); };

      SECTION("an uploaded texture gets new mip levels")
      {
        texture.upload(gl);
        texture.queuePatch(makePatch(0, 3, 3, 1, 1, 10));
        sizes.clear();

        texture.resize(6, 2);
        CHECK(texture.sizef() == vm::vec2f{6, 2});
        CHECK(!texture.needsPatching());

        texture.queuePatch(makePatch(0, 0, 0, 6, 2, 20));
        texture.queuePatch(makePatch(1, 0, 0, 3, 1, 20));
        texture.queuePatch(makePatch(0, 5, 1, 1, 1, 30));
        CHECK(texture.uploadPatches(gl));
        CHECK(sizes == std::vector<Size>{{0, 6, 2}, {1, 3, 1}});
        CHECK(calls.size() == 1u);

        // From now on, patches change the texture in place again
        texture.queuePatch(makePatch(0, 0, 0, 6, 2, 40));
        CHECK(texture.uploadPatches(gl));
        CHECK(sizes.size() == 2u);
        CHECK(calls.size() == 2u);
      }

      SECTION("a texture that is not uploaded yet becomes transparent")
      {
        texture.resize(6, 2);
        REQUIRE(texture.buffersIfLoaded().size() == 2u);
        CHECK(texture.buffersIfLoaded()[0].size() == 48u);
        CHECK(texture.buffersIfLoaded()[1].size() == 12u);
        CHECK(texture.buffersIfLoaded()[0].data()[47] == 0);

        texture.upload(gl);
        CHECK(sizes == std::vector<Size>{{0, 6, 2}, {1, 3, 1}});
      }
    }

    SECTION("dropping the texture discards its patches")
    {
      texture.upload(gl);
      texture.queuePatch(makePatch(0, 0, 0, 1, 1, 10));

      texture.drop(gl);
      CHECK(!texture.needsPatching());

      texture.queuePatch(makePatch(0, 0, 0, 1, 1, 10));
      CHECK(!texture.needsPatching());
      CHECK(!texture.uploadPatches(gl));
      CHECK(calls.empty());
    }
  }

  // NOLINTEND(bugprone-use-after-move)
}

} // namespace tb::gl
