#pragma once
#include "terrain/terrain.hpp"
#include <optional>

namespace mp {
struct Options {
    Input source;
    Path capture;
    std::optional<Point> focus;
    double span = 0, yaw = -26, pitch = 47;
    bool multisample = true;
    int bench = 0;
    int width = 1440, height = 900, cut = 2048;
    bool customView = false, flat = false, perspective = false, spatial = false;
    bool dark = false, clean = false, exit = false, showStats = false;
};

Options parse(int argc, char** argv);
} // namespace mp
