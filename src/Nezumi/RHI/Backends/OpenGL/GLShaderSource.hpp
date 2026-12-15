// =============================================================================
// GLShaderSource.hpp
//
// Source rewriting for WebGL2. The shaders in assets/shaders are written for
// GLSL 3.30 core; WebGL2 only compiles GLSL ES 3.00. The two are close enough
// that the files stay as they are and GLDevice rewrites the version header
// when it creates the shader on the web.
//
// Header-only and free of GL calls, so tools can run it without a context.
// =============================================================================

#pragma once
#include <string>
#include <string_view>

namespace Nezumi::RHI::GL {

// Precision for everything, on one line. ES has no default float precision in
// fragment shaders and no default precision for array, 3D, or integer
// samplers in any stage; highp is available in both stages in WebGL2.
inline constexpr std::string_view GLSL_ES_PRECISION =
    "precision highp float; precision highp int; "
    "precision highp sampler2D; precision highp sampler3D; precision highp samplerCube; "
    "precision highp sampler2DArray; precision highp sampler2DShadow; "
    "precision highp isampler2D; precision highp isampler3D; precision highp isamplerCube; "
    "precision highp isampler2DArray; "
    "precision highp usampler2D; precision highp usampler3D; precision highp usamplerCube; "
    "precision highp usampler2DArray;\n";

// Rewrites a "#version 330 core" shader for ES 3.00.
//
// ES requires #version on the very first line, with nothing (not even a
// comment) before it, whereas the engine's shaders open with a comment
// banner. So the original directive is blanked in place and the ES one and
// the precision statements go in front, which shifts the line numbers in
// compiler messages by two. Source with no 330 version line is returned
// unchanged (it may already be ES).
inline std::string to_glsl_es300(std::string_view source) {
    constexpr std::string_view marker = "#version 330";

    // The directive sits at the start of a line, after any comment banner.
    std::size_t pos = 0;
    while ((pos = source.find(marker, pos)) != std::string_view::npos) {
        if (pos == 0 || source[pos - 1] == '\n') break;
        pos += marker.size();
    }
    if (pos == std::string_view::npos) return std::string(source);

    std::size_t end = source.find('\n', pos);
    if (end == std::string_view::npos) end = source.size();

    std::string out;
    out.reserve(source.size() + GLSL_ES_PRECISION.size() + 16);
    out.append("#version 300 es\n");
    out.append(GLSL_ES_PRECISION);
    out.append(source.substr(0, pos));
    out.append(source.substr(end));   // keeps the directive's newline: a blank line
    return out;
}

} // namespace Nezumi::RHI::GL
