#include "platform/platform.hpp"
#include "app/app.hpp"
#include "RmlUi_Include_GL3.h"

namespace mp {
int withWindow(const Options& opt, bool hidden, WindowTask task) {
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
    SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24);
    SDL_GL_SetAttribute(SDL_GL_STENCIL_SIZE, 8);
    SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1);
#ifdef __APPLE__
    SDL_GL_SetAttribute(SDL_GL_CONTEXT_FLAGS, SDL_GL_CONTEXT_FORWARD_COMPATIBLE_FLAG);
#endif
    SDL_Window* win =
        SDL_CreateWindow("Map Previewer", opt.width, opt.height,
                         SDL_WINDOW_OPENGL | SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY |
                             (hidden ? SDL_WINDOW_HIDDEN : 0));
    ensure(win, SDL_GetError());
    std::unique_ptr<SDL_Window, decltype(&SDL_DestroyWindow)> window(win, SDL_DestroyWindow);
    SDL_SetWindowMinimumSize(win, 740, 490);
    SDL_GLContext gl = nullptr;
#ifndef __APPLE__
    if (!SDL_getenv("MP_NO_COMPUTE")) {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        gl = SDL_GL_CreateContext(win);
    }
#endif
    if (!gl) {
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
        SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 3);
        gl = SDL_GL_CreateContext(win);
    }
    ensure(gl, SDL_GetError());
    std::unique_ptr<SDL_GLContextState, decltype(&SDL_GL_DestroyContext)> context(gl,
                                                                                  SDL_GL_DestroyContext);
    SDL_GL_SetSwapInterval(hidden ? 0 : 1);
    ensure(RmlGL3::Initialize(), "OpenGL 3.3 required");

    struct ShutdownGL {
        ~ShutdownGL() {
            RmlGL3::Shutdown();
        }
    } shutdownGL;

    SystemInterface_SDL system;
    system.SetWindow(win);
    Overlay renderer;
    Rml::SetSystemInterface(&system);
    Rml::SetRenderInterface(&renderer);
    ensure(Rml::Initialise(), "RmlUi initialization failed");

    struct ShutdownRml {
        ~ShutdownRml() {
            Rml::Shutdown();
        }
    } shutdown;

    App app(win, renderer, opt);
    return task(app);
}
} // namespace mp
