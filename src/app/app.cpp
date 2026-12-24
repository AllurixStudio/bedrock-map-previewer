#include "resources.hpp"
#include "app/app.hpp"
#include "RmlUi_Include_GL3.h"
#include <iostream>
#include <fstream>

namespace mp {
App::App(SDL_Window* w, RenderInterface_GL3& render, Options o)
    : win(w)
    , opts(o)
    , history(o.exit ? Path{} : executableDirectory() / "recent-maps.json")
    , ui(render) {
    clean = o.clean;
    dark = o.dark;
    cut = o.cut;
    cam.multisample = o.multisample;
    if (o.flat) {
        cam.mode = Projection::Top;
    } else if (o.perspective) {
        cam.mode = Projection::Perspective;
    } else if (o.exit && !o.spatial) {
        cam.mode = Projection::Orthographic;
    }
    auto base = pathFromUtf8(SDL_GetBasePath());
    std::vector<Path> fonts = {base / "font.ttf",
                               "C:/Windows/Fonts/msyh.ttc",
                               "C:/Windows/Fonts/simhei.ttf",
                               "C:/Windows/Fonts/segoeui.ttf",
                               "/System/Library/Fonts/PingFang.ttc",
                               "/System/Library/Fonts/Hiragino Sans GB.ttc",
                               "/System/Library/Fonts/Helvetica.ttc",
                               "/usr/share/fonts/opentype/noto/NotoSansCJK-Regular.ttc",
                               "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"};
    for (auto& file : fonts) {
        if (fs::is_regular_file(file)) {
            std::ifstream input(file, std::ios::binary);
            font.assign(std::istreambuf_iterator<char>(input), {});
            if (Rml::LoadFontFace({font.data(), font.size()}, "viewer", Rml::Style::FontStyle::Normal,
                                  Rml::Style::FontWeight::Normal, true)) {
                break;
            }
            font.clear();
        }
    }
    ensure(!font.empty(), "Provide a font.ttf beside the executable");
    ctx = Rml::CreateContext("map", {o.width, o.height});
    ensure(ctx, "RmlUi context creation failed");
    css = embedded::css;
    ensure(css.size() > 40, "Missing viewer.rcss");
    gpu = std::make_unique<Graphics>();
    resize();
    setupChrome(*this);
    if (!o.source.path.empty()) {
        load(o.source);
    } else if (o.exit) {
        screenshot = true;
    }
}

App::~App() {
    releaseChrome(*this);
    if (ctx) {
        Rml::RemoveContext("map");
    }
}

void App::resize() {
    SDL_GetWindowSizeInPixels(win, &cam.width, &cam.height);
    cam.width = std::max(cam.width, 1);
    cam.height = std::max(cam.height, 1);
    density = std::max(1.f, SDL_GetWindowDisplayScale(win) * .86f);
    ctx->SetDimensions({cam.width, cam.height});
    ctx->SetDensityIndependentPixelRatio(density);
    ui.SetViewport(cam.width, cam.height);
    layout.clear();
    dirty = true;
}

void App::draw() {
    dirty = false;
    stats = gpu->draw(cam, cut, water, grid);
    if (picking) {
        auto p = gpu->pick(cam, picking->x, picking->y);
        picking.reset();
        if (p) {
            // Nudge selection inside the block; orbiting uses the exact surface instead.
            *p -= cam.back() * .001;
            selected = p;
            if (recenter) {
                if (cam.planar()) {
                    cam.focus(*p, std::min(cam.extent, 68.));
                } else {
                    const double distance = std::min(14., glm::length(cam.eye() - *p));
                    cam.position = *p + cam.back() * distance;
                    cam.setWorkingPlane(*p);
                }
                pipe.aim(cam.position);
                dirty = true;
            }
            if (tool == "measure") {
                if (mark) {
                    message("距离  " + std::to_string(int(std::round(glm::length(*p - *mark)))) + " 格");
                    mark.reset();
                } else {
                    mark = p;
                    message("选择终点");
                }
            } else if (tool == "pick") {
                panel = "point";
            }
        }
    }
    recenter = false;
    if (!clean) {
        renderUI();
        gpu->glass(cam.width, cam.height, density, panes, dark);
        ui.BeginFrame();
        ctx->Render();
        ui.EndFrame();
    }
    if (screenshot) {
        screenshot = false;
        auto out = opts.capture;
        if (out.empty()) {
            const auto* pictures = SDL_GetUserFolder(SDL_FOLDER_PICTURES);
            out = (pictures ? pathFromUtf8(pictures) : executableDirectory()) /
                  ("Map-" + std::to_string(std::time(nullptr)) + ".png");
        }
        try {
            if (!opts.exit) {
                auto initial = out;
                for (int i = 2; fs::exists(out); ++i) {
                    out = initial.parent_path() / initial.stem();
                    out += "-" + std::to_string(i) + ".png";
                }
            }
            ensure(!fs::exists(out), "Capture path already exists");
            gpu->capture(cam.width, cam.height, out);
            message("已保存：" + utf(out));
        } catch (const std::exception& ex) {
            if (opts.exit) {
                throw;
            }
            message(ex.what());
        }
        if (opts.exit) {
            Json j = {{"world", manifest.name},
                      {"subchunks", manifest.records},
                      {"total_pages", manifest.total},
                      {"uploads", pages},
                      {"mode", pipe.same        ? "unchanged"
                               : manifest.delta ? "delta"
                                                : "full"},
                      {"visible_pages", stats.visible},
                      {"lod_pages", stats.lod},
                      {"draw_instances", stats.faces},
                      {"gpu_instance_bytes", stats.bytes},
                      {"raw_instance_bytes", gpu->rawBytes()},
                      {"gpu_reserved_instance_bytes", gpu->reservedBytes()},
                      {"mapped_instance_bytes", gpu->spilledBytes()},
                      {"seconds", total},
                      {"first_batch_s", first},
                      {"scan_s", manifest.scan},
                      {"notes", notes},
                      {"renderer", (const char*)glGetString(GL_RENDERER)}};
            std::cout << j.dump() << std::endl;
            running = false;
        }
    }
    SDL_GL_SwapWindow(win);
    auto now = Clock::now();
    if (lastPresent.time_since_epoch().count() == 0 || now - lastPresent > std::chrono::milliseconds(400)) {
        frames = 0;
        lastTitle = now;
        fps = 0;
    } else {
        ++frames;
        auto elapsed = std::chrono::duration<double>(now - lastTitle).count();
        if (elapsed >= .5) {
            fps = frames / elapsed;
            frames = 0;
            lastTitle = now;
        }
    }
    lastPresent = now;
}

int App::run() {
    lastTitle = Clock::now();
    while (running) {

        SDL_Event e;
        if (SDL_WaitEventTimeout(&e, dirty || travelling ? 0 : busy ? 6 : toast.empty() ? 300 : 42)) {
            do {
                event(e);
            } while (SDL_PollEvent(&e));
        }
        if (!running) {
            break;
        }
        auto now = Clock::now();
        move(std::min(.04, std::chrono::duration<double>(now - lastFrame).count()));
        lastFrame = now;
        update();
        if (!running) {
            break;
        }
        if (opts.bench && ready && !busy) {
            benchmark();
            return 0;
        }
        if (dirty && (!opts.exit || !busy)) {
            draw();
        }
        if (fps > 0 && !busy && !travelling && now - lastPresent > std::chrono::milliseconds(450)) {
            fps = 0;
            dirty = true;
        }
    }
    rememberView();
    return failed ? 2 : 0;
}
} // namespace mp

namespace mp {
void App::message(std::string t, int seconds) {
    toast = std::move(t);
    toastEnd = Clock::now() + std::chrono::seconds(seconds);
    dirty = true;
}
} // namespace mp
