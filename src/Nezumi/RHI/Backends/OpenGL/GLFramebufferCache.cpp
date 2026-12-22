// =============================================================================
// GLFramebufferCache.cpp
// =============================================================================

#include "Nezumi/RHI/Backends/OpenGL/GLFramebufferCache.hpp"

#include "Nezumi/Logger/Logger.hpp"
#include "Nezumi/RHI/Common/FormatInfo.hpp"
#include <functional>

namespace Nezumi::RHI::GL {

namespace {

// Attaches mip 0 of a texture. Desktop GL's glFramebufferTexture takes any
// texture type (arrays and cubes become layered attachments); ES has only the
// per-image calls, so there an array or 3D texture attaches layer 0 and a cube
// map its +X face.
void attach_texture(GLenum point, const GLTexture& texture) {
#if NEZUMI_RHI_GLES
    switch (texture.type) {
        case TextureType::Texture2DArray:
        case TextureType::Texture3D:
            glFramebufferTextureLayer(GL_FRAMEBUFFER, point, texture.id, 0, 0);
            break;
        case TextureType::TextureCube:
            glFramebufferTexture2D(GL_FRAMEBUFFER, point, GL_TEXTURE_CUBE_MAP_POSITIVE_X, texture.id, 0);
            break;
        case TextureType::Texture1D:   // not creatable on the web
        case TextureType::Texture2D:
            glFramebufferTexture2D(GL_FRAMEBUFFER, point, GL_TEXTURE_2D, texture.id, 0);
            break;
    }
#else
    glFramebufferTexture(GL_FRAMEBUFFER, point, texture.id, 0);
#endif
}

} // namespace

// -----------------------------------------------------------------------------
// FramebufferKeyHash
// -----------------------------------------------------------------------------

std::size_t FramebufferKeyHash::operator()(const FramebufferKey& key) const noexcept {
    std::size_t h = key.color_count;
    auto mix = [&h](std::uint64_t value) {
        h ^= std::hash<std::uint64_t>{}(value) + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
    };
    for (std::uint32_t i = 0; i < key.color_count; ++i) mix(key.colors[i].raw());
    mix(key.depth.raw());
    return h;
}

// -----------------------------------------------------------------------------
// GLFramebufferCache
// -----------------------------------------------------------------------------

GLFramebufferCache::~GLFramebufferCache() {
    clear();
}

GLuint GLFramebufferCache::get(
    const FramebufferKey& key,
    const GLTexturePool&  textures,
    Logger& logger
) {
    if (auto it = fbos_.find(key); it != fbos_.end()) return it->second;

    const GLuint fbo = create_(key, textures, logger);
    if (fbo) fbos_.emplace(key, fbo);
    return fbo;
}

void GLFramebufferCache::evict(TextureHandle texture) {
    for (auto it = fbos_.begin(); it != fbos_.end();) {
        const FramebufferKey& key = it->first;

        bool uses = key.depth == texture;
        for (std::uint32_t i = 0; i < key.color_count && !uses; ++i) {
            uses = key.colors[i] == texture;
        }

        if (uses) {
            glDeleteFramebuffers(1, &it->second);
            it = fbos_.erase(it);
        } else {
            ++it;
        }
    }
}

void GLFramebufferCache::clear() {
    for (auto& [key, fbo] : fbos_) glDeleteFramebuffers(1, &fbo);
    fbos_.clear();
}

GLuint GLFramebufferCache::create_(
    const FramebufferKey& key,
    const GLTexturePool&  textures,
    Logger& logger
) const {
    // Without DSA the FBO is edited through a binding point. It's left bound
    // afterwards; every caller binds what it needs right after get().
    GLuint fbo = 0;
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);

    auto fail = [&](const char* why) -> GLuint {
        logger.error("Framebuffer creation failed: {}", why);
        glDeleteFramebuffers(1, &fbo);
        return 0;
    };

    // Color attachments
    GLenum draw_buffers[MAX_COLOR_ATTACHMENTS] = {};
    for (std::uint32_t i = 0; i < key.color_count; ++i) {
        const GLTexture* texture = textures.get(key.colors[i]);
        if (!texture) return fail("color attachment is not a live texture");

        attach_texture(GL_COLOR_ATTACHMENT0 + i, *texture);
        draw_buffers[i] = GL_COLOR_ATTACHMENT0 + i;
    }

    if (key.color_count > 0) {
        glDrawBuffers(static_cast<GLsizei>(key.color_count), draw_buffers);
    } else {
        // Before GL 4.1 a read buffer with nothing attached also makes the
        // framebuffer incomplete, so depth-only FBOs turn both off.
        // (glDrawBuffer doesn't exist in ES; glDrawBuffers does the same.)
        const GLenum none = GL_NONE;
        glDrawBuffers(1, &none);
        glReadBuffer(GL_NONE);
    }

    // Depth / stencil attachment
    if (key.depth) {
        const GLTexture* texture = textures.get(key.depth);
        if (!texture) return fail("depth attachment is not a live texture");

        const GLenum point = has_stencil(texture->format) ? GL_DEPTH_STENCIL_ATTACHMENT
                                                          : GL_DEPTH_ATTACHMENT;
        attach_texture(point, *texture);
    }

    if (glCheckFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        return fail("attachments form an incomplete framebuffer "
                    "(mismatched sizes, or a format that can't be rendered to)");
    }

    return fbo;
}

} // namespace Nezumi::RHI::GL
