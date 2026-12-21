#include "storage/game_data.hpp"

namespace mp {
namespace {
bool hasPack(const Path& root) {
    std::error_code ec;
    for (const char* name : {"vanilla", "vanilla_base", "vanilla_netease"}) {
        if (fs::is_regular_file(root / name / "blocks.json", ec) ||
            fs::is_regular_file(root / name / "textures" / "terrain_texture.json", ec)) {
            return true;
        }
    }
    return false;
}

} // namespace

GameData findGameData(const Path& path) {
    if (path.empty()) {
        return {};
    }
    if (hasPack(path / "resource_packs")) {
        return {path / "resource_packs", path / "behavior_packs"};
    }
    if (hasPack(path / "resource_pack")) {
        return {path / "resource_pack", path / "behavior_packs"};
    }
    const auto root = path.filename() == "vanilla" ? path.parent_path() : path;
    if (hasPack(root)) {
        return {root, root.parent_path() / "behavior_packs"};
    }
    return {};
}
} // namespace mp
