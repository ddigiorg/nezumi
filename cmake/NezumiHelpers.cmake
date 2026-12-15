# ==============================================================================
# cmake/NezumiHelpers.cmake
#
# Helper functions for Nezumi's examples, tests, and for games using Nezumi.
# ==============================================================================

# Only process this file once, even if several CMakeLists.txt include it.
include_guard(GLOBAL)

# ------------------------------------------------------------------------------
# nezumi_copy_assets(<target> [ENGINE] [DIRS <dir>...])
#
# Copies asset folders into an `assets/` folder next to the built executable.
# The copy runs as a post-build step, i.e. whenever <target> is rebuilt.
#
#   ENGINE  Also copy Nezumi's own runtime files: the engine's assets/ folder
#           (shaders, graphics, ...) plus the third-party fonts from
#           thirdparty/fonts/, which end up in assets/fonts/. Use this in a
#           game when the engine loads files at runtime. Engine files are
#           copied first so a game can override any of them.
#   DIRS    Folders to copy. Defaults to the calling project's assets/ folder,
#           which is skipped silently when it does not exist.
#
# Resulting layout next to the executable:
#
#   assets/
#     shaders/   <- from Nezumi's assets/shaders/
#     graphics/  <- from Nezumi's assets/graphics/
#     fonts/     <- from Nezumi's thirdparty/fonts/ (fonts + their licenses)
#     ...        <- the game's own assets, copied last
#
# Examples:
#
#   nezumi_copy_assets(00-hello-world)                 # engine example
#   nezumi_copy_assets(my_game ENGINE)                 # game + engine assets
#   nezumi_copy_assets(my_game DIRS "${CMAKE_SOURCE_DIR}/data")
# ------------------------------------------------------------------------------

function(nezumi_copy_assets TARGET)
    # --------------------------------------------------------------------------
    # 1. Parse the optional arguments.
    #
    # cmake_parse_arguments(<prefix> <flags> <one-value keywords>
    #                       <multi-value keywords> <args to parse>)
    #
    # With prefix "ARG", this creates:
    #   ARG_ENGINE  TRUE if the caller wrote ENGINE, otherwise FALSE
    #   ARG_DIRS    the list of folders written after DIRS (empty if none)
    #
    # ARGN holds every argument after TARGET.
    # --------------------------------------------------------------------------
    cmake_parse_arguments(ARG "ENGINE" "" "DIRS" ${ARGN})

    # --------------------------------------------------------------------------
    # 2. Work out where the Nezumi source tree is.
    #
    # CMAKE_CURRENT_FUNCTION_LIST_DIR is the folder containing *this* file
    # (Nezumi's cmake/ folder), no matter which project calls the function.
    # Its parent is the Nezumi root. This keeps working when Nezumi lives
    # somewhere else, e.g. fetched with FetchContent into a game's build tree.
    # --------------------------------------------------------------------------
    cmake_path(GET CMAKE_CURRENT_FUNCTION_LIST_DIR PARENT_PATH engine_root)

    set(engine_assets "${engine_root}/assets")            # shaders, graphics, ...
    set(engine_fonts  "${engine_root}/thirdparty/fonts")  # external fonts + licenses

    # --------------------------------------------------------------------------
    # 3. Build the list of source folders to copy, in copy order.
    #
    # Order matters: later copies overwrite earlier ones, so the engine's
    # folder goes first and the game's folders can override engine files.
    # --------------------------------------------------------------------------
    set(asset_dirs "")

    # Engine assets first, if the caller asked for them.
    if(ARG_ENGINE)
        list(APPEND asset_dirs "${engine_assets}")
    endif()

    # Then either the folders the caller listed, or by default the calling
    # project's own assets/ folder (only if it exists).
    #
    # PROJECT_SOURCE_DIR is the root of the most recent project() call. For
    # Nezumi's own examples that is the Nezumi root, so this line is how the
    # examples pick up the engine assets even without the ENGINE flag.
    if(ARG_DIRS)
        list(APPEND asset_dirs ${ARG_DIRS})
    elseif(EXISTS "${PROJECT_SOURCE_DIR}/assets")
        list(APPEND asset_dirs "${PROJECT_SOURCE_DIR}/assets")
    endif()

    # If a folder ended up in the list twice (e.g. an engine example passed
    # ENGINE), only copy it once. The first occurrence is kept.
    list(REMOVE_DUPLICATES asset_dirs)

    # --------------------------------------------------------------------------
    # 4. Destination folder.
    #
    # $<TARGET_FILE_DIR:...> is a generator expression: CMake replaces it at
    # build time with the folder the executable is written to. This handles
    # multi-config generators (Visual Studio, Ninja Multi-Config) where the
    # folder differs per configuration, e.g. build/Debug vs build/Release.
    # --------------------------------------------------------------------------
    set(out_dir "$<TARGET_FILE_DIR:${TARGET}>/assets")

    # --------------------------------------------------------------------------
    # 5. Add one post-build copy step per source folder.
    #
    # add_custom_command(TARGET ... POST_BUILD) runs the command after the
    # target is linked. Commands run in the order they are added here, which
    # preserves the override order from step 3.
    #
    # `cmake -E copy_directory <src> <dst>` copies the *contents* of <src>
    # into <dst>, creating <dst> if needed and overwriting existing files.
    # --------------------------------------------------------------------------
    foreach(dir IN LISTS asset_dirs)
        # Fail at configure time with a clear message instead of at build time
        # with a confusing copy error.
        if(NOT IS_DIRECTORY "${dir}")
            message(FATAL_ERROR "nezumi_copy_assets(${TARGET}): not a directory: ${dir}")
        endif()

        add_custom_command(
            TARGET ${TARGET} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory "${dir}" "${out_dir}"
            COMMENT "Copying ${dir} to ${TARGET}"
            VERBATIM  # pass arguments to the shell exactly as written
        )

        # The engine also loads fonts from assets/fonts/ at runtime, but in
        # the source tree they live in thirdparty/fonts/ because they come
        # from an outside source. So whenever the engine's assets/ folder is
        # copied (via ENGINE or via an engine example's default), copy the
        # fonts right after it, into assets/fonts/.
        #
        # cmake_path(COMPARE) compares paths rather than raw strings, so
        # trivial differences like trailing slashes don't break the match.
        cmake_path(COMPARE "${dir}" EQUAL "${engine_assets}" is_engine_assets)

        if(is_engine_assets)
            add_custom_command(
                TARGET ${TARGET} POST_BUILD
                COMMAND ${CMAKE_COMMAND} -E copy_directory "${engine_fonts}" "${out_dir}/fonts"
                COMMENT "Copying ${engine_fonts} to ${TARGET}"
                VERBATIM
            )
        endif()
    endforeach()
