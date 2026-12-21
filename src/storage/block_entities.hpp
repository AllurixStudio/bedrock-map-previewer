#pragma once
#include "storage/world.hpp"

namespace mp {
void readBlockEntities(
    Dimension& dimension, int cx, int cz, Bytes data, bool strict, std::vector<std::string>& notes);
bool matchesBlockEntity(std::string_view name, const Json& entity);
bool pairedChest(const Dimension& dimension, Pos sub, uint16_t index, const Json& entity);
} // namespace mp
