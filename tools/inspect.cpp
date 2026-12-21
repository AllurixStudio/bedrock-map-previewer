#include "terrain/terrain.hpp"
#include <iostream>
#include <chrono>
using namespace mp;
#ifdef _WIN32
int wmain(int argc, wchar_t** argv) try {
#else
int main(int argc, char** argv) try {
#endif
    const bool help = argc == 2 && (Path(argv[1]) == "--help" || Path(argv[1]) == "-h");
    if (argc < 2 || help || (argc > 3 && (argc - 3) % 3 != 0)) {
        std::cout
            << "mp-inspect - read-only Bedrock world inspector\n"
               "  mp-inspect <world>                       World and chunk statistics (JSON)\n"
               "  mp-inspect <world> <game-data>           Also audit meshes and textures\n"
               "  mp-inspect <world> <game-data> X Y Z ... Block ID, states and materials\n"
               "World: directory, .mcworld or .zip. Game data: directory or --auto for the default pack.\n"
               "Example: mp-inspect map.mcworld --auto 781 104 1127\n";
        return help ? 0 : 1;
    }
    Input in;
    in.path = argv[1];
    in.dim = INT_MIN;
    if (argc > 2 && Path(argv[2]) != "--auto") {
        in.game = argv[2];
    }
    auto start = std::chrono::steady_clock::now();
    World w(in, [] {
        return false;
    });
    if (!w.snapshot.choices.empty()) {
        std::cerr << Json(w.snapshot.choices).dump() << std::endl;
        return 2;
    }
    auto t = std::chrono::steady_clock::now();
    if (argc > 3) {
        Terrain terrain(w);
        for (int i = 3; i < argc; i += 3) {
            int x = std::stoi(argv[i]);
            int y = std::stoi(argv[i + 1]);
            int z = std::stoi(argv[i + 2]);
            auto id = terrain.block(x, y, z);
            auto& state = w.states[id];
            std::cout << x << " " << y << " " << z << ": " << state.name << " " << state.values.dump();
            auto model = terrain.resolve(state);
            std::set<std::string> labels;
            for (auto& t : model.triangles) {
                labels.insert(utf(t.surface.texture.path().filename()) + " " + t.surface.renderMethod);
            }
            for (auto& text : labels) {
                std::cout << " / " << text;
            }
            std::cout << std::endl;
        }
        return 0;
    }
    uint64_t solid = 0, extra = 0;
    for (auto& [p, r] : w.active().records) {
        auto sub = w.decode(r, p);
        solid += sub.used;
        if (sub.extra) {
            for (auto id : *sub.extra) {
                extra += id != 0;
            }
        }
    }
    auto j = w.report();
    j["primary"] = solid;
    j["secondary"] = extra;
    j["scan_s"] = std::chrono::duration<double>(t - start).count();
    j["decode_s"] = std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
    if (argc > 2) {
        Terrain t(w);
        if (std::getenv("MP_MATERIAL_AUDIT")) {
            std::map<TextureRef, std::pair<int, int>> textures;
            std::set<std::string> shown;
            for (auto& state : w.states) {
                auto model = t.resolve(state);
                for (auto& triangle : model.triangles) {
                    auto& mat = triangle.surface;
                    const auto& texture = mat.texture;
                    if (texture.empty() || mat.renderMethod.starts_with("alpha") ||
                        mat.renderMethod == "blend" || mat.tintMask) {
                        continue;
                    }
                    if (!textures.contains(texture)) {
                        std::string error;
                        auto image = decodeImage(texture, error);
                        auto& [empty, black] = textures[texture];
                        for (size_t i = 0; i < image.rgba.size(); i += 4) {
                            empty += image.rgba[i + 3] < 50;
                            black += image.rgba[i] + image.rgba[i + 1] + image.rgba[i + 2] < 16;
                        }
                    }
                    auto [empty, black] = textures.at(texture);
                    if ((empty > 6 || black > 100) &&
                        shown.insert(state.name + utf(texture.path())).second) {
                        std::cout << state.name << " " << state.values.dump() << " " << mat.renderMethod
                                  << " " << utf(texture.path().filename()) << " empty=" << empty
                                  << " black=" << black << std::endl;
                    }
                }
            }
            return 0;
        }
        size_t faces = 0, water = 0;
        auto stamp = std::chrono::steady_clock::now();
        for (auto& [k, _] : t.pages) {
            auto packet = t.build(k, [] {
                return false;
            });
            faces += packet.page.solid.size();
            water += packet.page.blend.size();
        }
        j["opaque"] = faces;
        j["blend"] = water;
        j["pages"] = t.pages.size();
        j["models"] = t.last;
        j["textures"] = t.atlas.size();
        j["warnings"] = t.seen.size();
        if (!t.seen.empty()) {
            j["first"] = *t.seen.begin();
        }
        j["mesh_s"] = std::chrono::duration<double>(std::chrono::steady_clock::now() - stamp).count();
    }
    std::cout << j.dump() << std::endl;
} catch (std::exception& e) {
    std::cerr << e.what() << std::endl;
    return 2;
}
