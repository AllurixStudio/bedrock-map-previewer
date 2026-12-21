#include "platform/chrome.hpp"
#include "app/app.hpp"
#include "resources.hpp"
#include <nanosvg.h>
#include <nanosvgrast.h>
#include <cmath>
#ifdef _WIN32
#include <windows.h>
#include <dwmapi.h>
#endif

namespace mp {
namespace {
SDL_HitTestResult SDLCALL hitTest(SDL_Window* window, const SDL_Point* point, void* object) {
    auto& app = *static_cast<App*>(object);
    int w, h;
    SDL_GetWindowSize(window, &w, &h);
    if (w < 1 || h < 1) {
        return SDL_HITTEST_NORMAL;
    }
    const float units = app.density * w / app.cam.width;
    const float x = point->x / units;
    const float y = point->y / units;
    const float right = (w - point->x) / units;
    const float bottom = (h - point->y) / units;
    if (!(SDL_GetWindowFlags(window) & SDL_WINDOW_MAXIMIZED)) {
        if (y < 5) {
            if (x < 9) {
                return SDL_HITTEST_RESIZE_TOPLEFT;
            }
            if (right < 9) {
                return SDL_HITTEST_RESIZE_TOPRIGHT;
            }
            return SDL_HITTEST_RESIZE_TOP;
        }
        if (bottom < 6) {
            if (x < 9) {
                return SDL_HITTEST_RESIZE_BOTTOMLEFT;
            }
            if (right < 9) {
                return SDL_HITTEST_RESIZE_BOTTOMRIGHT;
            }
            return SDL_HITTEST_RESIZE_BOTTOM;
        }
        if (x < 5) {
            return SDL_HITTEST_RESIZE_LEFT;
        }
        if (right < 5) {
            return SDL_HITTEST_RESIZE_RIGHT;
        }
    }
    const bool onStats = (app.ready || app.loading.total) && x >= 184 && x <= 270;
    if (!app.clean && !onStats && y < 44 && right > 264 && x > 8) {
        return SDL_HITTEST_DRAGGABLE;
    }
    return SDL_HITTEST_NORMAL;
}

void windowIcon(SDL_Window* window) {
    std::string text = embedded::icon;
    auto* image = nsvgParse(text.data(), "px", 96);
    if (!image) {
        return;
    }
    auto* raster = nsvgCreateRasterizer();
    auto* surface = SDL_CreateSurface(128, 128, SDL_PIXELFORMAT_RGBA32);
    if (raster && surface) {
        nsvgRasterize(raster, image, 0, 0, 128.f / image->width,
                      static_cast<unsigned char*>(surface->pixels), 128, 128, surface->pitch);
        SDL_SetWindowIcon(window, surface);
    }
    if (surface) {
        SDL_DestroySurface(surface);
    }
    if (raster) {
        nsvgDeleteRasterizer(raster);
    }
    nsvgDelete(image);
}
} // namespace

void updateTheme(App& app, Theme theme) {
    app.theme = theme;
    app.dark =
        theme == Theme::Dark || (theme == Theme::System && SDL_GetSystemTheme() == SDL_SYSTEM_THEME_DARK);
    app.dirty = true;
}

void updateWindowCorners(SDL_Window* window) {
#ifdef _WIN32
    const auto flags = SDL_GetWindowFlags(window);
    if (!(flags & SDL_WINDOW_BORDERLESS)) {
        return;
    }
    const auto properties = SDL_GetWindowProperties(window);
    auto hwnd =
        static_cast<HWND>(SDL_GetPointerProperty(properties, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr));
    if (!hwnd) {
        return;
    }

    // SDL replaces the native frame and resets the preference when leaving fullscreen.
    const bool fillsScreen = flags & (SDL_WINDOW_MAXIMIZED | SDL_WINDOW_FULLSCREEN);
    const DWM_WINDOW_CORNER_PREFERENCE corners = fillsScreen ? DWMWCP_DONOTROUND : DWMWCP_ROUND;
    DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
#else
    (void)window;
#endif
}

void setupChrome(App& app) {
    windowIcon(app.win);
    updateTheme(app, app.opts.dark ? Theme::Dark : Theme::System);
#ifdef _WIN32
    if (SDL_SetWindowHitTest(app.win, hitTest, &app)) {
        SDL_SetWindowBordered(app.win, false);
        updateWindowCorners(app.win);
    }
#endif
}

void releaseChrome(App& app) {
#ifdef _WIN32
    SDL_SetWindowHitTest(app.win, nullptr, nullptr);
#endif
}

bool captionCommand(App& app, const std::string& key) {
    if (key == "minimize") {
        SDL_MinimizeWindow(app.win);
    } else if (key == "maximize") {
        if (SDL_GetWindowFlags(app.win) & SDL_WINDOW_MAXIMIZED) {
            SDL_RestoreWindow(app.win);
        } else {
            SDL_MaximizeWindow(app.win);
        }
    } else if (key == "close") {
        app.running = false;
    } else if (key == "theme-system") {
        updateTheme(app, Theme::System);
    } else if (key == "theme-light") {
        updateTheme(app, Theme::Light);
    } else if (key == "theme-dark") {
        updateTheme(app, Theme::Dark);
    } else if (key == "project-link") {
        const char* url = SDL_getenv("MAP_PREVIEWER_REPOSITORY");
        if (url && std::string_view(url).starts_with("https://github.com/")) {
            SDL_OpenURL(url);
        } else {
            SDL_OpenURL("https://github.com/AllurixStudio/bedrock-map-previewer");
        }
    } else if (key == "rml-link") {
        SDL_OpenURL("https://github.com/mikke89/RmlUi");
    } else if (key == "sdl-link") {
        SDL_OpenURL("https://github.com/libsdl-org/SDL");
    } else if (key == "db-link") {
        SDL_OpenURL("https://github.com/Amulet-Team/leveldb");
    } else {
        return false;
    }
    return true;
}
} // namespace mp
