#pragma once
#include "terrain/terrain.hpp"

namespace mp {
// Empty means the original instances are smaller or the page requires raw storage.
std::vector<uint32_t> packFaces(std::span<const Instance> faces);
} // namespace mp
