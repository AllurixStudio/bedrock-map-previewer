#include "app/app.hpp"
#include <iostream>

namespace mp {
void App::refresh(LoadMode mode) {
    if (ready) {
        load(active, mode);
    } else if (!busy && !requested.path.empty()) {
        load(requested);
    }
}

void App::load(Input in, LoadMode mode) {
    if (in.path.empty()) {
        return;
    }
    in.path = fs::absolute(in.path).lexically_normal();
    if (in.path.filename().empty() && in.path.has_relative_path()) {
        in.path = in.path.parent_path();
    }
    std::optional<Point> focus = opts.focus;
    if (mode != LoadMode::Open && ready) {
        focus = cam.position;
    } else if (!opts.customView && !opts.exit) {
        if (const auto* previous = history.find(in)) {
            // Let the snapshot choose its root for ambiguous multi-world packages.
            if (!in.root.empty() || previous->root == ".") {
                in.dim = previous->dimension;
            }
            focus = previous->view.position;
        }
    }
    requested = in;
    updates.clear();
    updateBytes = 0;
    start = Clock::now();
    first = total = 0;
    busy = true;
    streaming = false;
    failed = false;
    reloading = mode != LoadMode::Open && ready;
    panel.clear();
    toast.clear();
    loading = {};
    staging.reset();
    pages = 0;
    lastNotes.clear();
    pipe.start({in, reloading, focus, mode == LoadMode::Refresh && ready ? manifest.revision : 0,
                opts.exit || opts.bench});
    dirty = true;
}

void App::update() {
    if (!toast.empty() && Clock::now() > toastEnd) {
        toast.clear();
        dirty = true;
    }
    if (auto e = pipe.problem(); !e.empty()) {
        if (streaming) {
            streaming = false;
            message(e, 18);
        } else {
            failLoad(e);
        }
        return;
    }
    if (!busy) {
        if (!streaming) {
            return;
        }
        auto slice = Clock::now();
        Packets pkt;
        try {
            while (pipe.pop(pkt)) {
                gpu->submit(pkt);
                ++pages;
                dirty = true;
                if (Clock::now() - slice > std::chrono::milliseconds(3)) {
                    break;
                }
            }
            if (pipe.drained()) {
                streaming = false;
                total = pipe.seconds;
                dirty = true;
            }
        } catch (const std::exception& error) {
            streaming = false;
            message(error.what(), 18);
        }
        return;
    }
    if (auto list = pipe.pickWorld(); !list.empty()) {
        busy = false;
        roots = std::move(list);
        rootPage = 0;
        panel = "roots";
        dirty = true;
        if (opts.exit) {
            std::cerr << "Select one world with --root: " << Json(roots).dump() << std::endl;
            failed = true;
            running = false;
        }
        return;
    }
    if (pipe.same) {
        busy = false;
        total = pipe.seconds;
        if (opts.exit) {
            screenshot = true;
            dirty = true;
        } else {
            message("地图没有变更");
        }
        return;
    }
    try {
        if (auto info = pipe.metadata()) {
            beginUpload(std::move(*info));
        }
        if (!loading.total) {
            return;
        }
        auto slice = Clock::now();
        Packets pkt;
        while (pipe.pop(pkt)) {
            if (!upload(pkt)) {
                return;
            }
            if (!opts.exit && Clock::now() - slice > std::chrono::milliseconds(3)) {
                break;
            }
        }
        if (pipe.initialReady && pages >= loading.expected) {
            commitLoad();
        }
    } catch (const std::exception& error) {
        pipe.cancel();
        failLoad(error.what());
    }
}

void App::failLoad(const std::string& reason) {
    std::cerr << reason << std::endl;
    staging.reset();
    updates.clear();
    loading = {};
    if (!ready) {
        gpu->clear();
    }
    busy = false;
    streaming = false;
    failed = true;
    message(reason, 18);
    if (opts.exit) {
        running = false;
    }
}

void App::rememberView() {
    if (ready && !opts.exit && !history.remember(active, manifest.name, cam)) {
        message("未能保存最近地图，请检查程序目录写入权限");
    }
}

void App::startView(const Manifest& world) {
    dragging = false;
    orbitAnchor.reset();
    const bool explicitView =
        opts.exit || (opts.customView && !ready && opts.source.path == requested.path);
    if (!explicitView) {
        cam.mode = Projection::Spatial;
        cam.returnMode = Projection::Spatial;
    }
    cam.frame(world.bounds, opts.yaw, opts.pitch);
    if (explicitView) {
        if (opts.focus || opts.span > 0) {
            cam.focus(opts.focus.value_or(cam.center), opts.span > 0 ? opts.span * .5 : cam.halfHeight());
        }
        return;
    }
    Input resolved = requested;
    resolved.root = world.root;
    resolved.dim = world.dim;
    if (const auto* previous = history.find(resolved)) {
        static_cast<ViewPose&>(cam) = previous->view;
    } else {
        static_cast<ViewPose&>(cam) = ViewPose{};
        cam.position = world.spawn.value_or(Point(cam.center.x, 128., cam.center.z));
        cam.yaw = -26;
        cam.pitch = 40;
    }
    pipe.aim(cam.position);
}

void App::beginUpload(Manifest incoming) {
    loading = std::move(incoming);
    lastNotes = loading.notes;
    if (!ready) {
        startView(loading);
        gpu->clear();
    } else if (loading.delta) {
        lastNotes = notes;
    } else {
        staging = std::make_unique<Graphics>(gpu.get());
    }
    dirty = true;
}

bool App::upload(Packets& pkt) {
    constexpr size_t patchLimit = 48ull << 20;
    auto& g = staging ? *staging : *gpu;
    for (auto& note : pkt.notes) {
        lastNotes.push_back(std::move(note));
    }
    if (loading.delta) {
        updateBytes += pkt.page.bytes() + pkt.templates.size() * sizeof(Vertex);
        for (auto& t : pkt.uploads) {
            updateBytes += t.rgba.size();
        }
        if (updateBytes > patchLimit || !g.canPatch(updateBytes)) {
            load(requested, LoadMode::Reload);
            return false;
        }
        updates.push_back(std::move(pkt));
    } else {
        g.submit(pkt);
    }
    if (!pages) {
        first = std::chrono::duration<double>(Clock::now() - start).count();
    }
    ++pages;
    dirty = true;
    return true;
}

void App::commitLoad() {
    if (loading.delta) {
        for (auto k : loading.removed) {
            gpu->remove(k);
        }
        for (auto& packet : updates) {
            gpu->submit(packet);
        }
        updates.clear();
    }
    if (ready && !reloading) {
        rememberView();
    }
    active = requested;
    active.root = loading.root;
    active.dim = loading.dim;
    if (staging) {
        gpu.swap(staging);
        staging.reset();
        if (!reloading) {
            startView(loading);
            selected.reset();
            saved.clear();
            cut = opts.cut;
        }
    }
    if (reloading) {
        // An edit can add nearer subchunks. Update clipping only on a successful commit.
        cam.setSceneBounds(loading.bounds);
    }
    manifest = loading;
    notes = std::move(lastNotes);
    ready = true;
    streaming = manifest.streaming;
    busy = false;
    dirty = true;
    total = std::chrono::duration<double>(Clock::now() - start).count();
    SDL_SetWindowTitle(win, (manifest.name + "  ·  Map Previewer").c_str());
    if (!reloading) {
        rememberView();
        recentPage = 0;
    }
    if (reloading && !opts.exit) {
        if (manifest.delta) {
            message("已更新 " + std::to_string(pages + manifest.removed.size()) + " 页");
        } else {
            message("存档已重新加载");
        }
    }
    if (opts.exit && !opts.bench) {
        screenshot = true;
    }
}
} // namespace mp
