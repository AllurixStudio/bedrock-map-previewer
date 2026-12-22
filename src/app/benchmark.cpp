#include "app/app.hpp"
#include "RmlUi_Include_GL3.h"
#include <iostream>
#include <fstream>

namespace mp {
void App::benchmark() {
    auto savedCamera = cam;
    Json report;
    report["load_s"] = total;
    report["scan_s"] = manifest.scan;
    report["first_page_s"] = first;
    report["pages"] = pages;
    report["gpu_instance_bytes"] = gpu->bytes();
    report["raw_instance_bytes"] = gpu->rawBytes();
    report["gpu_reserved_instance_bytes"] = gpu->reservedBytes();
    report["mapped_instance_bytes"] = gpu->spilledBytes();
    report["notes"] = notes;
    report["device"] = (const char*)glGetString(GL_RENDERER);
    GLint samples = 0;
    glGetIntegerv(GL_SAMPLES, &samples);
    report["samples"] = cam.multisample ? std::max(1, samples) : 1;
    report["context"] = (const char*)glGetString(GL_VERSION);
    report["filterAvailable"] = gpu->enableFilter(true);
    report["resolution"] = {cam.width, cam.height};
    for (auto name : {"local", "overview"}) {
        if (std::string(name) == "overview") {
            cam.frame(manifest.bounds);
        }
        std::vector<double> times;
        std::vector<size_t> count;
        auto yaw = cam.yaw;
        for (int n = -4; n < opts.bench; n++) {
            cam.yaw = yaw + double(n) * .3;
            auto tick = Clock::now();
            draw();
            glFinish();
            auto ms = std::chrono::duration<double, std::milli>(Clock::now() - tick).count();
            if (n >= 0) {
                times.push_back(ms);
                count.push_back(stats.faces);
            }
        }
        std::sort(times.begin(), times.end());
        std::sort(count.begin(), count.end());
        report[name] = {{"frames", opts.bench},
                        {"median_ms", times[times.size() / 2]},
                        {"p95_ms", times[size_t(std::ceil(times.size() * .95)) - 1]},
                        {"median_instances", count[count.size() / 2]}};
        // Measure the map alone separately from UI composition and presentation.
        if (std::getenv("MP_PROFILE")) {
            cam.yaw = yaw;
            auto sample = [&](bool useFilter) {
                gpu->enableFilter(useFilter);
                gpu->draw(cam, cut, water, grid);
                std::vector<uint8_t> pixels(size_t(cam.width) * cam.height * 4);
                glReadPixels(0, 0, cam.width, cam.height, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
                return pixels;
            };
            auto on = sample(true);
            auto off = sample(false);
            size_t mismatches = 0;
            int maximum = 0;
            for (size_t i = 0; i < on.size(); i += 4) {
                int error = 0;
                for (int j = 0; j < 3; ++j) {
                    error = std::max(error, std::abs(int(on[i + j]) - off[i + j]));
                }
                if (error) {
                    ++mismatches;
                }
                maximum = std::max(error, maximum);
            }
            report[name]["different_pixels"] = mismatches;
            report[name]["max_channel_delta"] = maximum;
            gpu->enableFilter(false);
            std::vector<double> scene;
            for (int n = -4; n < opts.bench; ++n) {
                cam.yaw = yaw + n * .3;
                auto tick = Clock::now();
                auto sample = gpu->draw(cam, cut, water, grid);
                glFinish();
                if (n >= 0) {
                    scene.push_back(std::chrono::duration<double, std::milli>(Clock::now() - tick).count());
                }
                if (!n) {
                    report[name]["blend_instances"] = sample.blend;
                }
            }
            std::sort(scene.begin(), scene.end());
            report[name]["scene_ms"] = scene[scene.size() / 2];
            report[name]["scene_ms_without_filter"] = report[name]["scene_ms"];
            report[name].erase("scene_ms");
            gpu->enableFilter(true);
            auto tick = Clock::now();
            for (int n = 0; n < opts.bench; n++) {
                cam.yaw = yaw + n * .3;
                draw();
            }
            glFinish();
            report[name]["continuous_fps"] =
                opts.bench / std::chrono::duration<double>(Clock::now() - tick).count();
        }
        if (!opts.capture.empty()) {
            auto prefix = opts.capture.parent_path() / opts.capture.stem();
            auto path = prefix;
            path += "-" + std::string(name) + ".png";
            ensure(!fs::exists(path), "Screenshot exists");
            cam.yaw = yaw;
            screenshot = true;
            auto file = opts.capture;
            opts.capture = path;
            opts.exit = false;
            draw();
            opts.exit = true;
            opts.capture = file;
            toast.clear();
        }
    }
    cam = savedCamera;
    std::cout << report.dump() << std::endl;
}
} // namespace mp
