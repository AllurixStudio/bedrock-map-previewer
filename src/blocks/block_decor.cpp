#include "blocks/block_model_internal.hpp"
#include <map>

namespace mp::blocks::detail {
namespace {
const Json* decorState(const Json& states, const char* name) {
    if (auto it = states.find(name); it != states.end()) {
        return &*it;
    }
    auto it = states.find(std::string("minecraft:") + name);
    return it == states.end() ? nullptr : &*it;
}

int integerState(const Json& states, const char* key, int fallback) {
    auto value = decorState(states, key);
    if (!value) {
        return fallback;
    }
    if (value->is_boolean()) {
        return value->get<bool>() ? 1 : 0;
    }
    return value->get<int>();
}

// V=1 follows the attachment edge of the original cutout sprite. One quad suffices
// because the Bedrock alpha-test material draws both sides of these thin surfaces.
void sprite(BlockModel& model,
            const BlockSurface& surface,
            std::array<V3, 4> corners,
            const Transform& pose) {
    constexpr std::array<V2, 4> uv{{{0, 1}, {0, 0}, {1, 0}, {1, 1}}};
    std::array<BlockVertex, 4> vertices;
    for (int i = 0; i < 4; ++i) {
        auto p = pose.point(corners[i]);
        vertices[i] = {p[0], p[1], p[2], uv[i][0], uv[i][1]};
    }
    model.triangles.push_back({{vertices[0], vertices[1], vertices[2]}, surface, -1});
    model.triangles.push_back({{vertices[0], vertices[2], vertices[3]}, surface, -1});
}

void fan(BlockModel& model, const BlockSurface& surface, bool wall, int direction) {
    // Model measurements cross-checked against HoloPrint blockShapeGeos.json, rev 82d12b9.
    const float baseY = wall ? .5f : 1.f / 16.f;
    const float baseZ = wall ? 0.f : .5f;
    const V3 pivot{.5f, wall ? .5f : 0.f, baseZ};
    const auto tilt = transform(pivot, {wall ? -11.25f : -22.5f, 0, 0});
    const std::array<V3, 4> corners{
        {{0, baseY, baseZ}, {0, baseY, baseZ + 1}, {1, baseY, baseZ + 1}, {1, baseY, baseZ}}};
    constexpr V3 center{.5f, .5f, .5f};
    if (wall) {
        constexpr std::array<float, 4> yaw{-90, 90, 180, 0}; // west, east, north, south
        if (direction < 0 || direction >= 4) {
            throw std::runtime_error("Invalid coral_direction for wall fan");
        }
        sprite(model, surface, corners, transform(center, {0, yaw[direction], 0}).compose(tilt));
    } else {
        for (int turn = 0; turn < 4; ++turn) {
            sprite(model, surface, corners, transform(center, {0, 90.f * turn, 0}).compose(tilt));
        }
    }
}

void crystal(BlockModel& model, const Json& states, const BlockSurface& surface) {
    static const std::map<std::string, V3> angles{{"up", {0, 0, 0}},      {"down", {180, 0, 0}},
                                                  {"west", {0, 0, 90}},   {"east", {0, 0, -90}},
                                                  {"north", {-90, 0, 0}}, {"south", {90, 0, 0}}};
    constexpr std::array<const char*, 6> olderFacing{"down", "up", "north", "south", "west", "east"};
    std::string face = "up";
    if (auto state = decorState(states, "block_face")) {
        face = state->get<std::string>();
    } else if (auto legacy = decorState(states, "facing_direction")) {
        if (legacy->is_string()) {
            face = legacy->get<std::string>();
        } else {
            auto facing = legacy->get<int>();
            if (facing < 0 || facing >= 6) {
                throw std::runtime_error("Invalid crystal facing_direction");
            }
            face = olderFacing[facing];
        }
    }
    auto facing = angles.find(face);
    if (facing == angles.end()) {
        throw std::runtime_error("Unknown crystal block_face: " + face);
    }
    constexpr V3 center{.5f, .5f, .5f};
    constexpr std::array<V3, 4> plane{{{0, 0, .5f}, {0, 1, .5f}, {1, 1, .5f}, {1, 0, .5f}}};
    auto orientation = transform(center, facing->second);
    for (float yaw : {-45.f, 45.f}) {
        sprite(model, surface, plane, orientation.compose(transform(center, {0, yaw, 0})));
    }
}
} // namespace

std::string legacyDecorName(const std::string& name, const Json& states) {
    if (name == "coral_fan" || name == "coral_fan_dead") {
        static const std::map<std::string, std::string> species{
            {"blue", "tube"}, {"pink", "brain"}, {"purple", "bubble"}, {"red", "fire"}, {"yellow", "horn"}};
        auto state = decorState(states, "coral_color");
        auto it = species.find(state ? state->get<std::string>() : "blue");
        if (it == species.end()) {
            return name;
        }
        return (name == "coral_fan_dead" ? "dead_" : "") + it->second + "_coral_fan";
    }
    if (name == "coral_fan_hang" || name == "coral_fan_hang2" || name == "coral_fan_hang3") {
        bool odd = integerState(states, "coral_hang_type_bit", 0) != 0;
        const char* species = "horn";
        if (name == "coral_fan_hang") {
            species = odd ? "brain" : "tube";
        }
        if (name == "coral_fan_hang2") {
            species = odd ? "fire" : "bubble";
        }
        return std::string(integerState(states, "dead_bit", 0) ? "dead_" : "") + species +
               "_coral_wall_fan";
    }
    return name;
}

bool decorativeShape(BlockModel& model, const std::string& name, const Json& states, const Faces& faces) {
    if (name.ends_with("_coral_wall_fan") || name.ends_with("_coral_fan")) {
        fan(model, faces[3], name.ends_with("_coral_wall_fan"), integerState(states, "coral_direction", 0));
        return true;
    }
    if (name == "amethyst_cluster" || name == "small_amethyst_bud" || name == "medium_amethyst_bud" ||
        name == "large_amethyst_bud") {
        crystal(model, states, faces[3]);
        return true;
    }
    return false;
}
} // namespace mp::blocks::detail
