#include "app/app.hpp"
#include <sstream>

namespace mp {
namespace {
void SDLCALL picked(void* key, const char* const* files, int) {
    if (files && files[0]) {
        SDL_Event event{};
        event.type = SDL_EVENT_USER;
        event.user.code = int(intptr_t(key));
        event.user.data1 = SDL_strdup(files[0]);
        if (!SDL_PushEvent(&event)) {
            SDL_free(event.user.data1);
        }
    }
}
} // namespace

void App::open(bool folder) {
    static SDL_DialogFileFilter f[] = {{"Bedrock World", "mcworld;zip"}, {"All files", "*"}};
    if (folder) {
        SDL_ShowOpenFolderDialog(picked, nullptr, win, nullptr, false);
    } else {
        SDL_ShowOpenFileDialog(picked, nullptr, win, f, 2, nullptr, false);
    }
}

void App::action(std::string k) {
    dirty = true;
    auto previous = panel;
    if (panel == "search") {
        SDL_StopTextInput(win);
    }
    panel.clear();
    if (captionCommand(*this, k)) {
        return;
    }
    if (k == "rate") {
        k = "stats";
    }
    if (k == "terms" || k == "github" || k == "theme") {
        if (k != previous) {
            panel = k;
        }
        return;
    }
    if (k == "places" || k == "stats" || k == "file" || k == "layers" || k == "help" || k == "menu" ||
        k == "search" || k == "dimension") {
        if (k != previous) {
            panel = k;
            if (k == "search") {
                search.clear();
                SDL_StartTextInput(win);
            }
        }
        return;
    }
    if (k == "recent" || k == "recentPrev" || k == "recentNext") {
        if (k == "recentPrev" && recentPage >= 3) {
            recentPage -= 3;
        } else if (k == "recentNext" && recentPage + 3 < history.entries().size()) {
            recentPage += 3;
        }
        if (ready) {
            panel = "recent";
        }
        return;
    }
    if (k.starts_with("recent:")) {
        const auto& item = history.entries().at(std::stoul(k.substr(7)));
        std::error_code ec;
        if (!fs::exists(item.path, ec)) {
            message("找不到存档，请重新选择文件：" + utf(item.path));
            return;
        }
        auto input = opts.source;
        input.path = item.path;
        input.root = item.root;
        input.dim = item.dimension;
        load(input);
        return;
    }
    if (k == "rootPrev" || k == "rootNext") {
        if (k == "recent" || k == "recentPrev" || k == "recentNext") {
            if (k == "recentPrev" && recentPage >= 3) {
                recentPage -= 3;
            } else if (k == "recentNext" && recentPage + 3 < history.entries().size()) {
                recentPage += 3;
            }
            if (ready) {
                panel = "recent";
            }
            return;
        }
        if (k.starts_with("recent:")) {
            const auto& item = history.entries().at(std::stoul(k.substr(7)));
            std::error_code ec;
            if (!fs::exists(item.path, ec)) {
                message("找不到存档，请重新选择文件：" + utf(item.path));
                return;
            }
            auto input = opts.source;
            input.path = item.path;
            input.root = item.root;
            input.dim = item.dimension;
            load(input);
            return;
        }
        if (k == "rootPrev" && rootPage >= 6) {
            rootPage -= 6;
        }
        if (k == "rootNext" && rootPage + 6 < roots.size()) {
            rootPage += 6;
        }
        panel = "roots";
        return;
    }
    if (k.starts_with("root:")) {
        auto in = requested;
        auto key = roots.at(std::stoul(k.substr(5)));
        in.root = key.empty() ? "." : key;
        load(in);
        return;
    }
    if (k == "sampling") {
        cam.multisample = !cam.multisample;
        message(cam.multisample ? "已启用抗锯齿" : "单采样 · 原始分辨率");
        return;
    }
    if (k == "folder") {
        open(true);
    } else if (k == "archive") {
        open(false);
    } else if (k == "game") {
        SDL_ShowOpenFolderDialog(picked, reinterpret_cast<void*>(1), win, nullptr, false);
    } else if (k == "refresh" || k == "reload") {
        refresh(k == "reload" ? LoadMode::Reload : LoadMode::Refresh);
    } else if (k == "toggleStats") {
        opts.showStats = !opts.showStats;
    } else if (k == "shot") {
        screenshot = true;
    } else if (k == "clean") {
        clean = !clean;
    } else if (k == "dark") {
        updateTheme(*this, dark ? Theme::Light : Theme::Dark);
    } else if (k == "fit" && (ready || loading.total)) {
        cam.frame((ready ? manifest : loading).bounds);
        selected.reset();
    } else if (k == "iso" || k == "top" || k == "persp") {
        orbitAnchor.reset();
        cam.switchTo(k == "top"     ? Projection::Top
                     : k == "persp" ? Projection::Perspective
                                    : Projection::Spatial);
        selected.reset();
    } else if (k == "grid" || k == "water" || k == "all" || k == "slice" || k == "up" || k == "down") {
        if (k == "grid") {
            grid = !grid;
        } else if (k == "water") {
            water = !water;
        } else if (k == "all" || (k == "slice" && cut < 2048)) {
            cut = 2048;
        } else {
            if (cut == 2048) {
                cut = int(cam.position.y);
            }
            cut = std::clamp(cut + (k == "up" ? 1 : k == "down" ? -1 : 0), -2048, 2047);
        }
        if (previous == "layers") {
            panel = previous;
        } else if (k != "grid" && k != "water") {
            message(cut < 2048 ? "剖切高度  " + std::to_string(cut) : "显示全部高度", 1);
        }
    } else if (k == "plus" || k == "minus") {
        cam.scroll(k == "plus" ? 1. : -1., speed);
        selected.reset();
    } else if (k == "pick" || k == "move" || k == "measure") {
        tool = k;
        mark.reset();
        if (k != "move") {
            message(k == "pick" ? "单击一个方块查看坐标" : "依次单击起点与终点");
        }
    } else if (k == "copy") {
        SDL_SetClipboardText(coord().c_str());
        message("已复制坐标：" + coord());
    } else if (k == "focus" && selected) {
        cam.focus(*selected, cam.planar() ? std::min(72., cam.extent) : 6.);
    } else if (k == "jump") {
        for (auto& c : search) {
            if (c == ',') {
                c = ' ';
            }
        }
        std::istringstream ss(search);
        Point a;
        std::string rest;
        if (ss >> a.x >> a.y >> a.z && !(ss >> rest) &&
            glm::all(glm::lessThan(glm::abs(a), Point(33000000)))) {
            cam.focus(a, cam.planar() ? 65. : 10.);
            selected = a;
        } else {
            message("请输入三个坐标，例如  230 89 1204");
        }
    } else if (k == "save") {
        if (saved.size() >= 7) {
            saved.erase(saved.begin());
        }
        saved.push_back(cam);
        panel = "places";
    } else if (k.starts_with("go:")) {
        static_cast<ViewPose&>(cam) = saved.at(std::stoul(k.substr(3)));
        selected.reset();
    } else if (k == "cycle") {
        if (saved.empty()) {
            message("通过左上角菜单收藏当前视角");
        } else {
            action("go:" + std::to_string((site++) % saved.size()));
        }
    } else if (k.starts_with("dim:")) {
        auto in = active;
        in.dim = std::stoi(k.substr(4));
        load(in);
    } else if (k == "dismiss") {
        toast.clear();
    }
    pipe.aim(cam.position);
}

void App::beginSpatialDrag(glm::ivec2 pixel, bool pinPixel) {
    if (!pinPixel) {
        pixel = {cam.width / 2, cam.height / 2};
    }
    if (pinPixel || !cam.overview()) {
        // After swap the back buffer is undefined. Sample once per gesture,
        // even if the first motion arrived in the same event batch.
        gpu->draw(cam, cut, water, grid, pixel);
        const auto surface = gpu->pick(cam, (pixel.x + .5) / cam.width, (pixel.y + .5) / cam.height);
        if (surface) {
            cam.setWorkingPlane(*surface);
            if (pinPixel) {
                orbitAnchor = surface;
                return;
            }
        }
    }
    if (drag == 2) {
        // A miss retains the previous distance, never an old world-space hit.
        orbitAnchor = cam.centerAnchor();
    }
}

void App::event(SDL_Event& e) {
    if (e.type == SDL_EVENT_SYSTEM_THEME_CHANGED && theme == Theme::System) {
        updateTheme(*this, theme);
        return;
    }
    if (e.type == SDL_EVENT_WINDOW_MAXIMIZED || e.type == SDL_EVENT_WINDOW_RESTORED ||
        e.type == SDL_EVENT_WINDOW_ENTER_FULLSCREEN || e.type == SDL_EVENT_WINDOW_LEAVE_FULLSCREEN) {
        updateWindowCorners(win);
        dirty = true;
        return;
    }
    if (e.type == SDL_EVENT_QUIT || e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
        running = false;
        return;
    }
    if (e.type == SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED || e.type == SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED) {
        resize();
        return;
    }
    if (e.type == SDL_EVENT_WINDOW_EXPOSED) {
        dirty = true;
        return;
    }
    if (e.type == SDL_EVENT_WINDOW_MOUSE_LEAVE || e.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        captionHover.clear();
        ctx->ProcessMouseLeave();
        dirty = true;
    }
    if (e.type == SDL_EVENT_WINDOW_FOCUS_LOST) {
        dragging = false;
        orbitAnchor.reset();
        holdQ = false;
        return;
    }
    if (e.type == SDL_EVENT_DROP_FILE || e.type == SDL_EVENT_USER) {
        const char* str = e.type == SDL_EVENT_USER ? (const char*)e.user.data1 : e.drop.data;
        if (!str) {
            return;
        }
        auto path = pathFromUtf8(str);
        if (e.type == SDL_EVENT_USER) {
            SDL_free(e.user.data1);
        }
        if (e.type == SDL_EVENT_USER && e.user.code == 1) {
            auto input = active;
            opts.source.game = input.game = path;
            if (!input.path.empty()) {
                load(input);
            }
            return;
        }
        auto input = opts.source;
        input.path = path;
        input.root.clear();
        input.dim = INT_MIN;
        load(input);
        return;
    }
    if (e.type == SDL_EVENT_TEXT_INPUT && panel == "search") {
        if (search.size() < 66) {
            search += e.text.text;
        }
        dirty = true;
        return;
    }
    if (e.type == SDL_EVENT_KEY_UP && e.key.key == SDLK_Q) {
        holdQ = false;
        return;
    }
    if (e.type == SDL_EVENT_KEY_DOWN) {
        auto k = e.key.key;
        auto mod = e.key.mod;
        bool ctrl = mod & (SDL_KMOD_CTRL | SDL_KMOD_GUI);
        if (k == SDLK_ESCAPE) {
            if (clean) {
                action("clean");
            } else {
                action("dismiss");
            }
            return;
        }
        if (panel == "search") {
            dirty = true;
            if (k == SDLK_BACKSPACE && !search.empty()) {
                auto n = search.size() - 1;
                while (n && ((uint8_t)search[n] & 192) == 128) {
                    --n;
                }
                search.resize(n);
            }
            if (ctrl && k == SDLK_V) {
                auto p = SDL_GetClipboardText();
                if (p && strlen(p) < 90) {
                    search = p;
                }
                SDL_free(p);
            }
            if (k == SDLK_RETURN || k == SDLK_KP_ENTER) {
                action("jump");
            }
            return;
        }
        if (k == SDLK_Q) {
            holdQ = true;
            return;
        }
        if (ctrl) {
            if (k == SDLK_O) {
                open(false);
            }
            if (k == SDLK_R && ready) {
                refresh(LoadMode::Reload);
            }
            if (k == SDLK_K) {
                action("search");
            }
            if (k == SDLK_S) {
                action("shot");
            }
            return;
        }
        if (k == SDLK_LEFTBRACKET || k == SDLK_RIGHTBRACKET) {
            action(k == SDLK_LEFTBRACKET ? "down" : "up");
            return;
        }
        if (e.key.repeat) {
            return;
        }
        switch (k) {
        case SDLK_F6:
            action("sampling");
            break;
        case SDLK_F5:
            if ((mod & SDL_KMOD_SHIFT) && ready) {
                refresh(LoadMode::Reload);
            } else {
                action("refresh");
            }
            break;
        case SDLK_T:
            action(cam.top() ? (cam.returnMode == Projection::Perspective ? "persp" : "iso") : "top");
            break;
        case SDLK_P:
            action(cam.mode == Projection::Perspective ? "iso" : "persp");
            break;
        case SDLK_TAB:
            action("clean");
            break;
        case SDLK_HOME:
        case SDLK_F:
            action("fit");
            break;
        case SDLK_B:
            action("places");
            break;
        case SDLK_M:
            action("cycle");
            break;
        case SDLK_G:
            action("grid");
            break;
        case SDLK_V:
            action("water");
            break;
        case SDLK_I:
            action("pick");
            break;
        case SDLK_R:
            action("measure");
            break;
        case SDLK_H:
            action("move");
            break;
        case SDLK_L:
            action("layers");
            break;
        case SDLK_F1:
            action("help");
            break;
        case SDLK_F3:
            action("toggleStats");
            break;
        case SDLK_F2:
            action("shot");
            break;
        case SDLK_EQUALS:
        case SDLK_MINUS:
            speed = std::clamp(speed * (k == SDLK_EQUALS ? 1.5 : .666666), 1., 1024.);
            message("移动速度：" + std::to_string(int(speed)));
            break;
        }
        return;
    }
    int width, height;
    SDL_GetWindowSize(win, &width, &height);
    if (width <= 0 || height <= 0) {
        return;
    }
    double scale = double(cam.width) / width;
    if (e.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
        double x = e.button.x * scale, y = e.button.y * scale;
        if (dragging) {
            return;
        }
        const bool middle = e.button.button == SDL_BUTTON_MIDDLE;
        auto k = clean ? "" : hit(x / density, y / density);
        if (middle && (!k.empty() || !panel.empty())) {
            return;
        }
        if (!k.empty()) {
            if (k == "caption" && e.button.clicks == 2) {
                action("maximize");
            } else if (k != "pane") {
                action(k);
            }
            return;
        }
        if (!panel.empty()) {
            action("dismiss");
            return;
        }
        if (!ready && !loading.total) {
            return;
        }
        startX = x;
        startY = y;
        dragging = true;
        moved = false;
        dragButton = e.button.button;
        drag = (cam.top() || holdQ || dragButton != SDL_BUTTON_LEFT) ? 1 : 2;
        orbitAnchor.reset();
        if (cam.mode == Projection::Spatial && (middle || e.button.clicks < 2)) {
            const int column = std::clamp(int(e.button.x * cam.width / width), 0, cam.width - 1);
            const int row = std::clamp(int(e.button.y * cam.height / height), 0, cam.height - 1);
            const bool pinPixel = drag == 2 && (SDL_GetModState() & SDL_KMOD_ALT);
            beginSpatialDrag({column, row}, pinPixel);
        }
        if (!middle && e.button.clicks >= 2) {
            recenter = true;
            picking = glm::dvec2(x / cam.width, y / cam.height);
            dirty = true;
        }
    } else if (e.type == SDL_EVENT_MOUSE_MOTION) {
        double x = e.motion.x * scale, y = e.motion.y * scale;
        if (dragging) {
            double dx = e.motion.xrel * scale, dy = e.motion.yrel * scale;
            moved |= std::hypot(x - startX, y - startY) > 2;
            if (drag == 1) {
                cam.shift(dx, dy);
            } else if (orbitAnchor) {
                cam.orbit(*orbitAnchor, dx, dy);
            } else {
                cam.turn(dx, dy);
            }
            if (moved) {
                selected.reset();
            }
            pipe.aim(cam.position);
            dirty = true;
        } else if (!clean) {
            const auto hover = y / density < 44 ? hit(x / density, y / density) : std::string{};
            if (hover != captionHover) {
                captionHover = hover;
                dirty = true;
            }
            auto a = ctx->GetHoverElement();
            ctx->ProcessMouseMove(int(x), int(y), 0);
            if (a != ctx->GetHoverElement()) {
                dirty = true;
            }
        }
    } else if (e.type == SDL_EVENT_MOUSE_BUTTON_UP) {
        if (!dragging || dragButton != e.button.button) {
            return;
        }
        if (dragButton != SDL_BUTTON_MIDDLE && !moved) {
            picking = glm::dvec2(e.button.x / width, e.button.y / height);
            dirty = true;
        }
        dragging = false;
        orbitAnchor.reset();
    } else if (e.type == SDL_EVENT_MOUSE_WHEEL) {
        double d = e.wheel.y * (e.wheel.direction == SDL_MOUSEWHEEL_FLIPPED ? -1. : 1.);
        if (SDL_GetModState() & SDL_KMOD_SHIFT) {
            cam.shift(e.wheel.x * 18, d * 18);
        } else if (std::abs(e.wheel.x) > std::abs(d)) {
            cam.shift(e.wheel.x * 18, 0.);
        } else {
            cam.scroll(d, speed, e.wheel.mouse_x / width, e.wheel.mouse_y / height);
        }
        selected.reset();
        pipe.aim(cam.position);
        dirty = true;
    } else if (e.type == SDL_EVENT_FINGER_MOTION || e.type == SDL_EVENT_FINGER_DOWN ||
               e.type == SDL_EVENT_FINGER_UP || e.type == SDL_EVENT_FINGER_CANCELED) {
        static std::map<SDL_FingerID, glm::dvec2> fingers;
        auto id = e.tfinger.fingerID;
        if (e.type == SDL_EVENT_FINGER_UP || e.type == SDL_EVENT_FINGER_CANCELED) {
            fingers.erase(id);
            return;
        }
        glm::dvec2 a(e.tfinger.x * cam.width, e.tfinger.y * cam.height);
        if (fingers.size() == 2 && fingers.contains(id)) {
            auto b = fingers.begin()->first == id ? fingers.rbegin()->second : fingers.begin()->second;
            auto delta = (a - fingers[id]) * .5;
            cam.shift(delta.x, delta.y);
            auto from = glm::distance(fingers[id], b), to = glm::distance(a, b);
            if (from > 8 && to > 8) {
                cam.scroll(std::log(from / to) / std::log(.83), speed, (a.x + b.x) * .5 / cam.width,
                           (a.y + b.y) * .5 / cam.height);
            }
            selected.reset();
            pipe.aim(cam.position);
            dirty = true;
        }
        fingers[id] = a;
    }
}

void App::move(double dt) {
    travelling = false;
    if (panel == "search" || !(SDL_GetWindowFlags(win) & SDL_WINDOW_INPUT_FOCUS)) {
        return;
    }
    auto k = SDL_GetKeyboardState(nullptr);
    auto r = cam.right();
    Point flat(r.z, 0, -r.x);
    auto v = double(k[SDL_SCANCODE_D] - k[SDL_SCANCODE_A]) * r +
             double(k[SDL_SCANCODE_W] - k[SDL_SCANCODE_S]) * flat +
             Point(0, k[SDL_SCANCODE_SPACE] - k[SDL_SCANCODE_LSHIFT], 0);
    if (glm::length(v) > .001) {
        travelling = true;
        selected.reset();
        cam.position += glm::normalize(v) * speed * dt;
        cam.overviewDistance = 0;
        pipe.aim(cam.position);
        dirty = true;
    }
}
} // namespace mp
