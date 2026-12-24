#pragma once
#include "streaming/pipeline.hpp"
#include "app/options.hpp"
#include "app/history.hpp"
#include "platform/chrome.hpp"
#include "render/gpu.hpp"
#include <RmlUi/Core.h>

#include <SDL3/SDL.h>
#include "RmlUi_Renderer_GL3.h"
#include "RmlUi_Platform_SDL.h"

namespace mp {
struct Overlay : RenderInterface_GL3 {
    Rml::TextureHandle LoadTexture(Rml::Vector2i&, const Rml::String&) override;
};

enum class LoadMode { Open, Refresh, Reload };

struct App {
    SDL_Window* win;
    Options opts;
    Theme theme = Theme::System;
    std::string captionHover;
    Clock::time_point lastPresent{};
    std::map<std::string, std::string> liveLabels;
    Camera cam;
    History history;
    size_t recentPage = 0;
    Pipeline pipe;
    std::unique_ptr<Graphics> gpu, staging;
    Rml::Context* ctx = nullptr;
    Rml::ElementDocument* doc = nullptr;
    RenderInterface_GL3& ui;
    inline static std::vector<Rml::byte> font;
    std::string layout, css;
    Manifest manifest, loading;
    size_t pages = 0;
    bool busy = false, streaming = false, reloading = false, ready = false, dirty = true, failed = false;
    bool running = true, water = true, grid = false, clean = false, dark = false, dragging = false,
         moved = false, holdQ = false;
    std::vector<Packets> updates;
    size_t updateBytes = 0;
    Input active, requested;
    std::vector<std::string> notes, lastNotes;
    int cut = 2048;
    double speed = 10;
    bool recenter = false;
    bool travelling = false;
    int drag = 0;
    Uint8 dragButton = 0;
    double startX = 0, startY = 0;
    std::string tool = "move", panel, toast, search;
    Clock::time_point toastEnd{}, lastTitle{}, start{}, lastFrame = Clock::now();
    double first = 0, total = 0;
    std::vector<std::string> roots;
    size_t rootPage = 0;
    bool screenshot = false;
    std::vector<ViewPose> saved;
    size_t site = 0;
    std::optional<Point> selected, mark;
    std::optional<Point> orbitAnchor;
    std::optional<glm::dvec2> picking;
    std::vector<glm::vec4> panes;
    std::vector<std::pair<glm::vec4, std::string>> hits;
    DrawStats stats{};
    float density = 1;
    int frames = 0;
    double fps = 0;
    App(SDL_Window*, RenderInterface_GL3&, Options);
    ~App();
    int run();
    void load(Input input, LoadMode mode = LoadMode::Open);
    void refresh(LoadMode mode);
    void rememberView();
    void startView(const Manifest& world);
    void beginUpload(Manifest incoming);
    bool upload(Packets& packet);
    void commitLoad();
    void failLoad(const std::string& reason);
    void update();
    void draw();
    void benchmark();
    void resize();
    void renderUI();
    void action(std::string);
    void beginSpatialDrag(glm::ivec2 pixel, bool pinPixel);
    void event(SDL_Event&);
    void move(double);
    void message(std::string t, int seconds = 4);
    void open(bool folder);
    std::string hit(double x, double y) const;
    std::string coord() const;
};
} // namespace mp
