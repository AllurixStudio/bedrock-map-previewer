#pragma once
#include "storage/world.hpp"

namespace mp {
struct GameData {
    Path resources;
    Path behaviors;
};

// Explicit external game data overlays the embedded pack. No client discovery.
GameData findGameData(const Path& requested);
} // namespace mp
