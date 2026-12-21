#include "blocks/block_model_internal.hpp"
#include <map>

namespace mp::blocks::detail {
namespace {
constexpr V3 center{.5f, .5f, .5f};

std::string facing(const Json& s) {
    constexpr std::array sides{"south", "south", "north", "south", "west", "east"};
    auto numeric = std::clamp(stateNumber(s, "facing_direction", 2), 0, 5);
    return stateText(s, "cardinal_direction", stateText(s, "facing_direction", sides[numeric]));
}

// Minecraft entity skin layout: side strip under two caps. Slices share one continuous
// skin across both chest blocks, including when the seam coincides with a page boundary.
void skinBox(BlockModel& m, V3 lo, V3 hi, const BlockSurface& skin, V2 size, V2 uv, int half = 0) {
    const float d = hi[2] - lo[2], h = hi[1] - lo[1], width = hi[0] - lo[0];
    const float w = half ? width * 2 : width;
    const float offset = half > 0 ? width : 0;
    const std::array<V2, 6> origin{{{0, d},
                                    {d + w, d},
                                    {d + w + offset, 0},
                                    {d + offset, 0},
                                    {2 * d + 2 * w - width - offset, d},
                                    {d + offset, d}}};
    for (int side = 0; side < 6; ++side) {
        if ((half < 0 && side == 1) || (half > 0 && side == 0)) {
            continue;
        }
        auto [u, v] = origin[side];
        mappedFace(m, {lo[0] / 16, lo[1] / 16, lo[2] / 16}, {hi[0] / 16, hi[1] / 16, hi[2] / 16}, side,
                   skin, {(uv[0] + u) / size[0], (uv[1] + v) / size[1]},
                   {(side < 2 ? d : width) / size[0], (side / 2 == 1 ? d : h) / size[1]});
    }
}

void chest(BlockModel& m,
           const std::string& name,
           const Json& s,
           const Json& entity,
           const ExtraSurface& texture) {
    const auto front = facing(s);
    const int dx = stateNumber(entity, "dx"), dz = stateNumber(entity, "dz");
    // Project the partner's offset onto the chest's local X axis.
    int half = front == "north" ? dx : front == "south" ? -dx : front == "east" ? dz : -dz;
    const bool trapped = name == "trapped_chest";
    const auto key = name == "ender_chest" ? "ender"
                     : trapped             ? (half ? "trapped_double" : "trapped")
                                           : (half ? "double_normal" : "normal");
    auto skin = texture(std::string("entity/chest/") + key);
    const V2 size{half ? 128.f : 64.f, 64};
    const float left = half > 0 ? 0.f : 1.f, right = half < 0 ? 16.f : 15.f;
    skinBox(m, {left, 0, 1}, {right, 10, 15}, skin, size, {0, 19}, half);
    skinBox(m, {left, 10, 1}, {right, 14, 15}, skin, size, {0, 0}, half);
    const float latch = half > 0 ? 0.f : half < 0 ? 16.f : 8.f;
    skinBox(m, {latch - (half > 0 ? 0 : 1), 8, 15}, {latch + (half < 0 ? 0 : 1), 12, 16}, skin, size,
            {0, 0}, half);
    turn(m, "south", front);
}

void skull(BlockModel& m, const Json& s, const Json& entity, const ExtraSurface& texture) {
    auto skin = texture("entity/skeleton/skeleton");
    const int side = stateNumber(s, "facing_direction", 1);
    if (side >= 2) {
        skinBox(m, {4, 4, 0}, {12, 12, 8}, skin, {64, 32}, {0, 0});
        turn(m, "south", facing(s));
    } else {
        skinBox(m, {4, 0, 4}, {12, 8, 12}, skin, {64, 32}, {0, 0});
        float yaw = 22.5f * stateNumber(s, "ground_sign_direction");
        if (auto it = entity.find("Rotation"); it != entity.end() && it->is_number()) {
            yaw = std::fmod(it->get<float>(), 360.f);
        }
        applyTransform(m, transform(center, {0, -yaw, 0}));
    }
}

void decoratedPot(BlockModel& m, const Json& s, const Json& entity, const ExtraSurface& texture) {
    const auto clay = texture("blocks/decorated_pot_base");
    constexpr V3 lo{.0625f, 0, .0625f}, hi{.9375f, .75f, .9375f};
    const auto sherds = entity.find(entity.contains("sherds") ? "sherds" : "Sherds");
    constexpr std::array sides{4, 1, 0, 5};
    for (size_t i = 0; i < sides.size(); ++i) {
        std::string pattern = "decorated_pot_side";
        if (sherds != entity.end() && sherds->is_array() && i < sherds->size() &&
            (*sherds)[i].is_string()) {
            auto item = (*sherds)[i].get<std::string>();
            if (item.starts_with("minecraft:")) {
                item.erase(0, 10);
            }
            if (item.ends_with("_pottery_sherd") &&
                item.find_first_not_of("abcdefghijklmnopqrstuvwxyz_") == item.npos) {
                pattern = item.substr(0, item.size() - 5) + "pattern";
            } else if (!item.empty() && item != "brick") {
                note(m, "Unknown pottery sherd", "UNKNOWN_SHERD");
            }
        }
        mappedFace(m, lo, hi, sides[i], texture("blocks/" + pattern), {.0625f, 0}, {.875f, 1});
    }
    for (int side : {2, 3}) {
        mappedFace(m, lo, hi, side, clay, {0, 13 / 32.f}, {14 / 32.f, 14 / 32.f});
    }
    skinBox(m, {5, 12, 5}, {11, 13, 11}, clay, {32, 32}, {0, 5});
    skinBox(m, {4, 13, 4}, {12, 16, 12}, clay, {32, 32}, {0, 0});
    turn(m, "south",
         stateText(s, "cardinal_direction",
                   std::array{"south", "west", "north", "east"}[stateNumber(s, "direction") & 3]));
}

void flowerPot(BlockModel& m, const Json& entity, const ExtraSurface& texture, const BlockAssets& assets) {
    const auto clay = texture("blocks/flower_pot");
    constexpr V3 lo{5 / 16.f, 0, 5 / 16.f}, hi{11 / 16.f, 6 / 16.f, 11 / 16.f};
    for (int side = 0; side < 6; ++side) {
        auto mat = clay;
        mat.renderMethod = "alpha_test";
        mappedFace(m, lo, hi, side, mat, {5 / 16.f, side == 3 ? 5 / 16.f : 10 / 16.f}, {.375f, .375f});
    }
    mappedFace(m, {lo[0], .3125f, lo[2]}, {hi[0], .3125f, hi[2]}, 3, texture("blocks/dirt"),
               {.3125f, .3125f}, {.375f, .375f});
    std::string name;
    Json props = Json::object();
    if (auto plant = entity.find("PlantBlock"); plant != entity.end()) {
        name = stateText(*plant, "name");
        if (plant->contains("states") && plant->at("states").is_object()) {
            props = plant->at("states");
        }
    } else if (entity.contains("item")) {
        const std::map<int, std::string> legacy{
            {6, "sapling"},     {31, "fern"},           {32, "deadbush"},     {37, "dandelion"},
            {38, "red_flower"}, {39, "brown_mushroom"}, {40, "red_mushroom"}, {81, "cactus"}};
        if (auto item = legacy.find(stateNumber(entity, "item")); item != legacy.end()) {
            name = item->second;
            props["legacy_data"] = stateNumber(entity, "mData");
        } else {
            name = stateText(entity, "item");
        }
    }
    if (name.empty() || name == "minecraft:air" || name == "air") {
        return;
    }
    if (name == "minecraft:cactus" || name == "cactus") {
        Faces faces;
        faces.fill(texture("blocks/cactus_side"));
        faces[3] = texture("blocks/cactus_top");
        box(m, {.375f, .3125f, .375f}, {.625f, 1, .625f}, faces);
        return;
    }
    if (name == "minecraft:flower_pot" || name == "flower_pot") {
        note(m, "Invalid potted plant", "INVALID_PLANT");
        return;
    }
    if (name.starts_with("minecraft:")) {
        name.erase(0, 10);
    }
    if (name == "bamboo") {
        auto stem = texture("blocks/bamboo_stem");
        stem.renderMethod = "alpha_test";
        for (int face = 0; face < 6; ++face) {
            mappedFace(m, {.4375f, .3125f, .4375f}, {.5625f, 1, .5625f}, face, stem, {0, 0},
                       {.125f, face / 2 == 1 ? .125f : .6875f});
        }
        return;
    }
    if (name == "flowering_azalea" || name == "azalea") {
        const auto key = "blocks/potted_" + name + "_bush_";
        auto stem = texture(key + "plant");
        stem.renderMethod = "alpha_test";
        for (float angle : {45.f, -45.f}) {
            BlockModel branch;
            mappedFace(branch, {0, .3125f, .5f}, {1, 1.3125f, .5f}, 5, stem, {0, 0}, {1, 1});
            applyTransform(branch, transform(center, {0, angle, 0}));
            m.triangles.insert(m.triangles.end(), branch.triangles.begin(), branch.triangles.end());
        }
        for (int face = 0; face < 6; ++face) {
            auto leaf = texture(key + (face / 2 == 1 ? "top" : "side"));
            leaf.renderMethod = "alpha_test";
            mappedFace(m, {.25f, .5f, .25f}, {.75f, 1, .75f}, face, leaf, {.25f, .25f}, {.5f, .5f});
        }
        return;
    }
    auto plant = assets.resolve(name, props);
    applyTransform(plant, transform({.5f, 0, .5f}, {}, {0, .3125f, 0}, {.625f, .625f, .625f}));
    m.triangles.insert(m.triangles.end(), plant.triangles.begin(), plant.triangles.end());
    for (size_t i = 0; i < plant.diagnostics.size(); ++i) {
        note(m, "Potted " + name + ": " + plant.diagnostics[i], plant.codes[i]);
    }
}

const std::map<std::string, std::string> patterns{{"b", "base"},
                                                  {"bl", "square_bottom_left"},
                                                  {"br", "square_bottom_right"},
                                                  {"tl", "square_top_left"},
                                                  {"tr", "square_top_right"},
                                                  {"bs", "stripe_bottom"},
                                                  {"ts", "stripe_top"},
                                                  {"ls", "stripe_left"},
                                                  {"rs", "stripe_right"},
                                                  {"cs", "stripe_center"},
                                                  {"ms", "stripe_middle"},
                                                  {"drs", "stripe_downright"},
                                                  {"dls", "stripe_downleft"},
                                                  {"ss", "small_stripes"},
                                                  {"cr", "cross"},
                                                  {"sc", "straight_cross"},
                                                  {"bt", "triangle_bottom"},
                                                  {"tt", "triangle_top"},
                                                  {"bts", "triangles_bottom"},
                                                  {"tts", "triangles_top"},
                                                  {"ld", "diagonal_left"},
                                                  {"rd", "diagonal_right"},
                                                  {"lud", "diagonal_up_left"},
                                                  {"rud", "diagonal_up_right"},
                                                  {"mc", "circle"},
                                                  {"mr", "rhombus"},
                                                  {"vh", "half_vertical"},
                                                  {"hh", "half_horizontal"},
                                                  {"vhr", "half_vertical_right"},
                                                  {"hhb", "half_horizontal_bottom"},
                                                  {"bo", "border"},
                                                  {"cbo", "curly_border"},
                                                  {"cre", "creeper"},
                                                  {"gra", "gradient"},
                                                  {"gru", "gradient_up"},
                                                  {"bri", "bricks"},
                                                  {"sku", "skull"},
                                                  {"flo", "flower"},
                                                  {"moj", "mojang"},
                                                  {"glb", "globe"},
                                                  {"pig", "piglin"},
                                                  {"flw", "flow"},
                                                  {"gus", "guster"}};

void banner(BlockModel& m, const Json& s, const Json& entity, bool wall, const ExtraSurface& texture) {
    constexpr std::array<unsigned, 16> dyes{0x1d1d21, 0xb02e26, 0x5e7c16, 0x835432, 0x3c44aa, 0x8932b8,
                                            0x169c9c, 0x9d9d97, 0x474f52, 0xf38baa, 0x80c71f, 0xfed83d,
                                            0x3ab3da, 0xc74ebd, 0xf9801d, 0xf9fffe};
    const float y = wall ? .9375f : 1.9375f;
    const float z = wall ? .125f : .5f;
    Faces wood;
    wood.fill(texture("blocks/planks_spruce"));
    box(m, {0, y - .0625f, z - .0625f}, {1, y, z + .0625f}, wood);
    if (!wall) {
        box(m, {.45f, 0, z - .05f}, {.55f, y, z + .05f}, wood);
    }
    int depth = 0;
    auto layer = [&](const std::string& pattern, int color) {
        auto cloth = texture("entity/banner/banner_" + pattern);
        unsigned rgb = dyes[std::clamp(color, 0, 15)];
        cloth.tint = {float(rgb >> 16) / 255, float((rgb >> 8) & 255) / 255, float(rgb & 255) / 255, 1};
        cloth.renderMethod = "alpha_test";
        float offset = .006f * depth++;
        for (int side : {4, 5}) {
            float plane = z + .07f + (side == 5 ? offset : -offset - .02f);
            mappedFace(m, {0, y - 2, plane}, {1, y, plane}, side, cloth,
                       {(side == 5 ? 1.f : 22.f) / 64, 1 / 64.f}, {20 / 64.f, 40 / 64.f});
        }
    };
    if (stateNumber(entity, "Type") == 1) {
        layer("illager", 15);
    } else {
        layer("base", stateNumber(entity, "Base", 15));
        if (auto list = entity.find("Patterns"); list != entity.end() && list->is_array()) {
            for (const auto& item : *list) {
                auto pattern = patterns.find(stateText(item, "Pattern"));
                if (pattern == patterns.end() || depth > 16) {
                    note(m, "Unsupported banner pattern", "UNKNOWN_PATTERN");
                    continue;
                }
                layer(pattern->second, stateNumber(item, "Color", 15));
            }
        }
    }
    if (wall) {
        turn(m, "south", facing(s));
    } else {
        applyTransform(m,
                       transform(center, {0, -22.5f * (stateNumber(s, "ground_sign_direction") & 15), 0}));
    }
}
} // namespace

bool entityShape(BlockModel& m,
                 const std::string& name,
                 const Json& s,
                 const Json& entity,
                 const TextureFile& file,
                 const BlockAssets& assets) {
    auto texture = [&](const std::string& key) {
        BlockSurface surface;
        surface.texture = file("textures/" + key);
        if (surface.texture.empty()) {
            note(m, "Missing entity texture: " + key, "MISSING_TEXTURE");
        }
        return surface;
    };
    if (name == "chest" || name == "trapped_chest" || name == "ender_chest") {
        chest(m, name, s, entity, texture);
    } else if (name == "flower_pot") {
        flowerPot(m, entity, texture, assets);
    } else if (name == "decorated_pot") {
        decoratedPot(m, s, entity, texture);
    } else if (name == "wall_banner" || name == "standing_banner") {
        banner(m, s, entity, name == "wall_banner", texture);
    } else if (name == "skeleton_skull" || (name == "skull" && stateNumber(entity, "SkullType") == 0)) {
        skull(m, s, entity, texture);
    } else {
        return false;
    }
    return true;
}
} // namespace mp::blocks::detail
