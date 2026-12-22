// =============================================================================
// Window.cpp
// =============================================================================

#include "Nezumi/Core/Events/OnWindowResized.hpp"
#include "Nezumi/Core/Window.hpp"
#include <stdexcept>
#include <string>

namespace Nezumi {

// -----------------------------------------------------------------------------
// Window
// -----------------------------------------------------------------------------

Window::Window(
    EventBus& events,
    const WindowPrepareFunc& prepare,
    const WindowConfig& config)
        : events_(events)
{
    try {
        init_sdl_(prepare, config);
        init_events_();
    }
    catch (const std::exception& e) {
        throw std::runtime_error(
            std::string("Window construction failed: ") + e.what());
    }
}

Window::~Window() {
    for (SDL_Cursor*& cursor : cursors_) {
        if (cursor) SDL_DestroyCursor(cursor);
        cursor = nullptr;
    }

    if (window_) {
        SDL_DestroyWindow(window_);
        window_ = nullptr;
    }

    if (on_window_resize_)
        events_.unsubscribe(on_window_resize_);

    SDL_Quit();
}

void Window::resize(int w, int h) {
    width_  = w;
    height_ = h;
}

// -----------------------------------------------------------------------------
// HiDPI
// -----------------------------------------------------------------------------

float Window::get_pixel_density() const {
    const float d = window_ ? SDL_GetWindowPixelDensity(window_) : 0.0f;
    return d > 0.0f ? d : 1.0f;
}

float Window::get_display_scale() const {
    // Without SDL_WINDOW_HIGH_PIXEL_DENSITY the desktop already stretches
    // the window by this much, so scaling content too would apply it twice
    if (!high_pixel_density_ || !window_) return 1.0f;
    const float s = SDL_GetWindowDisplayScale(window_);
    return s > 0.0f ? s : 1.0f;
}

// -----------------------------------------------------------------------------
// Cursor
// -----------------------------------------------------------------------------

static SDL_SystemCursor to_sdl_cursor(CursorStyle style) {
    switch (style) {
        case CursorStyle::Arrow:      return SDL_SYSTEM_CURSOR_DEFAULT;
        case CursorStyle::Text:       return SDL_SYSTEM_CURSOR_TEXT;
        case CursorStyle::Hand:       return SDL_SYSTEM_CURSOR_POINTER;
        case CursorStyle::Move:       return SDL_SYSTEM_CURSOR_MOVE;
        case CursorStyle::ResizeEW:   return SDL_SYSTEM_CURSOR_EW_RESIZE;
        case CursorStyle::ResizeNS:   return SDL_SYSTEM_CURSOR_NS_RESIZE;
        case CursorStyle::ResizeNWSE: return SDL_SYSTEM_CURSOR_NWSE_RESIZE;
        case CursorStyle::ResizeNESW: return SDL_SYSTEM_CURSOR_NESW_RESIZE;
        case CursorStyle::Crosshair:  return SDL_SYSTEM_CURSOR_CROSSHAIR;
        case CursorStyle::NotAllowed: return SDL_SYSTEM_CURSOR_NOT_ALLOWED;
        case CursorStyle::Wait:       return SDL_SYSTEM_CURSOR_WAIT;
        case CursorStyle::Count:      break;
    }
    return SDL_SYSTEM_CURSOR_DEFAULT;
}

void Window::set_cursor(CursorStyle style) {
    if (style == cursor_ || style >= CursorStyle::Count) return;

    SDL_Cursor*& cursor = cursors_[static_cast<std::size_t>(style)];
    if (!cursor) cursor = SDL_CreateSystemCursor(to_sdl_cursor(style));

    // A platform without this cursor keeps the current one
    if (cursor && SDL_SetCursor(cursor)) cursor_ = style;
}

// -----------------------------------------------------------------------------
// Text Input
// -----------------------------------------------------------------------------

void Window::set_text_input(bool on) {
    if (on == text_input_ || !window_) return;

    if (on) SDL_StartTextInput(window_);
    else    SDL_StopTextInput (window_);
    text_input_ = on;
}

// -----------------------------------------------------------------------------
// Helpers
// -----------------------------------------------------------------------------

void Window::init_sdl_(
    const WindowPrepareFunc& prepare,
    const WindowConfig& config
) {
    SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
    SDL_SetHint(SDL_HINT_MOUSE_AUTO_CAPTURE,       "0");

#ifdef __EMSCRIPTEN__
    // The page's <canvas id="canvas"> is the window. Size it with CSS (the
    // shell fills the browser window) and SDL follows it, sending
    // SDL_EVENT_WINDOW_RESIZED. SDL_WINDOW_FILL_DOCUMENT is avoided on purpose:
    // it hides every other element of the page (loading bar, error overlay).
    // Keys are bound to the browser window, the SDL default.
    SDL_SetHint(SDL_HINT_EMSCRIPTEN_CANVAS_SELECTOR, "#canvas");

    // SDL's asyncify path (emscripten_sleep in SDL_Delay and message boxes)
    // is not linked in; make sure it is never taken
    SDL_SetHint(SDL_HINT_EMSCRIPTEN_ASYNCIFY, "0");
#endif

    if (!SDL_Init(SDL_INIT_VIDEO)) {
        throw std::runtime_error(
            std::string("SDL_Init failed: ") + SDL_GetError());
    }

    // Graphics backends need to configure SDL after SDL_Init but before the
    // window exists (e.g. OpenGL context attributes), and return the window
    // flags they require.
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE;
    if (config.high_pixel_density) flags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;
    if (prepare) flags |= static_cast<SDL_WindowFlags>(prepare());

    window_ = SDL_CreateWindow(
        config.title,
        config.width,
        config.height,
        flags
    );

    if (!window_) {
        throw std::runtime_error(
            std::string("SDL_CreateWindow failed: ") + SDL_GetError());
    }

    if (config.min_width > 0 || config.min_height > 0) {
        // if (!SDL_SetWindowMinimumSize(Window_, config.min_width, config.min_height))
        //     logger_->warn("SDL_SetWindowMinimumSize failed: {}", SDL_GetError());
    }

    if (config.mouse_grab) {
        SDL_SetWindowMouseGrab(window_, true);
        SDL_WarpMouseInWindow(window_,
            config.width  * 0.5f,
            config.height * 0.5f);
    }

    width_  = config.width;
    height_ = config.height;

#ifdef __EMSCRIPTEN__
    // A CSS-sized canvas overrides the requested size. Take the size SDL
    // settled on, and apply it once so the canvas drawing buffer matches it
    // (times the device pixel ratio) before the first frame; later changes
    // arrive as resize events.
    {
        int w = 0, h = 0;
        if (SDL_GetWindowSize(window_, &w, &h) && w > 0 && h > 0) {
            SDL_SetWindowSize(window_, w, h);
            width_  = w;
            height_ = h;
        }
    }
#endif

    high_pixel_density_ = config.high_pixel_density;
}

void Window::init_events_() {
    on_window_resize_ = events_.subscribe<OnWindowResized>(
        [this](const OnWindowResized& e) {
            this->resize(e.width, e.height);
        });
}

} // namespace Nezumi
