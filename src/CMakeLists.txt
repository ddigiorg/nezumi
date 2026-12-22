# ==============================================================================
# src/CMakeLists.txt
#
# NOTE: Third-party targets come from cmake/NezumiDependencies.cmake.
# ==============================================================================

# ------------------------------------------------------------------------------
# Version header
#
# Generated into the build tree so the source tree stays clean.
# Included as <Nezumi/Version.hpp>.
# ------------------------------------------------------------------------------

set(NEZUMI_GENERATED_INCLUDE_DIR ${CMAKE_CURRENT_BINARY_DIR}/generated/include)

configure_file(
    Version.hpp.in
    ${NEZUMI_GENERATED_INCLUDE_DIR}/Nezumi/Version.hpp
    @ONLY
)

# ------------------------------------------------------------------------------
# Warnings (applied PRIVATE to each of our libraries)
#
# -Werror=switch: a switch over an enum that misses a case is an error.
# ------------------------------------------------------------------------------

set(NEZUMI_WARNINGS
    "$<$<CXX_COMPILER_ID:GNU,Clang,AppleClang>:-Wall;-Wextra;-Werror=switch>"
    "$<$<CXX_COMPILER_ID:MSVC>:/W4;/we4062>"
)

# ------------------------------------------------------------------------------
# Core
# ------------------------------------------------------------------------------

add_library(nezumi_core STATIC
    Nezumi/Core/Clock.cpp
    Nezumi/Core/EventPump.cpp
    Nezumi/Core/Window.cpp
)

target_compile_features(nezumi_core PUBLIC cxx_std_20)

target_include_directories(nezumi_core
    PUBLIC
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${NEZUMI_GENERATED_INCLUDE_DIR}
)

target_compile_options(nezumi_core PRIVATE ${NEZUMI_WARNINGS})

# PUBLIC: Core's own headers include SDL (Window.hpp, BasePath.hpp), so
# anything that includes them needs SDL's include path.
target_link_libraries(nezumi_core
    PUBLIC
        SDL3::SDL3
        nezumi_web_options   # defines/link flags on Emscripten, empty natively
)

# ------------------------------------------------------------------------------
# Logger
# ------------------------------------------------------------------------------

add_library(nezumi_logger STATIC
    Nezumi/Logger/Logger.cpp
)

