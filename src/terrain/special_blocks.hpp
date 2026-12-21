#pragma once
#include "storage/world.hpp"
#include "blocks/block_assets.hpp"

namespace mp {
// Supplements only missing vanilla shapes. Pack-defined custom geometry has priority.
bool buildSpecialBlock(const State& state, const blocks::BlockAssets& assets, blocks::BlockModel& result);
} // namespace mp
