#include "app/options.hpp"
#include <SDL3/SDL.h>
#include <fstream>

namespace mp {
Options parse(int argc, char** argv) {
    Options o;
    o.source.dim = INT_MIN;
    for (int i = 1; i < argc; ++i) {
        std::string s = argv[i];
        if (s == "--at" || s == "--span" || s == "--yaw" || s == "--pitch" || s == "--top" ||
            s == "--projection") {
            o.customView = true;
        }
        auto val = [&]() {
            ensure(i + 1 < argc, "Missing value for " + s);
            return std::string(argv[++i]);
        };
        if (s == "open" || s == "view") {
            continue;
        } else if (s == "--root") {
            o.source.root = val();
        } else if (s == "--game-data") {
            o.source.game = pathFromUtf8(val());
        } else if (s == "--rp") {
            o.source.packs.push_back(pathFromUtf8(val()));
        } else if (s == "--dimension") {
            auto d = val();
            o.source.dim = d == "overworld" ? 0 : d == "nether" ? 1 : d == "end" ? 2 : std::stoi(d);
        } else if (s == "--at") {
            double x = std::stod(val()), y = std::stod(val()), z = std::stod(val());
            o.focus = Point(x, y, z);
        } else if (s == "--span") {
            o.span = std::stod(val());
        } else if (s == "--yaw") {
            o.yaw = std::stod(val());
        } else if (s == "--pitch") {
            o.pitch = std::stod(val());
        } else if (s == "--width") {
            o.width = std::clamp(std::stoi(val()), 480, 7680);
        } else if (s == "--height") {
            o.height = std::clamp(std::stoi(val()), 360, 4320);
        } else if (s == "--cut") {
            o.cut = std::clamp(std::stoi(val()), -2048, 2048);
        } else if (s == "--bench") {
            o.bench = std::clamp(std::stoi(val()), 20, 2000);
            o.exit = true;
        } else if (s == "--capture") {
            o.capture = fs::absolute(pathFromUtf8(val()));
            o.exit = true;
        } else if (s == "--top") {
            o.flat = true;
        } else if (s == "--projection") {
            const auto projection = val();
            o.perspective = projection == "perspective";
            o.spatial = projection == "spatial";
        } else if (s == "--single-sample") {
            o.multisample = false;
        } else if (s == "--dark") {
            o.dark = true;
        } else if (s == "--clean") {
            o.clean = true;
        } else if (s == "--strict") {
            o.source.strict = true;
        } else if (s == "--stats") {
            o.showStats = true;
        } else if (s.size() && s[0] != '-' && o.source.path.empty()) {
            o.source.path = fs::absolute(pathFromUtf8(s));
        } else {
            throw std::runtime_error("Unknown option " + s);
        }
    }
    const auto path = pathFromUtf8(SDL_GetBasePath()) / "game-data.txt";
    if (o.source.game.empty() && fs::is_regular_file(path)) {
        std::string s;
        std::getline(std::ifstream(path), s);
        const auto game = pathFromUtf8(s);
        if (!game.empty() && fs::is_directory(game)) {
            o.source.game = game;
        }
    }
    ensure(!o.bench || !o.source.path.empty(), "Benchmark requires a map");
    return o;
}
} // namespace mp