target_compile_features(nezumi_logger PUBLIC cxx_std_20)
target_include_directories(nezumi_logger PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(nezumi_logger PRIVATE ${NEZUMI_WARNINGS})
target_link_libraries(nezumi_logger PUBLIC nezumi_web_options)

# ------------------------------------------------------------------------------
# Input
#
# InputMap: game-defined actions bound to keys and mouse buttons. Built on the
# raw input events that Core's EventPump dispatches.
# ------------------------------------------------------------------------------

add_library(nezumi_input STATIC
    Nezumi/Input/InputMap.cpp
    Nezumi/Input/KeyName.cpp
)

target_compile_features(nezumi_input PUBLIC cxx_std_20)
target_include_directories(nezumi_input PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(nezumi_input PRIVATE ${NEZUMI_WARNINGS})

target_link_libraries(nezumi_input
    PUBLIC
        nezumi_core
        glm::glm
)

# ------------------------------------------------------------------------------
# RHI
#
# nezumi_glad is linked PRIVATE by nezumi_rhi, so nothing that links the rhi
# (or the engine) can include glad/gl.h.
# ------------------------------------------------------------------------------

add_library(nezumi_rhi STATIC
    Nezumi/RHI/Backends/OpenGL/GLCommandEncoder.cpp
    Nezumi/RHI/Backends/OpenGL/GLContext.cpp
    Nezumi/RHI/Backends/OpenGL/GLDebug.cpp
    Nezumi/RHI/Backends/OpenGL/GLDevice.cpp
    Nezumi/RHI/Backends/OpenGL/GLEnumConvert.cpp
    Nezumi/RHI/Backends/OpenGL/GLFramebufferCache.cpp
    Nezumi/RHI/Backends/OpenGL/GLInfo.cpp
    Nezumi/RHI/Backends/OpenGL/GLStateCache.cpp
    Nezumi/RHI/Backends/OpenGL/GLWindow.cpp
    Nezumi/RHI/Device.cpp
    Nezumi/RHI/Window.cpp
)

target_compile_features(nezumi_rhi PUBLIC cxx_std_20)
target_include_directories(nezumi_rhi PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(nezumi_rhi PRIVATE ${NEZUMI_WARNINGS})

target_link_libraries(nezumi_rhi
    PUBLIC
        nezumi_core
        nezumi_logger
    PRIVATE
        SDL3::SDL3
)

# Desktop GL loads its functions through glad; WebGL2 uses <GLES3/gl3.h>.
if(NOT EMSCRIPTEN)
    target_link_libraries(nezumi_rhi PRIVATE nezumi_glad)
endif()

# ------------------------------------------------------------------------------
# Render
# ------------------------------------------------------------------------------

add_library(nezumi_render STATIC
    Nezumi/Render/2D/Sprite/SpritePacker.cpp
    Nezumi/Render/2D/Sprite/SpriteSheet.cpp
    Nezumi/Render/Core/Image/Image.cpp
    Nezumi/Render/Core/Image/Ktx2.cpp
    Nezumi/Render/2D/Batch/BatchBuilder.cpp
    Nezumi/Render/Core/View/ViewBindings.cpp
    Nezumi/Render/Core/Frame/StreamBuffer.cpp
    Nezumi/Render/2D/Kinds/ArrowKind.cpp
    Nezumi/Render/2D/Kinds/CircleKind.cpp
    Nezumi/Render/2D/Kinds/LineKind.cpp
    Nezumi/Render/2D/Kinds/PointLightKind.cpp
    Nezumi/Render/2D/Kinds/QuadKind.cpp
    Nezumi/Render/2D/Kinds/RectangleFilledKind.cpp
    Nezumi/Render/2D/Kinds/RectangleUnfilledKind.cpp
    Nezumi/Render/2D/Kinds/RectangleSDFKind.cpp
    Nezumi/Render/2D/Kinds/SpriteKind.cpp
    Nezumi/Render/2D/Kinds/TextGlyphSDFKind.cpp
    Nezumi/Render/2D/Kinds/UIQuadKind.cpp
    Nezumi/Render/Core/Material/MaterialTable.cpp
    Nezumi/Render/Core/Shader/ShaderLibrary.cpp
    Nezumi/Render/Core/Text/Font.cpp
    Nezumi/Render/2D/Camera/Camera2D.cpp
    Nezumi/Render/2D/Particles/ParticlePool.cpp
    Nezumi/Render/2D/Renderer2D.cpp
    Nezumi/Render/Core/Post/PostProcess.cpp
    Nezumi/Render/Core/RenderCore.cpp
)

target_compile_features(nezumi_render PUBLIC cxx_std_20)
target_include_directories(nezumi_render PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(nezumi_render PRIVATE ${NEZUMI_WARNINGS})

target_link_libraries(nezumi_render
    PUBLIC
        nezumi_core
        nezumi_logger
        nezumi_rhi
        glm::glm
    PRIVATE
        Freetype::Freetype
        nezumi_stb
        nezumi_bcdec
        nlohmann_json::nlohmann_json
)

# ------------------------------------------------------------------------------
# Control
#
# Gameplay-facing controllers that turn input into actions on other subsystems
# (e.g. CameraController drives a Render::Camera2D). Sits above Render and Input
# so neither of those has to know about the other.
# ------------------------------------------------------------------------------

add_library(nezumi_control STATIC
    Nezumi/Control/CameraController.cpp
)

target_compile_features(nezumi_control PUBLIC cxx_std_20)
target_include_directories(nezumi_control PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(nezumi_control PRIVATE ${NEZUMI_WARNINGS})

target_link_libraries(nezumi_control
    PUBLIC
        nezumi_core
        nezumi_input
        nezumi_render
        glm::glm
)

# ------------------------------------------------------------------------------
# UI
#
# Immediate-mode panels and widgets (menus, settings, debug tools). Draws
# through the renderer's UIQuad kind, reads raw input events, and claims the
# mouse and keyboard from the InputMap while it uses them.
# ------------------------------------------------------------------------------

add_library(nezumi_ui STATIC
    Nezumi/UI/Context.cpp
    Nezumi/UI/Widgets.cpp
)

target_compile_features(nezumi_ui PUBLIC cxx_std_20)
target_include_directories(nezumi_ui PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(nezumi_ui PRIVATE ${NEZUMI_WARNINGS})

target_link_libraries(nezumi_ui
    PUBLIC
        nezumi_core
        nezumi_input
        nezumi_render
        glm::glm
)

# ------------------------------------------------------------------------------
# Engine
# ------------------------------------------------------------------------------

add_library(nezumi_engine STATIC
    Nezumi/Engine.cpp
)

target_compile_features(nezumi_engine PUBLIC cxx_std_20)
target_include_directories(nezumi_engine PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_options(nezumi_engine PRIVATE ${NEZUMI_WARNINGS})

target_link_libraries(nezumi_engine
    PUBLIC
        nezumi_control
        nezumi_core
        nezumi_input
        nezumi_logger
        nezumi_rhi
        nezumi_render
        nezumi_ui
)

# The name games link against
add_library(Nezumi::Engine ALIAS nezumi_engine)
