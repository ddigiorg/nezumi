# Building for the web

Nezumi games can run in a browser. The web build uses Emscripten to produce a
static export like Godot's: an HTML page, a JavaScript loader, a WebAssembly
binary and a `.data` asset pack. Any static file host works (itch.io, GitHub
Pages, your own server); no special HTTP headers are needed.

## 1. Install the Emscripten SDK

```sh
git clone https://github.com/emscripten-core/emsdk.git
cd emsdk
./emsdk install 7.0.5      # or "latest"
./emsdk activate 7.0.5
source ./emsdk_env.sh       # in every new shell (sets $EMSDK and PATH)
```

CMake presets read the toolchain from `$EMSDK`, so it must be set. Ninja is
required (`apt install ninja-build`, `brew install ninja`, ...).

## 2. Build

```sh
cmake --preset web-release
cmake --build --preset web-release
```

or `tools/build-web.sh`. Use `web-debug` for assertions and no optimization.
Output goes to `.build/<preset>/examples/bin/`: for each example
`<name>.html`, `.js`, `.wasm`, `.data` and `nezumi-logo.png`.

## 3. Run locally

Browsers refuse to load `.wasm` from `file://`, so serve the folder:

```sh
python3 tools/serve-web.py .build/web-release/examples/bin
```

It prints one URL per page (default `http://127.0.0.1:8080/`). Caching is
disabled so rebuilds show up on reload.

To smoke-test every example in headless Chromium (page errors, console errors,
WebGL warnings, blank screenshots, stalled frames, resize and HiDPI), run
`node tools/test-web.mjs --dir .build/web-release/examples/bin` (needs the
`playwright` npm package; add `--hidpi`, `--shots <dir>`, or example names).

## 4. Export for itch.io

```sh
tools/build-web.sh --export 08-sprite-sheet     # one example
tools/build-web.sh --export all
```

This writes `.build/web-release/export/<name>.zip` with `index.html`, `.js`,
`.wasm`, `.data` and the logo at the zip root. On itch.io create a project of
kind "HTML", upload the zip, tick "This file will be played in the browser",
and set a viewport size (or enable fullscreen). The page fills its frame.

## Using it in your own game

Link `Nezumi::Engine` and replace `nezumi_copy_assets` with
`nezumi_add_web_export`. It behaves like `nezumi_copy_assets` on desktop and
produces the web export on Emscripten:

```cmake
add_executable(my_game main.cpp)
target_link_libraries(my_game PRIVATE Nezumi::Engine)
nezumi_add_web_export(my_game ENGINE TITLE "My Game")
# optional: DIRS <asset dirs...>  SHELL <your shell.html>
```

Assets are merged (engine assets, thirdparty fonts as `assets/fonts`, then your
own, later overriding earlier) and packed at `/assets` in the virtual file
system, so `BasePath::get("assets/...")` works unchanged. Configure your game
with the same presets, or point `CMAKE_TOOLCHAIN_FILE` at
`$EMSDK/upstream/emscripten/cmake/Modules/Platform/Emscripten.cmake`.

`platform/web/shell.html` is the page template: a full-window HiDPI canvas, a
loading bar fed by the download progress, an error overlay (crash, uncaught
exception, no WebGL2) and a "click to focus" prompt for keyboard input. Pass
`SHELL` to use your own; it must contain `{{{ SCRIPT }}}` and may use
`@NEZUMI_TITLE@`.

## What the build sets up

- Defines `NEZUMI_PLATFORM_WEB=1` and `NEZUMI_GL_ES=1` on all engine targets
  (via the `nezumi_web_options` interface target).
- `-fwasm-exceptions` for all code, dependencies included (the engine uses
  C++ exceptions). The link flags are `-sUSE_WEBGL2=1 -sMIN/MAX_WEBGL_VERSION=2
  -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=1MB -sEXIT_RUNTIME=0`; Debug adds
  `-sASSERTIONS=1`, Release `-O3`.
- SDL3 builds with its own Emscripten backend; no system OpenGL is linked.

## Limitations

- WebGL2 only (OpenGL ES 3.0 feature set); needs a browser with WebGL2.
- Single-threaded: no pthreads, so no SharedArrayBuffer and no cross-origin
  isolation headers are needed. Do not rely on `std::thread`.
- The main loop is driven by the browser (`requestAnimationFrame`), not a
  blocking loop; the browser, not the engine, paces frames.
- Call `Engine::run` directly from `main()`: it never returns on the web, and
  every C++ frame above it that has a destructor to run (an object in a
  caller of a helper function that calls `run`) would destroy that object
  before the first frame. The Engine and game living in the function that
  calls `run` (with or without try/catch) are safe, because `run` is nothrow.
- The page title becomes `EngineConfig::window.title` once the game starts.
- Files are read from the preloaded read-only `/assets` pack. Writes go to an
  in-memory file system and are lost on reload; there is no synchronous
  access to the user's disk.
- Audio, gamepads and fullscreen follow browser rules and need a user gesture.
- The whole asset pack is downloaded before the game starts, so keep it small.
- Tests are not built for the web (`NEZUMI_BUILD_TESTS=OFF` in the presets).
