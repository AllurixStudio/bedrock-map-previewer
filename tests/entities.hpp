#pragma once
#include "storage/world.hpp"

namespace fixture {
void makeFlatIcePack(const mp::Path& pack);
void makePack(const mp::Path& game);
void writeSign(const mp::Path& world, const std::string& text, bool create);
void checkModels(const mp::Path& game);
} // namespace fixture
