// =============================================================================
// BasePath.hpp
// =============================================================================

#pragma once
#include <SDL3/SDL_filesystem.h>
#include <filesystem>
#include <string_view>

namespace Nezumi::BasePath {

// TODO: might not be appropriate to put in Core/ since it requires SDL

// Returns <executable directory>/<relative>. An absolute path is
// returned unchanged, so callers can still load from anywhere on disk.
inline std::filesystem::path get(std::string_view relative) {
    static const std::filesystem::path root = [] {
        // SDL3 owns this string; do not free it
        const char* base = SDL_GetBasePath();
    #ifdef __EMSCRIPTEN__
        // SDL reports "/" (the root of the virtual filesystem, where the
        // preloaded assets live); keep that if SDL ever returns nothing
        return std::filesystem::path(base ? base : "/");
    #else
        return std::filesystem::path(base ? base : "");
    #endif
    }();
    return root / relative;
}

} // namespace Nezumi::BasePath