endfunction()

# ------------------------------------------------------------------------------
# nezumi_add_web_export(<target> [ENGINE] [DIRS <dir>...] [TITLE <title>]
#                       [SHELL <file>])
#
# Godot-style web export for an executable target. The one call a game makes
# to be playable in a browser; use it instead of nezumi_copy_assets.
#
# On Emscripten it turns <target> into a static web export in the build
# directory:
#
#   <target>.html  <- page from Nezumi's shell (canvas, loading bar, errors)
#   <target>.js    <- Emscripten loader
#   <target>.wasm  <- engine + game
#   <target>.data  <- asset pack, mounted at /assets in the virtual file system
#   nezumi-logo.png <- logo shown by the loading screen
#
# On every other platform it forwards to nezumi_copy_assets (same arguments),
# so a game can call it unconditionally.
#
#   ENGINE  Also pack Nezumi's engine assets and thirdparty/fonts (as
#           assets/fonts), exactly like nezumi_copy_assets.
#   DIRS    Asset folders; later folders override earlier ones. Defaults to
#           the calling project's assets/ folder.
#   TITLE   Text shown on the loading screen and as the page title.
#           Defaults to the target name.
#   SHELL   Replacement HTML shell file. It must contain {{{ SCRIPT }}}.
#           Defaults to platform/web/shell.html. @NEZUMI_TITLE@ is replaced.
#
# Assets are merged (engine first, game last) into a staging folder inside the
# build tree and packed with --preload-file <stage>@/assets, because the file
# packager's behaviour for duplicate paths across several --preload-file
# arguments is not an override. Staging is stamp based: <target> only relinks
# when an asset or the shell actually changed.
#
# Example:
#
#   add_executable(my_game main.cpp)
#   target_link_libraries(my_game PRIVATE Nezumi::Engine)
#   nezumi_add_web_export(my_game ENGINE TITLE "My Game")
# ------------------------------------------------------------------------------

