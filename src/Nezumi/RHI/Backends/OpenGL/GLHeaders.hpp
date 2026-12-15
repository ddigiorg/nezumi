// =============================================================================
// GLHeaders.hpp
//
// The one place the OpenGL backend picks its GL headers. Every GL file
// includes this instead of <glad/gl.h>.
//
//   Desktop: glad's OpenGL 3.3 core loader. Newer features come from
//            extensions, which GLContext checks once at startup.
//   Web:     Emscripten's <GLES3/gl3.h> (OpenGL ES 3.0, which WebGL2 is a
//            subset of) with no loader: the functions are linked directly.
//
// NEZUMI_RHI_GLES is 1 on the web build and 0 elsewhere. Code that can't be
// shared sits behind it; the desktop path stays what it was.
//
// Extension support is queried once, when the context is created, and read
// through gl_extensions() on both platforms, so call sites never touch glad's
// GLAD_GL_* flags or WebGL's extension strings directly.
// =============================================================================

#pragma once

#if defined(__EMSCRIPTEN__)
    #define NEZUMI_RHI_GLES 1
    #include <GLES3/gl3.h>
    #include <GLES2/gl2ext.h>

    // The ES headers name some extension tokens with an _EXT suffix; the
    // backend uses the desktop spellings.
    #define GL_COMPRESSED_RED_RGTC1                 GL_COMPRESSED_RED_RGTC1_EXT
    #define GL_COMPRESSED_RGBA_BPTC_UNORM_ARB       GL_COMPRESSED_RGBA_BPTC_UNORM_EXT
    #define GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM_ARB GL_COMPRESSED_SRGB_ALPHA_BPTC_UNORM_EXT
    #define GL_TEXTURE_MAX_ANISOTROPY               GL_TEXTURE_MAX_ANISOTROPY_EXT
    #define GL_MAX_TEXTURE_MAX_ANISOTROPY           GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT

    // Object-label kinds from KHR_debug. There are no labels on the web, so
    // these only let GLDevice's set_label calls compile.
    #define GL_BUFFER       0
    #define GL_SHADER       0
    #define GL_PROGRAM      0
    #define GL_VERTEX_ARRAY 0

    // WebGL's WEBGL_draw_instanced_base_vertex_base_instance
    #include <webgl/webgl2_ext.h>
#else
    #define NEZUMI_RHI_GLES 0
    #include <glad/gl.h>
#endif

namespace Nezumi::RHI::GL {

// -----------------------------------------------------------------------------
// Optional features
// -----------------------------------------------------------------------------

struct GLExtensions {
    bool khr_debug            = false; // glObjectLabel, debug groups, debug output
    bool clip_control         = false; // glClipControl (clip-space depth 0..1)
    bool invalidate_subdata   = false; // glInvalidateFramebuffer (a hint)
    bool anisotropic          = false; // anisotropic filtering
    bool bptc                 = false; // BC7
    bool rgtc                 = false; // BC4

    // Web only. The ES 3.0 core has none of these; WebGL2 exposes them as
    // opt-in extensions, which GLContext enables when the browser has them.
    bool color_buffer_float   = false; // render to RGBA16F / RG16F / R16F / the 32F formats
    bool float_blend          = false; // blend into 32F targets
    bool float_linear         = false; // filter 32F textures with LINEAR
    bool base_vertex          = false; // glDrawElementsInstancedBaseVertex
};

inline GLExtensions g_gl_extensions;

inline const GLExtensions& gl_extensions() noexcept { return g_gl_extensions; }

// -----------------------------------------------------------------------------
// Per-draw-buffer state
//
// Enabling blending and setting the color write mask per draw buffer is
// OpenGL 3.0 on desktop but ES 3.2 / OES_draw_buffers_indexed, which WebGL2
// doesn't have. On the web these change all draw buffers at once; GLDevice
// rejects pipelines whose color targets disagree about either, so the result
// is the same.
// -----------------------------------------------------------------------------

inline void gl_set_blend_enabled(GLuint draw_buffer, bool enabled) {
#if NEZUMI_RHI_GLES
    (void)draw_buffer;
    if (enabled) glEnable(GL_BLEND); else glDisable(GL_BLEND);
#else
    if (enabled) glEnablei(GL_BLEND, draw_buffer); else glDisablei(GL_BLEND, draw_buffer);
#endif
}

inline void gl_set_color_mask(GLuint draw_buffer, GLboolean r, GLboolean g, GLboolean b, GLboolean a) {
#if NEZUMI_RHI_GLES
    (void)draw_buffer;
    glColorMask(r, g, b, a);
#else
    glColorMaski(draw_buffer, r, g, b, a);
#endif
}

// The depth range, as a float: ES has no glDepthRange(double).
inline void gl_set_depth_range(float near_depth, float far_depth) {
#if NEZUMI_RHI_GLES
    glDepthRangef(near_depth, far_depth);
#else
    glDepthRange(static_cast<GLdouble>(near_depth), static_cast<GLdouble>(far_depth));
#endif
}

// Reads the current context's extensions into gl_extensions() (and, on the
// web, enables the ones the backend uses). Called by GLContext.
void load_gl_extensions();

} // namespace Nezumi::RHI::GL
