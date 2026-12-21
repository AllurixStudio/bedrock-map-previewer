#include "terrain/special_blocks.hpp"
#include "blocks/block_model_internal.hpp"
#include <string_view>

namespace mp {
namespace {
using namespace blocks::detail;
using Surface = blocks::BlockSurface;
using Model = blocks::BlockModel;

void crossed(
    Model& model, const Surface& material, float base = 0.f, float height = 1.f, float radius = .355f) {
    for (float orientation : {-1.f, 1.f}) {
        const float z1 = .5f - radius * orientation;
        const float z2 = .5f + radius * orientation;
        const std::array<blocks::BlockVertex, 4> points{{{.5f - radius, base + height, z1, 0, 0},
                                                         {.5f - radius, base, z1, 0, 1},
                                                         {.5f + radius, base, z2, 1, 1},
                                                         {.5f + radius, base + height, z2, 1, 0}}};
        for (int j = 1; j < 3; ++j) {
            model.triangles.push_back({{points[0], points[j], points[j + 1]}, material});
        }
    }
}

void cuboid(Model& model, V3 lo, V3 hi, const Surface& material) {
    Faces faces;
    faces.fill(material);
    box(model, lo, hi, faces);
}

Surface texture(const std::vector<Path>& roots, const std::string& key, Surface fallback) {
    for (auto it = roots.rbegin(); it != roots.rend(); ++it) {
        for (auto ext : {".png", ".tga"}) {
            auto path = *it / "textures/blocks" / (key + ext);
            if (fs::is_regular_file(path)) {
                fallback.texture = path;
                fallback.tintMask = false;
                fallback.tint = {1, 1, 1, 1};
                return fallback;
            }
        }
    }
    return fallback;
}

bool plant(Model& model,
           const State& state,
           const std::vector<Path>& packs,
           const std::string& name,
           Surface base) {
    const auto& props = state.values;
    base.renderMethod = "alpha_test";
    auto cutout = [&](const std::string& key) {
        return texture(packs, key, base);
    };
    if (name == "small_dripleaf_block" || name == "small_dripleaf") {
        const bool upper = stateNumber(props, "upper_block_bit") != 0;
        crossed(model, cutout(upper ? "small_dripleaf_stem_top" : "small_dripleaf_stem_bottom"));
        if (upper) {
            auto top = cutout("small_dripleaf_top");
            auto edge = cutout("small_dripleaf_side");
            const std::string direction = stateText(props, "cardinal_direction", "north");
            mappedFace(model, {0, .875f, 0}, {1, .875f, 1}, 3, top, {0, 0}, {1, 1});
            for (int side : {0, 1, 4, 5}) {
                mappedFace(model, {0, -.0625f, 0}, {1, .9375f, 1}, side, edge, {0, 0}, {1, 1});
            }
            const float yaw = direction == "east"    ? -90.f
                              : direction == "south" ? 180.f
                              : direction == "west"  ? 90.f
                                                     : 0.f;
            applyTransform(model, transform({.5f, .5f, .5f}, {0, yaw, 0}, {}));
        }
    } else if (name == "bamboo") {
        float radius = stateText(props, "bamboo_stalk_thickness") == "thick" ? .09375f : .0625f;
        auto stem = cutout("bamboo_stem");
        const V3 lo{.5f - radius, 0, .5f - radius}, hi{.5f + radius, 1, .5f + radius};
        for (int side = 0; side < 6; ++side) {
            bool end = side == 2 || side == 3;
            mappedFace(model, lo, hi, side, stem, {0, 0}, {radius * 2, end ? radius * 2 : 1.f});
        }
        const auto leaves = stateText(props, "bamboo_leaf_size", "no_leaves");
        if (leaves != "no_leaves") {
            crossed(model, cutout(leaves == "large_leaves" ? "bamboo_leaf" : "bamboo_small_leaf"));
        }
    } else if (name == "azalea" || name == "flowering_azalea") {
        crossed(model, cutout("azalea_plant"));
        for (int side = 0; side < 6; ++side) {
            if (side == 2) {
                continue;
            }
            auto surface = cutout(name + (side == 3 ? "_top" : "_side"));
            mappedFace(model, {0, 0, 0}, {1, 1, 1}, side, surface, {0, 0}, {1, 1});
        }
    } else if (name.starts_with("cave_vines")) {
        auto type = name.find("body") != name.npos ? "body" : "head";
        crossed(model,
                cutout(std::string("cave_vines_") + type + (name.ends_with("berries") ? "_berries" : "")));
    } else if (name == "weeping_vines" || name == "twisting_vines" || name.ends_with("_coral")) {
        crossed(model, base);
    } else if (name == "wheat" || name == "carrots" || name == "potatoes" || name == "nether_wart" ||
               name == "torchflower_crop") {
        const int growth = std::clamp(stateNumber(props, "growth", stateNumber(props, "age")), 0, 7);
        int index = growth;
        if (name == "nether_wart") {
            index = std::min(2, (growth + 1) / 2);
        } else if (name == "torchflower_crop") {
            index = std::min(1, growth);
        } else if (name != "wheat") {
            index = std::array{0, 0, 1, 1, 2, 2, 2, 3}[growth];
        }
        auto leaf = cutout(name + "_stage_" + std::to_string(index));
        for (float at : {.25f, .75f}) {
            mappedFace(model, {at, 0, 0}, {at, 1, 1}, 1, leaf, {0, 0}, {1, 1});
            mappedFace(model, {0, 0, at}, {1, 1, at}, 5, leaf, {0, 0}, {1, 1});
        }
    } else if (name == "fire" || name == "soul_fire") {
        auto flame = cutout(name + "_0");
        flame.firstFrame = true;
        crossed(model, flame, 0, 1.25f, .49f);
    } else if (name == "pointed_dripstone") {
        auto part = stateText(props, "dripstone_thickness", "tip");
        if (part == "merged") {
            part = "merge";
        }
        if (part != "tip" && part != "merge" && part != "frustum" && part != "base" && part != "middle") {
            part = "tip";
        }
        crossed(model, cutout(std::string("pointed_dripstone_") +
                              (stateNumber(props, "hanging") ? "down_" : "up_") + part));
    } else if (name == "big_dripleaf") {
        crossed(model, cutout("big_dripleaf_stem"));
        if (stateNumber(props, "big_dripleaf_head")) {
            Faces surfaces;
            surfaces.fill(cutout("big_dripleaf_side1"));
            surfaces[2] = surfaces[3] = cutout("big_dripleaf_top");
            box(model, {0, .6875f, 0}, {1, .9375f, 1}, surfaces);
        }
    } else if (name == "sculk_vein" || name == "glow_lichen") {
        int faceMask = stateNumber(props, "multi_face_direction_bits");
        if (!faceMask) {
            return false;
        }
        for (int i = 0; i < 6; ++i) {
            if (!(faceMask & (1 << i))) {
                continue;
            }
            int face = std::array{2, 3, 4, 5, 0, 1}[i];
            V3 lo{0, 0, 0}, hi{1, 1, 1};
            hi[face / 2] = lo[face / 2] = face % 2 ? .994f : .006f;
            mappedFace(model, lo, hi, face ^ 1, base, {0, 0}, {1, 1});
        }
    } else {
        return false;
    }
    return true;
}

bool fixtures(Model& model,
              const State& state,
              const std::vector<Path>& packs,
              const std::string& name,
              Surface base) {
    auto surface = [&](const std::string& key) {
        return texture(packs, key, base);
    };
    auto rotate = [&](float yaw) {
        applyTransform(model, transform({.5f, .5f, .5f}, {0, yaw, 0}, {}));
    };
    int direction = stateNumber(state.values, "direction") & 3;
    int face = std::clamp(stateNumber(state.values, "facing_direction", 2), 0, 5);
    if (name.ends_with("_repeater") || name.ends_with("_comparator")) {
        bool comparator = name.ends_with("_comparator");
        bool powered = name.starts_with("powered");
        auto stone = surface("stone");
        Faces sides;
        sides.fill(stone);
        sides[3] =
            surface(std::string(comparator ? "comparator" : "repeater") + (powered ? "_on" : "_off"));
        box(model, {0, 0, 0}, {1, .125f, 1}, sides);
        auto torch = surface(powered ? "redstone_torch_on" : "redstone_torch_off");
        torch.renderMethod = "alpha_test";
        auto pin = [&](float x, float z) {
            for (int i = 0; i < 6; ++i) {
                mappedFace(model, {x - .063f, .125f, z - .063f}, {x + .063f, .375f, z + .063f}, i, torch,
                           {.438f, .375f}, {.124f, .25f});
            }
        };
        if (comparator) {
            pin(.25f, .75f);
            pin(.75f, .75f);
        } else {
            pin(.5f, .5f + .125f * std::clamp(stateNumber(state.values, "repeater_delay"), 0, 3));
        }
        pin(.5f, .25f);
        rotate(90.f * direction);
    } else if (name == "turtle_egg") {
        const auto countName = stateText(state.values, "turtle_egg_count");
        const int count = countName == "four_egg"    ? 4
                          : countName == "three_egg" ? 3
                          : countName == "two_egg"
                              ? 2
                              : std::clamp(stateNumber(state.values, "turtle_egg_count", 1), 1, 4);
        const auto cracks = stateText(state.values, "cracked_state");
        auto egg = surface(cracks == "max_cracked" ? "turtle_egg_very_cracked"
                           : cracks == "cracked"   ? "turtle_egg_slightly_cracked"
                                                   : "turtle_egg_not_cracked");
        constexpr std::array<V2, 4> positions{{{5, 4}, {11, 6}, {4, 10}, {10, 11}}};
        for (int i = 0; i < count; ++i) {
            const auto [x, z] = count == 1 ? V2{8, 8} : positions[i];
            const float r = i % 2 ? 1.5f : 2.f;
            const float h = i % 2 ? 5.f : 7.f;
            for (int side = 0; side < 6; ++side) {
                const bool cap = side / 2 == 1;
                const V2 uv = cap ? (i % 2 ? V2{5, 0} : V2{0, 0}) : (i % 2 ? V2{8, 3} : V2{1, 4});
                mappedFace(model, {(x - r) / 16, 0, (z - r) / 16}, {(x + r) / 16, h / 16, (z + r) / 16},
                           side, egg, {uv[0] / 16, uv[1] / 16}, {r / 8, cap ? r / 8 : h / 16});
            }
        }
    } else if (name == "tripwire_hook") {
        cuboid(model, {.375f, .0625f, 0}, {.625f, .5625f, .125f}, surface("planks_oak"));
        Model hook;
        auto metal = surface("trip_wire_source");
        metal.renderMethod = "alpha_test";
        for (int side = 0; side < 6; ++side) {
            mappedFace(hook, {.4375f, .25f, .0625f}, {.5625f, .375f, .5f}, side, metal,
                       {7 / 16.f, 9 / 16.f}, {2 / 16.f, 7 / 16.f});
        }
        mappedFace(hook, {.3125f, .3125f, .4375f}, {.6875f, .3125f, .8125f}, 3, metal, {5 / 16.f, 3 / 16.f},
                   {.375f, .375f});
        float pitch = stateNumber(state.values, "powered_bit")    ? 30.f
                      : stateNumber(state.values, "attached_bit") ? 10.f
                                                                  : -22.5f;
        applyTransform(hook, transform({.5f, .3125f, .0625f}, {pitch, 0, 0}));
        model.triangles.insert(model.triangles.end(), hook.triangles.begin(), hook.triangles.end());
        rotate(-90.f * direction);
    } else if (name == "grindstone") {
        auto leg = surface("planks_dark_oak");
        Faces wheel;
        wheel.fill(surface("grindstone_round"));
        wheel[0] = wheel[1] = surface("grindstone_side");
        box(model, {.25f, .25f, .125f}, {.75f, 1, .875f}, wheel);
        for (float x : {.125f, .75f}) {
            cuboid(model, {x, 0, .375f}, {x + .125f, .625f, .625f}, leg);
            cuboid(model, {x, .5f, .375f}, {x + .125f, .75f, .625f}, surface("grindstone_pivot"));
        }
        const auto mount = stateText(state.values, "attachment");
        if (mount == "hanging" || mount == "ceiling") {
            applyTransform(model, transform({.5f, .5f, .5f}, {180, 0, 0}));
        } else if (mount == "side" || mount == "wall") {
            applyTransform(model, transform({.5f, .5f, .5f}, {90, 0, 0}));
        }
        turn(model, "south",
             stateText(state.values, "cardinal_direction",
                       std::array{"south", "west", "north", "east"}[direction]));
    } else if (name == "piston_arm_collision" || name == "sticky_piston_arm_collision" ||
               name == "piston" || name == "sticky_piston") {
        auto top = surface(name.starts_with("sticky") ? "piston_top_sticky" : "piston_top_normal");
        Faces body;
        body.fill(surface("piston_side"));
        body[3] = top;
        body[2] = surface("piston_bottom");
        if (name.ends_with("collision")) {
            box(model, {0, .75f, 0}, {1, 1, 1}, body);
            cuboid(model, {.375f, -.25f, .375f}, {.625f, .75f, .625f}, top);
        } else {
            box(model, {0, 0, 0}, {1, 1, 1}, body);
            model.occludes = true;
        }
        auto pose = std::array<V3, 6>{
            {{180, 0, 0}, {0, 0, 0}, {-90, 0, 0}, {90, 0, 0}, {0, 0, 90}, {0, 0, -90}}}[face];
        applyTransform(model, transform({.5f, .5f, .5f}, pose, {}));
    } else if (name == "lightning_rod") {
        auto rod = surface("lightning_rod");
        rod.renderMethod = "alpha_test";
        for (int side = 0; side < 6; ++side) {
            bool end = side / 2 == 1;
            mappedFace(model, {.4375f, 0, .4375f}, {.5625f, .75f, .5625f}, side, rod, {0, .25f},
                       {.125f, end ? .125f : .75f});
            mappedFace(model, {.375f, .75f, .375f}, {.625f, 1, .625f}, side, rod, {0, 0}, {.25f, .25f});
        }
        int facing = std::clamp(stateNumber(state.values, "facing_direction", 1), 0, 5);
        V3 angles = std::array<V3, 6>{
            {{180, 0, 0}, {0, 0, 0}, {-90, 0, 0}, {90, 0, 0}, {0, 0, 90}, {0, 0, -90}}}[facing];
        applyTransform(model, transform({.5f, .5f, .5f}, angles, {}));
    } else if (name == "sea_pickle") {
        int count = std::clamp(stateNumber(state.values, "cluster_count") + 1, 1, 4);
        for (int i = 0; i < count; i++) {
            float x = count == 1 ? .5f : .29f + .42f * (i % 2);
            float z = count == 1 ? .5f : .30f + .4f * (i / 2);
            cuboid(model, {x - .125f, 0, z - .125f}, {x + .125f, .375f + .0625f * (i % 3), z + .125f},
                   surface("sea_pickle"));
        }
    } else if (name == "trip_wire") {
        auto wire = surface("trip_wire");
        wire.renderMethod = "alpha_test";
        mappedFace(model, {0, .07f, 0}, {1, .07f, 1}, 3, wire, {0, 0}, {1, 1});
    } else if (name == "conduit") {
        cuboid(model, {.1875f, .1875f, .1875f}, {.8125f, .8125f, .8125f}, base);
    } else if (name == "beacon") {
        auto glass = surface("glass");
        glass.renderMethod = "blend";
        cuboid(model, {0, 0, 0}, {1, 1, 1}, glass);
        cuboid(model, {.125f, 0, .125f}, {.875f, .1875f, .875f}, surface("obsidian"));
        cuboid(model, {.1875f, .1875f, .1875f}, {.8125f, .8125f, .8125f}, base);
    } else {
        return false;
    }
    return true;
}
} // namespace

bool buildSpecialBlock(const State& state, const std::vector<Path>& packs, blocks::BlockModel& result) {
    if (!state.name.starts_with("minecraft:") || packs.empty()) {
        return false;
    }
    const bool cube = std::any_of(result.codes.begin(), result.codes.end(), [](const auto& code) {
        return code == "UNVERIFIED_SHAPE" || code == "UNREGISTERED_BLOCK";
    });
    const bool dripleaf =
        state.name == "minecraft:small_dripleaf_block" || state.name == "minecraft:small_dripleaf";
    if (!cube && !result.triangles.empty() && !(dripleaf && result.triangles.size() == 12)) {
        return false;
    }
    auto name = state.name.substr(10);
    Surface material;
    for (const auto& face : result.triangles) {
        if (!face.surface.texture.empty()) {
            material = face.surface;
        }
        if (face.boundary == 4) {
            break;
        }
    }
    Model custom;
    if (!plant(custom, state, packs, name, material) && !fixtures(custom, state, packs, name, material)) {
        return false;
    }
    if (std::any_of(custom.triangles.begin(), custom.triangles.end(), [](auto& face) {
            return face.surface.texture.empty();
        })) {
        return false;
    }
    result = std::move(custom);
    return true;
}
} // namespace mp