function(nezumi_add_web_export TARGET)
    cmake_parse_arguments(ARG "ENGINE" "TITLE;SHELL" "DIRS" ${ARGN})

    if(NOT EMSCRIPTEN)
        set(copy_args "")
        if(ARG_ENGINE)
            list(APPEND copy_args ENGINE)
        endif()
        if(ARG_DIRS)
            list(APPEND copy_args DIRS ${ARG_DIRS})
        endif()
        nezumi_copy_assets(${TARGET} ${copy_args})
        return()
    endif()

    cmake_path(GET CMAKE_CURRENT_FUNCTION_LIST_DIR PARENT_PATH engine_root)
    set(engine_assets "${engine_root}/assets")
    set(engine_fonts  "${engine_root}/thirdparty/fonts")
    set(engine_logo   "${engine_assets}/graphics/nezumi-logo.png")

    if(NOT ARG_TITLE)
        set(ARG_TITLE "${TARGET}")
    endif()
    if(NOT ARG_SHELL)
        set(ARG_SHELL "${engine_root}/platform/web/shell.html")
    endif()

    # Same folder selection and override order as nezumi_copy_assets.
    set(asset_dirs "")
    if(ARG_ENGINE)
        list(APPEND asset_dirs "${engine_assets}")
    endif()
    if(ARG_DIRS)
        list(APPEND asset_dirs ${ARG_DIRS})
    elseif(EXISTS "${PROJECT_SOURCE_DIR}/assets")
        list(APPEND asset_dirs "${PROJECT_SOURCE_DIR}/assets")
    endif()
    list(REMOVE_DUPLICATES asset_dirs)

    # --------------------------------------------------------------------------
    # Stage the merged asset tree: <build>/web/<target>/stage/assets
    # --------------------------------------------------------------------------
    set(web_dir   "${CMAKE_BINARY_DIR}/web/${TARGET}")
    set(stage_dir "${web_dir}/stage/assets")
    set(stamp     "${web_dir}/stage.stamp")

    set(copy_commands COMMAND ${CMAKE_COMMAND} -E rm -rf "${stage_dir}"
                      COMMAND ${CMAKE_COMMAND} -E make_directory "${stage_dir}")
    set(asset_files "")
    foreach(dir IN LISTS asset_dirs)
        if(NOT IS_DIRECTORY "${dir}")
            message(FATAL_ERROR "nezumi_add_web_export(${TARGET}): not a directory: ${dir}")
        endif()
        list(APPEND copy_commands
            COMMAND ${CMAKE_COMMAND} -E copy_directory "${dir}" "${stage_dir}")
        # CONFIGURE_DEPENDS re-globs at build time, so added files re-pack.
        file(GLOB_RECURSE found CONFIGURE_DEPENDS "${dir}/*")
        list(APPEND asset_files ${found})

        cmake_path(COMPARE "${dir}" EQUAL "${engine_assets}" is_engine_assets)
        if(is_engine_assets)
            list(APPEND copy_commands
                COMMAND ${CMAKE_COMMAND} -E copy_directory "${engine_fonts}" "${stage_dir}/fonts")
            file(GLOB_RECURSE found CONFIGURE_DEPENDS "${engine_fonts}/*")
            list(APPEND asset_files ${found})
        endif()
    endforeach()

    add_custom_command(
        OUTPUT "${stamp}"
        ${copy_commands}
        COMMAND ${CMAKE_COMMAND} -E touch "${stamp}"
        DEPENDS ${asset_files}
        COMMENT "Staging web assets for ${TARGET}"
        VERBATIM
    )
    add_custom_target(${TARGET}_web_assets DEPENDS "${stamp}")
    add_dependencies(${TARGET} ${TARGET}_web_assets)

    # --------------------------------------------------------------------------
    # Shell page: substitute the title (HTML-escaped) into a per-target copy.
    # --------------------------------------------------------------------------
    set(NEZUMI_TITLE "${ARG_TITLE}")
    string(REPLACE "&" "&amp;" NEZUMI_TITLE "${NEZUMI_TITLE}")
    string(REPLACE "<" "&lt;"  NEZUMI_TITLE "${NEZUMI_TITLE}")
    string(REPLACE ">" "&gt;"  NEZUMI_TITLE "${NEZUMI_TITLE}")
    set(shell_out "${web_dir}/shell.html")
    # configure_file re-runs CMake when the shell changes (and so relinks).
    configure_file("${ARG_SHELL}" "${shell_out}" @ONLY)

    # --------------------------------------------------------------------------
    # Link as <target>.html with the packed assets.
    # --------------------------------------------------------------------------
    set_target_properties(${TARGET} PROPERTIES
        SUFFIX ".html"
        LINK_DEPENDS "${stamp};${shell_out}"
    )
    target_link_options(${TARGET} PRIVATE
        "--shell-file=${shell_out}"
        "--preload-file=${web_dir}/stage/assets@/assets"
    )

    # The loading screen references the logo next to the html.
    add_custom_command(
        TARGET ${TARGET} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different "${engine_logo}" "$<TARGET_FILE_DIR:${TARGET}>/nezumi-logo.png"
        VERBATIM
    )
endfunction()
