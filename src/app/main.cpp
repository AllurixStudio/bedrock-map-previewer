#include "app/app.hpp"

#include <SDL3/SDL_main.h>
#include <iostream>
#include "platform/platform.hpp"

int main(int argc, char** argv) {
    using namespace mp;
    bool headless = false;
    try {
        for (int i = 1; i < argc; i++) {
            if (std::string_view(argv[i]) == "--capture" || std::string_view(argv[i]) == "--bench") {
                headless = true;
            }
        }
        SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
        ensure(SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS), SDL_GetError());
        auto opt = parse(argc, argv);
        headless = opt.exit;
        int code = withWindow(opt, headless, [](App& app) {
            return app.run();
        });
        SDL_Quit();
        return code;
    } catch (const std::exception& e) {
        std::cerr << e.what() << std::endl;
        if (!headless) {
            SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Map Previewer", e.what(), nullptr);
        }
        SDL_Quit();
        return 1;
    }
}
