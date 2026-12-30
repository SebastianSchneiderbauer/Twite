/*
 Copyright (C) 2024 Kristian Duske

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

#pragma once

#include "base/Color.h"
#include "gl/GlUtils.h"
#include "gl/TextureBuffer.h"
#include "img/ImageAlphaDomain.h"

#include "kd/reflection_decl.h"

#include <variant>
#include <vector>

namespace tb::gl
{
class Gl;

struct NoEmbeddedDefaults
{
  kdl_reflect_decl_empty(NoEmbeddedDefaults);
};

struct Q2EmbeddedDefaults
{
  int flags;
  int contents;
  int value;

  kdl_reflect_decl(Q2EmbeddedDefaults, flags, contents, value);
};

using EmbeddedDefaults = std::variant<NoEmbeddedDefaults, Q2EmbeddedDefaults>;

std::ostream& operator<<(std::ostream& lhs, const EmbeddedDefaults& rhs);

struct TextureLoadedState
{
  std::vector<TextureBuffer> buffers;

  kdl_reflect_decl(TextureLoadedState, buffers);
};

struct TextureReadyState
{
  GLuint textureId;
  bool useMipmap;
  size_t uploadedMipLevels;

  kdl_reflect_decl(TextureReadyState, textureId, useMipmap, uploadedMipLevels);
};

struct TextureDroppedState
{
  kdl_reflect_decl_empty(TextureDroppedState);
};

using TextureState =
  std::variant<TextureLoadedState, TextureReadyState, TextureDroppedState>;

/**
 * New pixels for a rectangle of one mip level of a texture.
 *
 * The position and size are in pixels of that mip level. The buffer holds tightly packed
 * rows in the format of the texture.
 */
struct TexturePatch
{
  size_t mipLevel;
  size_t x;
  size_t y;
  size_t width;
  size_t height;
  TextureBuffer buffer;

  kdl_reflect_decl(TexturePatch, mipLevel, x, y, width, height, buffer);
};

class Texture
{
private:
  size_t m_width;
  size_t m_height;
  Color m_averageColor;

  GLenum m_format;
  img::ImageAlphaDomain m_alphaDomain = img::ImageAlphaDomain::Opaque;

  EmbeddedDefaults m_embeddedDefaults;

  mutable TextureState m_state;
  std::vector<TexturePatch> m_pendingPatches;

  // Whether the uploaded pixels still have another size
  bool m_wasResized = false;

  kdl_reflect_decl(
    Texture,
    m_width,
    m_height,
    m_averageColor,
    m_format,
    m_alphaDomain,
    m_embeddedDefaults,
    m_state,
    m_pendingPatches,
    m_wasResized);

public:
  Texture(
    size_t width,
    size_t height,
    Color averageColor,
    GLenum format,
    EmbeddedDefaults embeddedDefaults,
    std::vector<TextureBuffer> buffers);

  Texture(
    size_t width,
    size_t height,
    Color averageColor,
    GLenum format,
    EmbeddedDefaults embeddedDefaults,
    TextureBuffer buffer);

  Texture(size_t width, size_t height);

  Texture(const Texture& other) = delete;
  Texture(Texture&& other) = default;

  Texture& operator=(const Texture& other) = delete;
  Texture& operator=(Texture&& other) = default;

  ~Texture() = default;

  size_t width() const;
  size_t height() const;
  vm::vec2f sizef() const;
  const Color& averageColor() const;

  GLenum format() const;

  img::ImageAlphaDomain alphaDomain() const;
  void setAlphaDomain(img::ImageAlphaDomain alphaDomain);

  const EmbeddedDefaults& embeddedDefaults() const;

  /**
   * The number of mip levels that were loaded, or, once this texture is ready, the number
   * of mip levels that were uploaded. Zero if this texture was dropped.
   */
  size_t mipLevelCount() const;

  bool isReady() const;

  bool activate(Gl& gl, int minFilter, int magFilter) const;
  bool deactivate(Gl& gl) const;

  void upload(Gl& gl);
  void drop(Gl& gl);

  /**
   * Queues new pixels for a part of this texture. They become visible once the pending
   * patches are uploaded. Patches are applied in the order in which they were queued.
   *
   * The texture must not be compressed, and the patch must lie within its mip level.
   */
  void queuePatch(TexturePatch patch);

  /**
   * Changes the size of this texture and discards its pixels and its pending patches. The
   * number of mip levels stays the same. Call this right before queueing patches that
   * cover every mip level. The old pixels are shown until they are uploaded.
   *
   * The texture must not be compressed, and the size must be positive.
   */
  void resize(size_t width, size_t height);

  /**
   * Indicates whether there are patches that can be uploaded now, that is, whether this
   * texture is ready and has pending patches.
   */
  bool needsPatching() const;

  /**
   * Uploads all pending patches into the existing texture if this texture is ready.
   * Patches for mip levels that were never uploaded are discarded.
   *
   * Returns true if any pixels were changed.
   */
  bool uploadPatches(Gl& gl);

  const std::vector<TextureBuffer>& buffersIfLoaded() const;

private:
  void setFilterMode(Gl& gl, int minFilter, int magFilter, bool useMipmap) const;
};

} // namespace tb::gl
