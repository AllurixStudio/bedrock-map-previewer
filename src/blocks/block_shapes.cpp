#include "blocks/block_model_internal.hpp"
#include <map>
#include <set>
#include <string_view>

namespace mp::blocks::detail {
namespace {
bool oneOf(std::string_view id, std::initializer_list<std::string_view> choices) {
    return std::find(choices.begin(), choices.end(), id) != choices.end();
}

const Json* state(const Json& s, const std::string& key) {
    if (auto it = s.find(key); it != s.end()) {
        return &*it;
    }
    if (auto it = s.find("minecraft:" + key); it != s.end()) {
        return &*it;
    }
    return nullptr;
}

std::string text(const Json& s, const std::string& key, std::string fallback = {}) {
    auto v = state(s, key);
    return v && v->is_string() ? v->get<std::string>() : fallback;
}

int number(const Json& s, const std::string& key, int fallback = 0) {
    auto v = state(s, key);
    if (v && v->is_number_integer()) {
        return v->get<int>();
    }
    if (v && v->is_boolean()) {
        return v->get<bool>() ? 1 : 0;
    }
    return fallback;
}

bool foliage(const std::string& n) {
    return n.ends_with("_sapling") || n.ends_with("_tulip") ||
           oneOf(n, {"short_grass",    "seagrass",         "kelp",
                     "fern",           "deadbush",         "dandelion",
                     "torchflower",    "yellow_flower",    "poppy",
                     "blue_orchid",    "allium",           "azure_bluet",
                     "oxeye_daisy",    "cornflower",       "lily_of_the_valley",
                     "wither_rose",    "brown_mushroom",   "red_mushroom",
                     "crimson_fungus", "warped_fungus",    "crimson_roots",
                     "warped_roots",   "nether_sprouts",   "web",
                     "reeds",          "sweet_berry_bush", "hanging_roots",
                     "bamboo_sapling"});
}

void crossPlant(BlockModel& model, const BlockSurface& surface) {
    for (int diagonal = 0; diagonal < 2; ++diagonal) {
        constexpr float a = .14644661f, b = 1 - a;
        float z0 = diagonal ? a : b, z1 = diagonal ? b : a;
        std::array<BlockVertex, 4> v{
            {{a, 1, z0, 0, 0}, {a, 0, z0, 0, 1}, {b, 0, z1, 1, 1}, {b, 1, z1, 1, 0}}};
        for (int n = 1; n < 3; ++n) {
            model.triangles.push_back({{v[0], v[n], v[n + 1]}, surface, -1});
        }
    }
}

bool vanillaSolid(const std::string& n) {
    if (oneOf(n, {"bamboo_mosaic", "muddy_mangrove_roots", "infested_deepslate", "infested_cobblestone",
                  "infested_stone", "infested_chiseled_stone_bricks"})) {
        return true;
    }
    for (const auto s :
         {"_planks", "_ore",       "_block",  "_bricks", "_terracotta", "_concrete",   "_concrete_powder",
          "_wool",   "_sandstone", "_log",    "_wood",   "_stem",       "_hyphae",     "_leaves",
          "_ice",    "_basalt",    "_copper", "_glass",  "_nylium",     "_coral_block"}) {
        if (n.ends_with(s)) {
            return true;
        }
    }
    return oneOf(n, {"grass",
                     "dirt",
                     "dirt_with_roots",
                     "coarse_dirt",
                     "podzol",
                     "mycelium",
                     "cobblestone",
                     "mossy_cobblestone",
                     "sand",
                     "red_sand",
                     "gravel",
                     "stone",
                     "granite",
                     "andesite",
                     "diorite",
                     "bedrock",
                     "basalt",
                     "glass",
                     "ice",
                     "snow",
                     "clay",
                     "sandstone",
                     "netherrack",
                     "soul_sand",
                     "soul_soil",
                     "obsidian",
                     "crying_obsidian",
                     "end_stone",
                     "bookshelf",
                     "crafting_table",
                     "furnace",
                     "lit_furnace",
                     "blast_furnace",
                     "smoker",
                     "observer",
                     "dispenser",
                     "dropper",
                     "tnt",
                     "seaLantern",
                     "sea_lantern",
                     "azalea_leaves_flowered",
                     "quartz_pillar",
                     "smooth_quartz",
                     "polished_deepslate",
                     "spawner",
                     "copper_grate",
                     "glowstone",
                     "sponge",
                     "wet_sponge",
                     "mud",
                     "prismarine",
                     "dark_prismarine",
                     "blackstone",
                     "deepslate",
                     "cobbled_deepslate",
                     "calcite",
                     "tuff",
                     "smooth_stone",
                     "packed_mud",
                     "hardened_clay",
                     "mud_bricks",
                     "bricks",
                     "stonebrick",
                     "nether_brick",
                     "red_nether_brick",
                     "melon_block",
                     "pumpkin",
                     "carved_pumpkin",
                     "jack_o_lantern",
                     "brown_mushroom_block",
                     "red_mushroom_block",
                     "mushroom_stem",
                     "reinforced_deepslate",
                     "end_stone_bricks",
                     "resin_bricks",
                     "brick_block",
                     "end_bricks",
                     "loom",
                     "smithing_table",
                     "cartography_table",
                     "fletching_table",
                     "jukebox",
                     "noteblock",
                     "redstone_lamp",
                     "lit_redstone_lamp",
                     "target",
                     "beehive",
                     "bee_nest",
                     "crafter",
                     "chiseled_bookshelf",
                     "purpur_pillar",
                     "magma",
                     "shroomlight",
                     "slime",
                     "lodestone",
                     "respawn_anchor",
                     "ancient_debris",
                     "budding_amethyst",
                     "sculk"}) ||
           ((n.starts_with("polished_") || n.starts_with("chiseled_") || n.starts_with("cut_") ||
             n.starts_with("smooth_") || n.ends_with("_tiles") || n.ends_with("_froglight")) &&
            n.find("_slab") == n.npos && n.find("_stairs") == n.npos && n.find("_wall") == n.npos &&
            n.find("button") == n.npos && n.find("pressure_plate") == n.npos);
}
} // namespace

int stateNumber(const Json& s, const std::string& key, int fallback) {
    return number(s, key, fallback);
}

std::string stateText(const Json& s, const std::string& key, std::string fallback) {
    return text(s, key, std::move(fallback));
}

void turn(BlockModel& m, const std::string& from, const std::string& to) {
    // Positive yaw carries north to west, west to south, south to east and east to north
    static const std::map<std::string, int, std::less<>> order{
        {"north", 0}, {"west", 1}, {"south", 2}, {"east", 3}};
    auto a = order.find(from), b = order.find(to);
    if (a == order.end() || b == order.end() || a->second == b->second) {
        return;
    }
    applyTransform(m, transform({.5f, .5f, .5f}, {0, 90.f * ((b->second - a->second + 4) % 4), 0}));
}

std::string legacyName(std::string n, const Json& s) {
    if (n == "sea_lantern") {
        return "seaLantern";
    }
    if (n == "iron_chain") {
        return "chain";
    }
    if (n == "grass_block") {
        return "grass";
    }
    if (n == "grass_path" || n == "dirt_path") {
        return "grass_path";
    }
    if (n == "oak_door") {
        return "wooden_door";
    }
    if (n == "oak_trapdoor") {
        return "trapdoor";
    }
    if (n == "planks" || n == "wooden_slab" || n == "double_wooden_slab") {
        return text(s, "wood_type", "oak") + (n == "planks"        ? "_planks"
                                              : n == "wooden_slab" ? "_slab"
                                                                   : "_double_slab");
    }
    if (n == "log" || n == "leaves") {
        return text(s, n == "log" ? "old_log_type" : "old_leaf_type", "oak") +
               (n == "log" ? "_log" : "_leaves");
    }
    if (n == "log2" || n == "leaves2") {
        return text(s, n == "log2" ? "new_log_type" : "new_leaf_type", "acacia") +
               (n == "log2" ? "_log" : "_leaves");
    }
    if (n == "fence") {
        return text(s, "wood_type", "oak") + "_fence";
    }
    if (n == "sapling") {
        return text(s, "sapling_type", "oak") + "_sapling";
    }
    if (n == "wool" || n == "concrete" || n == "concrete_powder" || n == "carpet" || n == "stained_glass" ||
        n == "stained_glass_pane" || n == "stained_hardened_clay") {
        auto color = text(s, "color", "white");
        if (color == "silver") {
            color = "light_gray";
        }
        return color + "_" + (n == "stained_hardened_clay" ? "terracotta" : n);
    }
    if (n == "tallgrass") {
        return text(s, "tall_grass_type") == "fern" ? "fern" : "short_grass";
    }
    if (n == "stone" && state(s, "stone_type")) {
        auto type = text(s, "stone_type", "stone");
        if (type.ends_with("_smooth")) {
            return "polished_" + type.substr(0, type.size() - 7);
        }
        return type;
    }
    if (n == "stone_block_slab" || n == "double_stone_block_slab") {
        auto type = text(s, "stone_slab_type", "smooth_stone");
        if (type == "wood") {
            type = "petrified_oak";
        }
        return type + (n.starts_with("double_") ? "_double_slab" : "_slab");
    }
    return legacyDecorName(n, s);
}

std::string defaultMethod(const std::string& n) {
    if (n.find("glass") != n.npos || n == "ice" || n == "frosted_ice" || n == "water" ||
        n == "flowing_water") {
        return "blend";
    }
    if (foliage(n) || n.ends_with("_leaves") || n == "azalea_leaves_flowered" || n == "chain" ||
        n == "lantern" || n == "soul_lantern" || n.ends_with("_copper_lantern") || n == "copper_lantern" ||
        n.ends_with("coral_fan") || n.ends_with("coral_wall_fan") || n.ends_with("amethyst_bud") ||
        n == "amethyst_cluster" || n == "iron_bars" || n == "ladder" || n.ends_with("torch") ||
        n.ends_with("rail") || n.ends_with("_door") || n == "wooden_door" || n.ends_with("trapdoor") ||
        n == "vine" || n == "scaffolding" || n.ends_with("campfire") || n == "lever" || n == "frame" ||
        n == "glow_frame" || n == "brewing_stand" || n.ends_with("candle") || n == "tall_grass" ||
        n == "large_fern" || n == "sunflower" || n == "lilac" || n == "rose_bush" || n == "peony" ||
        n == "double_plant" || n == "waterlily" || n == "composter") {
        return "alpha_test";
    }
    return "opaque";
}

// Build the boundary of a 2x2x2 stair rather than overlapping half boxes. This keeps
// the riser/tread UVs continuous and removes faces inside the block for every corner shape.
static void stair(BlockModel& m, bool top, StairCorner corner, const Faces& faces) {
    using Cell = std::array<int, 3>;
    auto solid = [&](Cell c) {
        for (int n : c) {
            if (n < 0 || n > 1) {
                return false;
            }
        }
        if (c[1] == (top ? 1 : 0)) {
            return true;
        }
        switch (corner) {
        case StairCorner::OuterLeft:
            return c[0] == 1 && c[2] == 0;
        case StairCorner::OuterRight:
            return c[0] == 1 && c[2] == 1;
        case StairCorner::InnerLeft:
            return c[0] == 1 || c[2] == 0;
        case StairCorner::InnerRight:
            return c[0] == 1 || c[2] == 1;
        default:
            return c[0] == 1;
        }
    };
    for (int face = 0; face < 6; ++face) {
        const int axis = face / 2, u = (axis + 1) % 3, v = (axis + 2) % 3;
        for (int plane = 0; plane < 2; ++plane) {
            bool visible[2][2]{};
            for (int j = 0; j < 2; ++j) {
                for (int i = 0; i < 2; ++i) {
                    Cell c{};
                    c[axis] = plane;
                    c[u] = i;
                    c[v] = j;
                    Cell next = c;
                    next[axis] += face % 2 ? 1 : -1;
                    visible[j][i] = solid(c) && !solid(next);
                }
            }
            for (int j = 0; j < 2; ++j) {
                for (int i = 0; i < 2; ++i) {
                    if (!visible[j][i]) {
                        continue;
                    }
                    int width = (i == 0 && visible[j][1]) ? 2 : 1;
                    int height = (j == 0 && visible[1][i] && (width == 1 || visible[1][1])) ? 2 : 1;
                    for (int yy = j; yy < j + height; ++yy) {
                        for (int xx = i; xx < i + width; ++xx) {
                            visible[yy][xx] = false;
                        }
                    }
                    V3 lo{}, hi{};
                    lo[axis] = plane * .5f;
                    hi[axis] = (plane + 1) * .5f;
                    lo[u] = i * .5f;
                    hi[u] = (i + width) * .5f;
                    lo[v] = j * .5f;
                    hi[v] = (j + height) * .5f;
                    boxFace(m, lo, hi, face, faces[face]);
                }
            }
        }
    }
}

// Bedrock's lamp and hardware textures pack the side and end caps into distinct regions
// of one 16-pixel tile. Specify these in texels so higher-resolution packs remain aligned.
static void
texturedPart(BlockModel& model, V3 origin, V3 size, const Faces& faces, V2 side, V2 top, V2 bottom) {
    V3 lo{}, hi{};
    for (int i = 0; i < 3; ++i) {
        lo[i] = origin[i] / 16.f;
        hi[i] = (origin[i] + size[i]) / 16.f;
    }
    for (int f = 0; f < 6; ++f) {
        V2 uv = f == 2 ? bottom : f == 3 ? top : side;
        const float w = (f < 2 ? size[2] : size[0]) / 16.f;
        const float h = (f == 2 || f == 3 ? size[2] : size[1]) / 16.f;
        mappedFace(model, lo, hi, f, faces[f], {uv[0] / 16.f, uv[1] / 16.f}, {w, h});
    }
}

static void crossedStrip(
    BlockModel& model, float y0, float y1, const BlockSurface& surface, float yaw, V2 uv, V2 extent) {
    BlockModel strip;
    mappedFace(strip, {6.5f / 16, y0 / 16, .5f}, {9.5f / 16, y1 / 16, .5f}, 4, surface,
               {uv[0] / 16, uv[1] / 16}, {extent[0] / 16, extent[1] / 16});
    applyTransform(strip, transform({.5f, 0, .5f}, {0, yaw, 0}));
    model.triangles.insert(model.triangles.end(), strip.triangles.begin(), strip.triangles.end());
}

static void lantern(BlockModel& m, const Json& s, const Faces& faces) {
    bool hanging = number(s, "hanging") != 0;
    float lift = hanging ? 2.f : 0.f;
    texturedPart(m, {5, lift, 5}, {6, 7, 6}, faces, {0, 2}, {0, 9}, {0, 9});
    texturedPart(m, {6, lift + 7, 6}, {4, 2, 4}, faces, {1, 0}, {1, 10}, {1, 10});
    crossedStrip(m, lift + 9, hanging ? 16.f : 11.f, faces[4], 45, {11, hanging ? 0.f : 10.f},
                 {3, hanging ? 6.f : 2.f});
    crossedStrip(m, lift + 9, hanging ? 16.f : 11.f, faces[4], -45, {11, hanging ? 6.f : 10.f},
                 {3, hanging ? 6.f : 2.f});
}

static void bell(BlockModel& m, const Json& s, const Faces& faces) {
    auto attach = text(s, "attachment", "standing");
    float bottom = attach == "standing" ? 1.f : 4.f;
    Faces lip, body, wood, stone;
    lip.fill(faces[4]);
    body.fill(faces[4]);
    wood.fill(faces[1]);
    stone.fill(faces[0]);
    lip[2] = lip[3] = faces[2];
    body[2] = body[3] = faces[3];
    texturedPart(m, {4, bottom, 4}, {8, 2, 8}, lip, {0, 7}, {0, 0}, {0, 0});
    texturedPart(m, {5, bottom + 2, 5}, {6, 7, 6}, body, {1, 0}, {1, 1}, {1, 1});
    if (attach == "standing") {
        box(m, {2 / 16.f, 10 / 16.f, 7 / 16.f}, {14 / 16.f, 12 / 16.f, 9 / 16.f}, wood);
        for (float x : {0.f, 14 / 16.f}) {
            box(m, {x, 0, 6 / 16.f}, {x + 2 / 16.f, 13 / 16.f, 10 / 16.f}, stone);
        }
    } else if (attach == "hanging") {
        box(m, {7 / 16.f, 13 / 16.f, 7 / 16.f}, {9 / 16.f, 1, 9 / 16.f}, wood);
    } else if (attach == "side" || attach == "multiple") {
        box(m, {7 / 16.f, 13 / 16.f, 0}, {9 / 16.f, 15 / 16.f, attach == "side" ? 13 / 16.f : 1.f}, wood);
    } else {
        note(m, "Unknown bell attachment: " + attach, "UNKNOWN_STATE");
    }
    applyTransform(m, transform({.5f, .5f, .5f}, {0, -90.f * number(s, "direction"), 0}));
}

void vanillaShape(BlockModel& m,
                  const std::string& n,
                  const Json& s,
                  const Faces& faces,
                  std::uint8_t neighbours,
                  StairCorner corner,
                  const ExtraSurface& extra,
                  const Json& entity) {
    const V3 center{.5f, .5f, .5f};
    const bool top =
        text(s, "vertical_half") == "top" || number(s, "top_slot_bit") || number(s, "upside_down_bit");
    if (decorativeShape(m, n, s, faces) || furnitureShape(m, n, s, faces, extra, entity)) {
        return;
    }
    if (n == "lantern" || n == "soul_lantern" || n == "copper_lantern" || n.ends_with("_copper_lantern")) {
        lantern(m, s, faces);
    } else if (n == "end_rod") {
        texturedPart(m, {6, 0, 6}, {4, 1, 4}, faces, {2, 2}, {2, 2}, {2, 2});
        texturedPart(m, {7, 1, 7}, {2, 15, 2}, faces, {0, 0}, {2, 0}, {2, 0});
        constexpr V3 direction[6] = {{180, 0, 0}, {0, 0, 0},  {-90, 0, 0},
                                     {90, 0, 0},  {0, 0, 90}, {0, 0, -90}};
        applyTransform(m, transform(center, direction[std::clamp(number(s, "facing_direction", 1), 0, 5)]));
    } else if (n == "chain") {
        crossedStrip(m, 0, 16, faces[4], 45, {0, 0}, {3, 16});
        crossedStrip(m, 0, 16, faces[2], -45, {0, 0}, {3, 16});
        auto axis = text(s, "pillar_axis", "y");
        if (axis == "x") {
            applyTransform(m, transform(center, {0, 0, 90}));
        }
        if (axis == "z") {
            applyTransform(m, transform(center, {90, 0, 0}));
        }
    } else if (n == "bell") {
        bell(m, s, faces);
    } else if (n.ends_with("_slab") && n.find("double") == n.npos) {
        box(m, {0, top ? .5f : 0, 0}, {1, top ? 1.f : .5f, 1}, faces);
    } else if (n.ends_with("_stairs")) {
        // Base state 0 rises towards +X; other directions are west, south, north.
        const int direction = std::clamp(number(s, "weirdo_direction"), 0, 3);
        m.stairDirection = direction;
        m.stairTop = top;
        stair(m, top, corner, faces);
        constexpr float yaw[4] = {0, 180, -90, 90};
        applyTransform(m, transform(center, {0, yaw[direction], 0}));
    } else if (n.ends_with("_carpet") || n == "moss_carpet" || n == "pale_moss_carpet") {
        box(m, {0, 0, 0}, {1, 1 / 16.f, 1}, faces);
    } else if (n == "snow_layer") {
        box(m, {0, 0, 0}, {1, (std::clamp(number(s, "height"), 0, 7) + 1) / 8.f, 1}, faces);
    } else if (n.ends_with("_pressure_plate")) {
        box(m, {1 / 16.f, 0, 1 / 16.f},
            {15 / 16.f, number(s, "redstone_signal") ? .5f / 16 : 1 / 16.f, 15 / 16.f}, faces);
    } else if (n == "farmland" || n == "grass_path") {
        box(m, {0, 0, 0}, {1, 15 / 16.f, 1}, faces);
    } else if (n == "cactus") {
        box(m, {1 / 16.f, 0, 1 / 16.f}, {15 / 16.f, 1, 15 / 16.f}, faces);
    } else if (n == "water" || n == "flowing_water" || n == "lava" || n == "flowing_lava") {
        auto depth = number(s, "liquid_depth");
        m.fluidHeight = depth >= 8 ? 1.f : (8 - std::clamp(depth, 0, 7)) / 9.f;
        m.fluidGroup = n.ends_with("water") ? "water" : "lava";
        box(m, {0, 0, 0}, {1, m.fluidHeight, 1}, faces);
    } else if (n == "seagrass") {
        // Vanilla uses different face slots for short, lower and upper sprites.
        const auto type = text(s, "sea_grass_type", "default");
        crossPlant(m, faces[type == "double_bot" ? 2 : type == "double_top" ? 4 : 3]);
    } else if (n == "kelp") {
        // The atlas stores mature stem segments separately from growing tips.
        crossPlant(m, faces[number(s, "kelp_age", 25) == 25 ? 4 : 1]);
    } else if (foliage(n)) {
        crossPlant(m, faces[4]);
    } else if (n.ends_with("_wall")) {
        m.connectionGroup = "wall";
        if (number(s, "wall_post_bit", 1)) {
            box(m, {.25f, 0, .25f}, {.75f, 1, .75f}, faces);
        }
        for (int i : {0, 1, 4, 5}) {
            auto connection = text(s, std::string("wall_connection_type_") + faceNames[i],
                                   (neighbours & (1u << (i < 2 ? i : i - 2))) ? "short" : "none");
            if (connection == "none") {
                continue;
            }
            V3 lo{5 / 16.f, 0, 5 / 16.f}, hi{11 / 16.f, connection == "tall" ? 1.f : 13 / 16.f, 11 / 16.f};
            if (i == 0) {
                lo[0] = 0;
            }
            if (i == 1) {
                hi[0] = 1;
            }
            if (i == 4) {
                lo[2] = 0;
            }
            if (i == 5) {
                hi[2] = 1;
            }
            box(m, lo, hi, faces);
        }
    } else if (n.ends_with("_fence") || n == "nether_brick_fence") {
        m.connectionGroup = n == "nether_brick_fence" ? "nether_fence" : "wood_fence";
        box(m, {.375f, 0, .375f}, {.625f, 1, .625f}, faces);
        for (int k = 0; k < 4; ++k) {
            if (neighbours & (1u << k)) {
                int axis = k / 2 == 0 ? 0 : 2;
                for (float h : {.375f, .75f}) {
                    V3 lo{7 / 16.f, h, 7 / 16.f}, hi{9 / 16.f, h + 3 / 16.f, 9 / 16.f};
                    if (k % 2 == 0) {
                        lo[axis] = 0;
                        hi[axis] = .375f;
                    } else {
                        lo[axis] = .625f;
                        hi[axis] = 1;
                    }
                    box(m, lo, hi, faces);
                }
            }
        }
    } else if (n.ends_with("_pane") || n == "iron_bars") {
        m.connectionGroup = "pane";
        box(m, {7 / 16.f, 0, 7 / 16.f}, {9 / 16.f, 1, 9 / 16.f}, faces);
        for (int k = 0; k < 4; ++k) {
            if (neighbours & (1u << k)) {
                int axis = k < 2 ? 0 : 2;
                V3 lo{7 / 16.f, 0, 7 / 16.f}, hi{9 / 16.f, 1, 9 / 16.f};
                if (k % 2 == 0) {
                    lo[axis] = 0;
                    hi[axis] = 7 / 16.f;
                } else {
                    lo[axis] = 9 / 16.f;
                    hi[axis] = 1;
                }
                box(m, lo, hi, faces);
            }
        }
    } else if (n == "ladder") {
        // A ladder facing north hangs on the wall south of it
        box(m, {0, 0, 0}, {1, 1, 1 / 32.f}, faces);
        constexpr const char* backs[6] = {"south", "south", "south", "north", "east", "west"};
        turn(m, "north", backs[std::clamp(number(s, "facing_direction", 2), 0, 5)]);
    } else {
        box(m, {0, 0, 0}, {1, 1, 1}, faces);
        if (!vanillaSolid(n) && !n.ends_with("_double_slab")) {
            note(m, "Unverified vanilla shape: using registered textures on a cube", "UNVERIFIED_SHAPE");
        }
        m.occludes = vanillaSolid(n) || n.ends_with("_double_slab");
        auto axis = text(s, "pillar_axis", "y");
        if (axis == "x") {
            applyTransform(m, transform(center, {0, 0, 90}));
        }
        if (axis == "z") {
            applyTransform(m, transform(center, {90, 0, 0}));
        }
        if (n.find("furnace") != n.npos || n == "smoker" || n == "lit_smoker" || n == "dispenser" ||
            n == "dropper") {
            auto cardinal = text(s, "cardinal_direction", "");
            constexpr float fromSouth[] = {0, 0, 180, 0, -90, 90};
            float ry = cardinal == "east"    ? 90.f
                       : cardinal == "west"  ? -90.f
                       : cardinal == "north" ? 180.f
                       : cardinal == "south"
                           ? 0.f
                           : fromSouth[std::clamp(number(s, "facing_direction", 3), 0, 5)];
            applyTransform(m, transform(center, {0, ry, 0}));
        }
    }
}
} // namespace mp::blocks::detail
