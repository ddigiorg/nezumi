// =============================================================================
// GLContext.cpp
// =============================================================================

#include "Nezumi/RHI/Backends/OpenGL/GLContext.hpp"

#include "Nezumi/Logger/Logger.hpp"
#include "Nezumi/RHI/Backends/OpenGL/GLDebug.hpp"
#include "Nezumi/RHI/Backends/OpenGL/GLInfo.hpp"
#include "Nezumi/RHI/Backends/OpenGL/GLLimits.hpp"
#include "Nezumi/RHI/Backends/OpenGL/GLHeaders.hpp"
#include <SDL3/SDL.h>
#include <stdexcept>
#include <string>

#if NEZUMI_RHI_GLES
#include <emscripten/html5.h>
#include <emscripten/html5_webgl.h>
#endif

namespace Nezumi::RHI::GL {

// =============================================================================
// Extensions
// =============================================================================

#if NEZUMI_RHI_GLES

// WebGL2 extensions are off until asked for, and a browser lists the ones it
// has either way; enabling is the real test. emscripten_webgl_enable_extension
// does both: it returns false for an extension the browser doesn't have.
void load_gl_extensions() {
    GLExtensions& e = g_gl_extensions;
    e = {};

    const EMSCRIPTEN_WEBGL_CONTEXT_HANDLE context = emscripten_webgl_get_current_context();
    auto enable = [&](const char* name) {
        return context && emscripten_webgl_enable_extension(context, name);
    };

    // Rendering to float formats, which the post-processing / bloom chain
    // does (RGBA16F). The half-float one is a subset on WebGL2, but some
    // browsers expose only it.
    e.color_buffer_float = enable("EXT_color_buffer_float");
    if (!e.color_buffer_float) e.color_buffer_float = enable("EXT_color_buffer_half_float");
    e.float_blend        = enable("EXT_float_blend");
    e.float_linear       = enable("OES_texture_float_linear");

    e.anisotropic        = enable("EXT_texture_filter_anisotropic");
    e.bptc               = enable("EXT_texture_compression_bptc");
    e.rgtc               = enable("EXT_texture_compression_rgtc");

    e.base_vertex = context && emscripten_webgl_enable_WEBGL_draw_instanced_base_vertex_base_instance(context);

    e.invalidate_subdata = true;    // core in ES 3.0
    // No KHR_debug or clip control in WebGL: both stay false.
}

#else

void load_gl_extensions() {
    GLExtensions& e = g_gl_extensions;
    e = {};
    e.khr_debug          = GLAD_GL_KHR_debug != 0;
    e.clip_control       = GLAD_GL_ARB_clip_control != 0;
    e.invalidate_subdata = GLAD_GL_ARB_invalidate_subdata != 0;
    e.anisotropic        = GLAD_GL_ARB_texture_filter_anisotropic || GLAD_GL_EXT_texture_filter_anisotropic;
    e.bptc               = GLAD_GL_ARB_texture_compression_bptc != 0;
    e.rgtc               = true;    // core in 3.0
}

#endif

// =============================================================================
// GLContext
// =============================================================================

GLContext::GLContext(SDL_Window* window, Logger* logger, bool debug, bool vsync)
    : window_(window)
    , logger_(logger)
{
    if (!window_) throw std::runtime_error("GLContext: window is null");
    if (!logger_) throw std::runtime_error("GLContext: logger is null");

    if (!(SDL_GetWindowFlags(window_) & SDL_WINDOW_OPENGL)) {
        throw std::runtime_error(
            "GLContext: window lacks SDL_WINDOW_OPENGL; "
            "call RHI::prepare_window() before creating it");
    }

    context_ = SDL_GL_CreateContext(window_);
    if (!context_) {
        throw std::runtime_error(
            std::string("SDL_GL_CreateContext failed: ") + SDL_GetError());
    }

    // From here on the context exists, so any failure must destroy it: the
    // destructor doesn't run for a constructor that throws.
    try {
#if NEZUMI_RHI_GLES
        // No loader on the web: the GLES functions are linked directly.
        GLint major = 0;
        GLint minor = 0;
        glGetIntegerv(GL_MAJOR_VERSION, &major);
        glGetIntegerv(GL_MINOR_VERSION, &minor);
#else
        // Requires the context to be current, which SDL_GL_CreateContext
        // does. SDL_GL_GetProcAddress works for GLX, EGL, and WGL alike.
        const int version = gladLoadGL(
            reinterpret_cast<GLADloadfunc>(SDL_GL_GetProcAddress));
        if (!version) {
            throw std::runtime_error("gladLoadGL failed to load OpenGL functions");
        }

        const int major = GLAD_VERSION_MAJOR(version);
        const int minor = GLAD_VERSION_MINOR(version);
#endif
        if (major < REQUIRED_MAJOR || (major == REQUIRED_MAJOR && minor < REQUIRED_MINOR)) {
            throw std::runtime_error(
                "OpenGL " + std::to_string(REQUIRED_MAJOR) + "." +
                std::to_string(REQUIRED_MINOR) + " required, driver provides " +
                std::to_string(major) + "." + std::to_string(minor));
        }

        load_gl_extensions();

        if (debug) {
            if (gl_extensions().khr_debug) {
                enable_debug_output(*logger_);
            } else {
                logger_->warn("GL_KHR_debug isn't available; driver debug output is off");
            }
        }

        // Clip-space depth 0..1 instead of GL's -1..1, matching Vulkan and
        // D3D so projection matrices are identical on every backend. Core in
        // 4.5; on older drivers it needs the extension, and without it depth
        // stays -1..1 (DeviceInfo::clip_depth_zero_to_one reports which).
        // WebGL has no such extension, so on the web depth is always -1..1.
        if (gl_extensions().clip_control) {
#if !NEZUMI_RHI_GLES
            glClipControl(GL_LOWER_LEFT, GL_ZERO_TO_ONE);
#endif
        } else {
            logger_->warn("GL_ARB_clip_control isn't available; clip-space depth is -1..1");
        }

        set_vsync(vsync);
        log_driver_info(*logger_);
    }
    catch (...) {
        SDL_GL_DestroyContext(context_);
        context_ = nullptr;
        throw;
    }
}

GLContext::~GLContext() {
    if (context_) SDL_GL_DestroyContext(context_);
}

void GLContext::swap_buffers() const {
    SDL_GL_SwapWindow(window_);
}

void GLContext::set_vsync(bool enabled) {
    // On the web the browser paces frames (requestAnimationFrame); a swap
    // interval is accepted and means nothing, so don't warn about it.
    if (!SDL_GL_SetSwapInterval(enabled ? 1 : 0)) {
        logger_->warn("Could not {} vsync: {}",
                      enabled ? "enable" : "disable", SDL_GetError());
    }
}

Extent2D GLContext::drawable_extent() const {
    int w = 0;
    int h = 0;
    SDL_GetWindowSizeInPixels(window_, &w, &h);
    return { static_cast<std::uint32_t>(w > 0 ? w : 0),
             static_cast<std::uint32_t>(h > 0 ? h : 0) };
}

} // namespace Nezumi::RHI::GL
