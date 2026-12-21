#include "terrain/special_blocks.hpp"
#include "blocks/image.hpp"
#include <fstream>
#include <iostream>
#include <set>
#include <cmath>

namespace {
using namespace mp;

struct Audit {
    std::map<TextureRef, Image> textures;
    std::map<std::string, std::set<std::string>> problems;
    std::map<std::string, int> groups;
    std::set<std::string> names;
    std::map<std::string, int> samples;
    Json issues = Json::object();

    void record(const State& state, const blocks::BlockModel& model, bool special) {
        const auto& name = state.name;
        names.insert(name);
        ++samples[name];
        std::set<std::string> flags;
        bool missing = false, alpha = false, approximate = !model.approximations.empty();
        for (auto& code : model.codes) {
            flags.insert(code);
        }
        for (auto& face : model.triangles) {
            auto& m = face.surface;
            if (m.texture.empty()) {
                missing = true;
                continue;
            }
            auto [entry, created] = textures.try_emplace(m.texture);
            if (created) {
                std::string error;
                entry->second = decodeImage(m.texture, error);
            }
            auto& im = entry->second;
            if (!im.width) {
                missing = true;
                continue;
            }
            if (m.renderMethod != "opaque" || m.tintMask) {
                continue;
            }
            // Sample inside the triangle, not unused transparent padding of the tile.
            auto& vertices = face.vertices;
            for (int i = 0; i < 10 && !alpha; ++i) {
                for (int j = 0; i + j < 10; ++j) {
                    float a = (i + .31f) / 10.f, b = (j + .31f) / 10.f, c = 1.f - a - b;
                    auto u = a * vertices[0].u + b * vertices[1].u + c * vertices[2].u;
                    auto v = a * vertices[0].v + b * vertices[1].v + c * vertices[2].v;
                    auto x = std::min(int((u - std::floor(u)) * im.width), im.width - 1);
                    auto height = m.firstFrame ? std::min(im.width, im.height) : im.height;
                    auto y = std::min(int((v - std::floor(v)) * height), height - 1);
                    if (im.rgba[(y * im.width + x) * 4 + 3] < 8) {
                        alpha = true;
                        flags.insert("OPAQUE_WITH_HOLES");
                        break;
                    }
                }
            }
        }
        if (missing) {
            flags.insert("MISSING_TEXTURE");
        }
        if (!model.invisible && model.triangles.empty()) {
            flags.insert("NO_GEOMETRY");
        }
        if (approximate) {
            flags.insert("APPROXIMATE");
        }
        for (auto& flag : flags) {
            problems[flag].insert(name);
        }
        auto category = model.invisible && flags.empty()           ? "hidden"
                        : flags.contains("NO_GEOMETRY") || missing ? "missing"
                        : alpha                                    ? "alpha"
                        : flags.contains("UNVERIFIED_SHAPE")       ? "cube"
                        : !flags.empty()                           ? "review"
                        : special                                  ? "supplement"
                                                                   : "standard";
        ++groups[category];
        if (!flags.empty() && !issues.contains(name)) {
            issues[name] = {{"flags", flags},
                            {"example", state.values},
                            {"notes", model.diagnostics},
                            {"approximate", model.approximations}};
        }
    }
};
} // namespace
#ifdef _WIN32
int wmain(int argc, wchar_t** argv) try {
#else
int main(int argc, char** argv) try {
#endif
    if (argc != 4) {
        return 1;
    }
    std::ifstream input(Path(argv[1]), std::ios::binary);
    const auto states = Json::parse(input, nullptr, false);
    if (!states.is_array()) {
        return 2;
    }
    std::vector<Path> rp, bp;
    for (auto name : {"vanilla_base", "vanilla", "vanilla_netease"}) {
        for (auto kind : {"resource_packs", "behavior_packs"}) {
            auto root = Path(argv[2]) / kind / name;
            if (fs::is_directory(root)) {
                (std::string_view(kind) == "resource_packs" ? rp : bp).push_back(root);
            }
        }
    }
    if (rp.empty() || fs::exists(Path(argv[3]))) {
        return 3;
    }
    blocks::BlockAssets assets(rp, bp);
    Audit audit;
    for (const auto& item : states) {
        State state{item.at("name").get<std::string>(), Json::object()};
        if (state.name.find(':') == std::string::npos) {
            state.name = "minecraft:" + state.name;
        }
        for (auto& [key, val] : item.at("states").items()) {
            state.values[key] = val.at("value");
        }
        auto model = assets.resolve(state.name, state.values);
        bool special = buildSpecialBlock(state, assets, model);
        audit.record(state, model, special);
    }
    Json report = {{"states", states.size()},
                   {"blocks", audit.names.size()},
                   {"classes", audit.groups},
                   {"textures", audit.textures.size()}};
    std::cout << report.dump() << std::endl;
    report["issues"] = audit.issues;
    report["flags"] = audit.problems;
    report["samples"] = audit.samples;
    std::ofstream file(Path(argv[3]), std::ios::binary);
    file << report.dump(2);
    return file.flush() ? 0 : 4;
} catch (const std::exception& e) {
    std::cerr << e.what() << std::endl;
    return 5;
}
