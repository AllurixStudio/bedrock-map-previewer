#include "blocks/block_model_internal.hpp"
#include <map>

// Hard-coded household blocks. Measurements follow the vanilla block models in sixteenths of a block;
// orientation tables follow the Bedrock state encodings (cross-checked with PocketMine-MP's block
// serializers).
namespace mp::blocks::detail {
namespace {
constexpr V3 center{.5f, .5f, .5f};
// Counterclockwise seen from above, the same order as positive yaw in turn()
constexpr std::array<const char*, 4> ring{"north", "west", "south", "east"};
// Integer direction values in Bedrock differ between these three families.
constexpr std::array<const char*, 4> legacyHorizontal{"south", "west", "north", "east"};
constexpr std::array<const char*, 4> doorFacing{"east", "south", "west", "north"};
constexpr std::array<const char*, 4> trapdoorFacing{"east", "west", "south", "north"};

// Index of a horizontal side in ring, or -1
int sideIndex(const std::string& side) {
    for (int i = 0; i < 4; ++i) {
        if (side == ring[i]) {
            return i;
        }
    }
    return -1;
}

// The horizontal side across the block
std::string opposite(const std::string& side) {
    int i = sideIndex(side);
    return i < 0 ? side : ring[(i + 2) % 4];
}

// A horizontal side rotated a quarter turn, clockwise or counterclockwise seen from above
std::string quarter(const std::string& side, bool clockwise) {
    int i = sideIndex(side);
    return i < 0 ? side : ring[(i + (clockwise ? 3 : 1)) % 4];
}

// Box in sixteenths of a block
void part(BlockModel& m, V3 lo, V3 hi, const Faces& faces) {
    box(m, {lo[0] / 16, lo[1] / 16, lo[2] / 16}, {hi[0] / 16, hi[1] / 16, hi[2] / 16}, faces);
}

// Six faces with one surface
Faces uniform(const BlockSurface& surface) {
    Faces faces;
    faces.fill(surface);
    return faces;
}

// Horizontal facing: minecraft:cardinal_direction wins over a legacy integer `direction`
std::string horizontal(const Json& s, const std::array<const char*, 4>& legacy, int fallback = 0) {
    auto cardinal = stateText(s, "cardinal_direction");
    if (sideIndex(cardinal) >= 0) {
        return cardinal;
    }
    return legacy[std::clamp(stateNumber(s, "direction", fallback), 0, 3)];
}

// Six-way facing_direction as a side name; newer blocks store it as a string
std::string facing6(const Json& s, int fallback) {
    auto named = stateText(s, "facing_direction");
    if (!named.empty()) {
        return named;
    }
    constexpr std::array<const char*, 6> names{"down", "up", "north", "south", "west", "east"};
    return names[std::clamp(stateNumber(s, "facing_direction", fallback), 0, 5)];
}

// Two triangles through four corners with explicit texture coordinates
void quadFace(BlockModel& m, const BlockSurface& surface, std::array<V3, 4> p, std::array<V2, 4> uv) {
    std::array<BlockVertex, 4> v;
    for (int i = 0; i < 4; ++i) {
        v[i] = {p[i][0], p[i][1], p[i][2], uv[i][0], uv[i][1]};
    }
    m.triangles.push_back({{v[0], v[1], v[2]}, surface, -1});
    m.triangles.push_back({{v[0], v[2], v[3]}, surface, -1});
}

// Two diagonal planes through the block, as used by plants and fire
void crossed(BlockModel& m, const BlockSurface& surface) {
    constexpr float a = .14644661f, b = 1 - a;
    quadFace(m, surface, {{{a, 1, a}, {a, 0, a}, {b, 0, b}, {b, 1, b}}},
             {{{0, 0}, {0, 1}, {1, 1}, {1, 0}}});
    quadFace(m, surface, {{{a, 1, b}, {a, 0, b}, {b, 0, a}, {b, 1, a}}},
             {{{0, 0}, {0, 1}, {1, 1}, {1, 0}}});
}

// Thin stick whose sides sample a texel column starting at uv (torches, lever handles, candles)
void stick(BlockModel& m, const BlockSurface& surface, V3 lo, V3 hi, V2 uv) {
    const float w = (hi[0] - lo[0]) / 16, h = (hi[1] - lo[1]) / 16;
    for (int f = 0; f < 6; ++f) {
        const bool cap = f == 2 || f == 3;
        V2 origin{uv[0] / 16, (f == 2 ? uv[1] + h * 16 - w * 16 : uv[1]) / 16};
        mappedFace(m, {lo[0] / 16, lo[1] / 16, lo[2] / 16}, {hi[0] / 16, hi[1] / 16, hi[2] / 16}, f,
                   surface, origin, {w, cap ? w : h});
    }
}

// Append another model's triangles
void merge(BlockModel& m, const BlockModel& other) {
    m.triangles.insert(m.triangles.end(), other.triangles.begin(), other.triangles.end());
}

void door(BlockModel& m, const Json& s, const Faces& faces) {
    // blocks.json assigns the lower texture to up/down and the upper texture to the sides
    const bool upper = stateNumber(s, "upper_block_bit") != 0;
    part(m, {0, 0, 0}, {16, 16, 3}, uniform(upper ? faces[4] : faces[3]));
    const auto facing = horizontal(s, doorFacing);
    const bool open = stateNumber(s, "open_bit") != 0, right = stateNumber(s, "door_hinge_bit") != 0;
    // Closed doors sit on the side the player stood on; open doors swing a quarter turn around the hinge
    turn(m, "north", opposite(open ? quarter(facing, !right) : facing));
}

// Trapdoor: a 3/16 slab on the bottom, top or hinged side
void trapdoor(BlockModel& m, const Json& s, const Faces& faces) {
    if (stateNumber(s, "open_bit")) {
        part(m, {0, 0, 0}, {16, 16, 3}, faces);
        turn(m, "north", opposite(horizontal(s, trapdoorFacing)));
    } else if (stateNumber(s, "upside_down_bit")) {
        part(m, {0, 13, 0}, {16, 16, 16}, faces);
    } else {
        part(m, {0, 0, 0}, {16, 3, 16}, faces);
    }
}

// Fence gate: two posts with closed rails, or rails swung open toward the south side
void fenceGate(BlockModel& m, const Json& s, const Faces& faces) {
    const float drop = stateNumber(s, "in_wall_bit") ? 3.f : 0.f;
    auto add = [&](V3 lo, V3 hi) {
        lo[1] -= drop;
        hi[1] -= drop;
        part(m, lo, hi, faces);
    };
    add({0, 5, 7}, {2, 16, 9});
    add({14, 5, 7}, {16, 16, 9});
    if (stateNumber(s, "open_bit")) {
        add({0, 6, 13}, {2, 15, 15});
        add({14, 6, 13}, {16, 15, 15});
        add({0, 6, 9}, {2, 9, 13});
        add({0, 12, 9}, {2, 15, 13});
        add({14, 6, 9}, {16, 9, 13});
        add({14, 12, 9}, {16, 15, 13});
    } else {
        add({6, 6, 7}, {8, 15, 9});
        add({8, 6, 7}, {10, 15, 9});
        add({2, 6, 7}, {6, 9, 9});
        add({2, 12, 7}, {6, 15, 9});
        add({10, 6, 7}, {14, 9, 9});
        add({10, 12, 7}, {14, 15, 9});
    }
    turn(m, "south", horizontal(s, legacyHorizontal));
}

void bed(BlockModel& m, const Json& s, const Faces& faces, const ExtraSurface& extra) {
    const std::string piece = stateNumber(s, "head_piece_bit") ? "head" : "feet";
    auto texture = [&](const char* side) {
        return extra ? extra("textures/blocks/bed_" + piece + "_" + side) : faces[3];
    };
    const auto top = texture("top"), side = texture("side"), end = texture("end");
    // Base orientation: the pillow points east, as in the legacy top texture
    const V3 lo{0, 0, 0}, hi{1, 9 / 16.f, 1};
    boxFace(m, lo, hi, 3, top);
    boxFace(m, lo, hi, 2, faces[2]);
    boxFace(m, lo, hi, 5, side);
    mappedFace(m, lo, hi, 4, side, {1, 7 / 16.f}, {-1, 9 / 16.f});
    boxFace(m, lo, hi, 1, piece == "head" ? end : side);
    boxFace(m, lo, hi, 0, piece == "head" ? side : end);
    turn(m, "east", horizontal(s, legacyHorizontal));
    approximate(m, "Bed colour is block entity data; drawn with the red legacy bed textures");
}

void torch(BlockModel& m, const Json& s, const Faces& faces) {
    stick(m, faces[3], {7, 0, 7}, {9, 10, 9}, {7, 6});
    const auto facing = stateText(s, "torch_facing_direction", "top");
    if (sideIndex(facing) < 0) {
        return;
    }
    // A wall torch leans 22.5 degrees away from the block it is attached to
    applyTransform(m, transform({0, 0, 0}, {0, 0, 0}, {-.5f, 3.5f / 16, 0}));
    applyTransform(m, transform({0, 3.5f / 16, .5f}, {0, 0, -22.5f}));
    // torch_facing_direction names the side of the supporting block, so the west-wall base model turns to
    // it
    turn(m, "west", facing);
}

void barrel(BlockModel& m, const Json& s, const Faces& faces) {
    // blocks.json puts the lid on the north face
    box(m, {0, 0, 0}, {1, 1, 1}, faces);
    m.occludes = true;
    const auto facing = facing6(s, 1);
    if (facing == "up") {
        applyTransform(m, transform(center, {90, 0, 0}));
    } else if (facing == "down") {
        applyTransform(m, transform(center, {-90, 0, 0}));
    } else {
        turn(m, "north", facing);
    }
}

// Button: a 6x4 pad on the face it is attached to, thinner while pressed
void button(BlockModel& m, const Json& s, const Faces& faces) {
    const float depth = stateNumber(s, "button_pressed_bit") ? 1.f : 2.f;
    const auto facing = facing6(s, 1);
    if (facing == "up") {
        part(m, {5, 0, 6}, {11, depth, 10}, faces);
    } else if (facing == "down") {
        part(m, {5, 16 - depth, 6}, {11, 16, 10}, faces);
    } else {
        part(m, {5, 6, 0}, {11, 10, depth}, faces);
        turn(m, "north", opposite(facing));
    }
}

void lever(BlockModel& m, const Json& s, const Faces& faces) {
    // blocks.json gives the cobblestone base texture to the east face
    part(m, {5, 0, 4}, {11, 3, 12}, uniform(faces[1]));
    BlockModel handle;
    stick(handle, faces[3], {7, 1, 7}, {9, 11, 9}, {7, 6});
    applyTransform(handle,
                   transform({.5f, 1 / 16.f, .5f}, {stateNumber(s, "open_bit") ? -45.f : 45.f, 0, 0}));
    merge(m, handle);
    const auto direction = stateText(s, "lever_direction", "up_north_south");
    if (direction.starts_with("down")) {
        applyTransform(m, transform(center, {180, 0, 0}));
    } else if (!direction.starts_with("up")) {
        applyTransform(m, transform(center, {90, 0, 0}));
        turn(m, "north", opposite(direction));
    }
    if (direction.ends_with("east_west")) {
        turn(m, "north", "west");
    }
}

// Lectern: a base, a post and a tilted desk facing the player who placed it
void lectern(
    BlockModel& m, const Json& s, const Faces& faces, const Json& entity, const ExtraSurface& extra) {
    part(m, {0, 0, 0}, {16, 2, 16}, uniform(faces[1]));
    Faces post = uniform(faces[5]);
    post[4] = faces[4];
    post[5] = faces[2];
    part(m, {4, 2, 4}, {12, 13, 12}, post);
    BlockModel desk;
    Faces board = uniform(faces[5]);
    board[3] = faces[3];
    board[2] = faces[1];
    part(desk, {0, 11, 0}, {16, 15, 16}, board);
    part(desk, {1, 15, 0}, {15, 16, 1}, uniform(faces[1]));
    if ((stateNumber(entity, "hasBook") || stateNumber(s, "has_book_bit")) && extra) {
        auto pages = extra("textures/blocks/quartz_block_top");
        for (float side : {-1.f, 1.f}) {
            BlockModel leaf;
            const float x = side < 0 ? 2.f : 8.f;
            part(leaf, {x, 15, 3}, {x + 6, 15.5f, 12}, uniform(faces[4]));
            part(leaf, {x + .25f, 15.5f, 3.25f}, {x + 5.75f, 16, 11.75f}, uniform(pages));
            applyTransform(leaf, transform({.5f, 15 / 16.f, .5f}, {0, 0, side * 9}));
            merge(desk, leaf);
        }
    }
    applyTransform(desk, transform({.5f, 13 / 16.f, .5f}, {-22.5f, 0, 0}));
    merge(m, desk);
    turn(m, "north", horizontal(s, legacyHorizontal));
}

// Campfire: four crossed logs on a bed of ash, with flames while lit
void campfire(BlockModel& m, const Json& s, const Faces& faces) {
    const bool out = stateNumber(s, "extinguished") != 0;
    auto bark = faces[2];
    auto embers = out ? bark : faces[0];
    embers.firstFrame = true;
    for (int tier = 0; tier < 2; ++tier) {
        BlockModel logs;
        const float y = 3.f * tier / 16;
        for (float z : {1 / 16.f, 11 / 16.f}) {
            V3 lo{0, y, z}, hi{1, y + .25f, z + .25f};
            for (int face = 0; face < 6; ++face) {
                const bool end = face < 2;
                const bool inner = face == (z < .5f ? 5 : 4);
                const float offset = end ? .25f : face == 3 ? 0.f : inner ? .5f : .75f;
                mappedFace(logs, lo, hi, face, inner || (!tier && face == 3) ? embers : bark, {0, offset},
                           {end ? .25f : 1.f, .25f});
            }
        }
        if (tier == 1) {
            turn(logs, "south", "east");
        }
        merge(m, logs);
    }
    mappedFace(m, {0, .0625f, .3125f}, {1, .0625f, .6875f}, 3, embers, {0, .5f}, {1, .375f});
    if (!out) {
        auto flame = faces[3];
        flame.firstFrame = true;
        flame.renderMethod = "alpha_test";
        crossed(m, flame);
    }
    turn(m, "south", horizontal(s, legacyHorizontal));
}

void rail(BlockModel& m, const std::string& n, const Json& s, const Faces& faces) {
    const int direction = std::clamp(stateNumber(s, "rail_direction"), 0, 9);
    const bool plain = n == "rail";
    const auto& straight = !plain && stateNumber(s, "rail_data_bit") ? faces[3] : faces[4];
    constexpr float h = 1 / 16.f;
    const std::array<V2, 4> uv{{{0, 0}, {0, 1}, {1, 1}, {1, 0}}};
    if (plain && direction >= 6) {
        // The curved texture joins south and east
        quadFace(m, faces[3], {{{0, h, 0}, {0, h, 1}, {1, h, 1}, {1, h, 0}}}, uv);
        if (direction == 7) {
            turn(m, "east", "south");
        } else if (direction == 8) {
            turn(m, "east", "west");
        } else if (direction == 9) {
            turn(m, "south", "east");
        }
    } else if (direction >= 2 && direction <= 5) {
        quadFace(m, straight, {{{0, 1 + h, 0}, {0, h, 1}, {1, h, 1}, {1, 1 + h, 0}}}, uv);
        constexpr std::array<const char*, 4> rises{"east", "west", "north", "south"};
        turn(m, "north", rises[direction - 2]);
    } else {
        quadFace(m, straight, {{{0, h, 0}, {0, h, 1}, {1, h, 1}, {1, h, 0}}}, uv);
        if (direction == 1) {
            turn(m, "north", "west");
        }
    }
}

void anvil(BlockModel& m, const Json& s, const Faces& faces, const ExtraSurface& extra) {
    const auto base = uniform(faces[0]);
    auto top = base;
    top[3] = faces[3];
    static const std::map<std::string, int, std::less<>> damage{{"slightly_damaged", 1},
                                                                {"very_damaged", 2}};
    if (auto it = damage.find(stateText(s, "damage")); it != damage.end() && extra) {
        top[3] = extra("textures/blocks/anvil_top_damaged_" + std::to_string(it->second));
    }
    part(m, {2, 0, 2}, {14, 4, 14}, base);
    part(m, {4, 4, 3}, {12, 5, 13}, base);
    part(m, {6, 5, 4}, {10, 10, 12}, base);
    part(m, {3, 10, 0}, {13, 16, 16}, top);
    // The anvil is narrow along the axis the player faced when placing it
    if (auto facing = horizontal(s, legacyHorizontal); facing == "east" || facing == "west") {
        turn(m, "north", "west");
    }
}

void cauldron(BlockModel& m,
              const Json& s,
              const Faces& faces,
              const Json& entity,
              const ExtraSurface& extra,
              bool lava) {
    // blocks.json: north = outer side, south = inner side, west = liquid
    auto wall = [&](int inner) {
        Faces f = uniform(faces[4]);
        f[3] = faces[3];
        f[2] = faces[2];
        f[inner] = faces[5];
        return f;
    };
    part(m, {0, 3, 0}, {2, 16, 16}, wall(1));
    part(m, {14, 3, 0}, {16, 16, 16}, wall(0));
    part(m, {2, 3, 0}, {14, 16, 2}, wall(5));
    part(m, {2, 3, 14}, {14, 16, 16}, wall(4));
    auto floor = wall(3);
    part(m, {2, 3, 2}, {14, 4, 14}, floor);
    for (float x : {0.f, 12.f}) {
        for (float z : {0.f, 12.f}) {
            part(m, {x, 0, z}, {x + 4, 3, z + 4}, wall(2));
        }
    }
    const int level = std::clamp(stateNumber(s, "fill_level", lava ? 6 : 0), 0, 6);
    if (level > 0) {
        const float y = (6.f + 1.5f * level) / 16;
        const auto kind = stateText(s, "cauldron_liquid", lava ? "lava" : "water");
        auto liquid = faces[0];
        if (kind == "water") {
            const unsigned color = stateNumber(entity, "CustomColor", 0x3f76e4);
            liquid.tint = {float((color >> 16) & 255) / 255, float((color >> 8) & 255) / 255,
                           float(color & 255) / 255, 1};
        } else if (extra) {
            liquid = extra(kind == "lava" ? "textures/blocks/lava_still" : "textures/blocks/powder_snow");
        }
        liquid.firstFrame = true;
        quadFace(m, liquid, {{{.125f, y, .125f}, {.125f, y, .875f}, {.875f, y, .875f}, {.875f, y, .125f}}},
                 {{{.125f, .125f}, {.125f, .875f}, {.875f, .875f}, {.875f, .125f}}});
    }
}

// Item frame: a thin board on the face it is attached to
void frame(BlockModel& m, const Json& s, const Faces& faces) {
    part(m, {2, 2, 0}, {14, 14, 1}, uniform(faces[4]));
    const auto facing = facing6(s, 2);
    if (facing == "up") {
        applyTransform(m, transform(center, {-90, 0, 0}));
    } else if (facing == "down") {
        applyTransform(m, transform(center, {90, 0, 0}));
    } else {
        turn(m, "north", opposite(facing));
    }
    approximate(m, "Item frame contents are block entity data and are not drawn");
}

void candles(
    BlockModel& m, const std::string& name, const Json& s, const Faces& faces, const ExtraSurface& extra) {
    // Positions of one to four candles, with their heights in texels
    static const std::array<std::array<std::array<float, 3>, 4>, 4> spots{{
        {{{7, 7, 6}}},
        {{{5, 7, 6}, {9, 6, 5}}},
        {{{7, 9, 6}, {5, 7, 5}, {8, 5, 4}}},
        {{{8, 9, 6}, {5, 8, 5}, {9, 5, 4}, {6, 5, 3}}},
    }};
    const int count = std::clamp(stateNumber(s, "candles"), 0, 3);
    const bool lit = stateNumber(s, "lit") != 0;
    auto wax = extra ? extra("textures/blocks/candles/" + name + (lit ? "_lit" : "")) : faces[3];
    wax.renderMethod = "alpha_test";
    for (int i = 0; i <= count; ++i) {
        const auto [x, z, h] = spots[count][i];
        stick(m, wax, {x, 0, z}, {x + 2, h, z + 2}, {0, 8});
        stick(m, wax, {x + .75f, h, z + .75f}, {x + 1.25f, h + 1, z + 1.25f}, {0, 5});
        if (lit) {
            BlockSurface fire;
            fire.tint = {1, .53f, .08f, 1};
            part(m, {x + .45f, h + 1, z + .45f}, {x + 1.55f, h + 2.35f, z + 1.55f}, uniform(fire));
            fire.tint = {1, .92f, .53f, 1};
            part(m, {x + .68f, h + 2.35f, z + .68f}, {x + 1.32f, h + 3, z + 1.32f}, uniform(fire));
        }
    }
}

// Hopper: a bowl over a narrow body with a spout down or toward one side
void hopper(BlockModel& m, const Json& s, const Faces& faces) {
    auto rim = uniform(faces[4]);
    rim[3] = faces[3];
    auto floor = uniform(faces[4]);
    floor[3] = faces[2];
    part(m, {0, 10, 0}, {16, 11, 16}, floor);
    part(m, {0, 11, 0}, {2, 16, 16}, rim);
    part(m, {14, 11, 0}, {16, 16, 16}, rim);
    part(m, {2, 11, 0}, {14, 16, 2}, rim);
    part(m, {2, 11, 14}, {14, 16, 16}, rim);
    part(m, {4, 4, 4}, {12, 10, 12}, uniform(faces[4]));
    const auto facing = facing6(s, 0);
    if (sideIndex(facing) < 0) {
        part(m, {6, 0, 6}, {10, 4, 10}, uniform(faces[4]));
    } else {
        BlockModel spout;
        part(spout, {6, 4, 0}, {10, 8, 4}, uniform(faces[4]));
        turn(spout, "north", facing);
        merge(m, spout);
    }
}

void pumpkin(BlockModel& m, const Json& s, const Faces& faces) {
    // blocks.json puts the carved face on the south side; the state names the side it faces
    box(m, {0, 0, 0}, {1, 1, 1}, faces);
    m.occludes = true;
    turn(m, "south", horizontal(s, legacyHorizontal));
}

void lilyPad(BlockModel& m, const Faces& faces) {
    // One flat quad just above the block below, as in the vanilla model
    constexpr float y = .25f / 16;
    quadFace(m, faces[3], {{{0, y, 0}, {0, y, 1}, {1, y, 1}, {1, y, 0}}},
             {{{0, 0}, {0, 1}, {1, 1}, {1, 0}}});
}

void composter(BlockModel& m, const Json& s, const Faces& faces, const ExtraSurface& extra) {
    // A floor 2/16 thick whose top uses the bottom texture, inside four walls 2/16 thick
    Faces floor = faces;
    floor[3] = faces[2];
    part(m, {0, 0, 0}, {16, 2, 16}, floor);
    part(m, {0, 2, 0}, {2, 16, 16}, faces);
    part(m, {14, 2, 0}, {16, 16, 16}, faces);
    part(m, {2, 2, 0}, {14, 16, 2}, faces);
    part(m, {2, 2, 14}, {14, 16, 16}, faces);
    const int level = std::clamp(stateNumber(s, "composter_fill_level"), 0, 8);
    if (level == 0 || !extra) {
        return;
    }
    // Levels 1-7 raise the compost by 2/16 each; level 8 shows ready compost at the top level
    const float y = (1 + 2 * std::min(level, 7)) / 16.f;
    const auto surface = extra(level == 8 ? "textures/blocks/compost_ready" : "textures/blocks/compost");
    quadFace(m, surface, {{{.125f, y, .125f}, {.125f, y, .875f}, {.875f, y, .875f}, {.875f, y, .125f}}},
             {{{.125f, .125f}, {.125f, .875f}, {.875f, .875f}, {.875f, .125f}}});
}

// Vine: thin planes against each side named by vine_direction_bits, or under the block above
void vine(BlockModel& m, const Json& s, const Faces& faces) {
    const int bits = stateNumber(s, "vine_direction_bits");
    constexpr float e = .8f / 16;
    if (bits & 1) {
        boxFace(m, {0, 0, 1 - e}, {1, 1, 1}, 4, faces[4]);
    }
    if (bits & 2) {
        boxFace(m, {0, 0, 0}, {e, 1, 1}, 1, faces[1]);
    }
    if (bits & 4) {
        boxFace(m, {0, 0, 0}, {1, 1, e}, 5, faces[5]);
    }
    if (bits & 8) {
        boxFace(m, {1 - e, 0, 0}, {1, 1, 1}, 0, faces[0]);
    }
    if (!bits) {
        boxFace(m, {0, 1 - e, 0}, {1, 1, 1}, 2, faces[2]);
    }
}
} // namespace

bool furnitureShape(BlockModel& m,
                    const std::string& n,
                    const Json& s,
                    const Faces& faces,
                    const ExtraSurface& extra,
                    const Json& entity) {
    if (n.ends_with("_door") || n == "wooden_door") {
        door(m, s, faces);
    } else if (n.ends_with("trapdoor")) {
        trapdoor(m, s, faces);
    } else if (n.ends_with("fence_gate")) {
        fenceGate(m, s, faces);
    } else if (n == "bed") {
        bed(m, s, faces, extra);
    } else if (n.ends_with("torch")) {
        torch(m, s, faces);
    } else if (n == "barrel") {
        barrel(m, s, faces);
    } else if (n.ends_with("_button")) {
        button(m, s, faces);
    } else if (n == "lever") {
        lever(m, s, faces);
    } else if (n == "portal") {
        auto membrane = extra ? extra("textures/blocks/portal") : faces[5];
        membrane.renderMethod = "blend";
        membrane.firstFrame = true;
        // One two-sided plane avoids blending the same portal twice.
        mappedFace(m, {0, 0, .5f}, {1, 1, .5f}, 5, membrane, {0, 0}, {1, 1});
        if (stateText(s, "portal_axis") == "z") {
            turn(m, "south", "east");
        }
    } else if (n == "lectern") {
        lectern(m, s, faces, entity, extra);
    } else if (n.ends_with("campfire")) {
        campfire(m, s, faces);
    } else if (n.ends_with("rail")) {
        rail(m, n, s, faces);
    } else if (n.ends_with("anvil")) {
        anvil(m, s, faces, extra);
    } else if (n == "cauldron" || n == "lava_cauldron") {
        cauldron(m, s, faces, entity, extra, n == "lava_cauldron");
    } else if (n == "frame" || n == "glow_frame") {
        frame(m, s, faces);
    } else if (n.ends_with("candle")) {
        candles(m, n, s, faces, extra);
    } else if (n == "hopper") {
        hopper(m, s, faces);
    } else if (n == "vine") {
        vine(m, s, faces);
    } else if (n == "carved_pumpkin" || n == "lit_pumpkin") {
        pumpkin(m, s, faces);
    } else if (n == "waterlily") {
        lilyPad(m, faces);
    } else if (n == "composter") {
        composter(m, s, faces, extra);
    } else if (n.ends_with("shulker_box")) {
        box(m, {0, 0, 0}, {1, 1, 1}, faces);
        approximate(m, "Shulker box drawn as a closed cube with its registered texture");
    } else if (n == "cake" || n == "candle_cake") {
        part(m, {1.f + 2 * std::clamp(stateNumber(s, "bite_counter"), 0, 6), 0, 1}, {15, 8, 15}, faces);
    } else if (n == "enchanting_table") {
        part(m, {0, 0, 0}, {16, 12, 16}, faces);
    } else if (n == "end_portal_frame") {
        part(m, {0, 0, 0}, {16, 13, 16}, faces);
    } else if (n == "stonecutter_block") {
        part(m, {0, 0, 0}, {16, 9, 16}, faces);
    } else if (n == "daylight_detector" || n == "daylight_detector_inverted") {
        part(m, {0, 0, 0}, {16, 6, 16}, faces);
    } else if (n == "scaffolding") {
        box(m, {0, 0, 0}, {1, 1, 1}, faces);
    } else if (n == "tall_grass" || n == "large_fern" || n == "sunflower" || n == "lilac" ||
               n == "rose_bush" || n == "peony") {
        crossed(m, faces[stateNumber(s, "upper_block_bit") ? 3 : 2]);
    } else if (n == "brewing_stand") {
        const auto base = uniform(faces[2]);
        part(m, {9, 0, 5}, {15, 2, 11}, base);
        part(m, {2, 0, 1}, {8, 2, 7}, base);
        part(m, {2, 0, 9}, {8, 2, 15}, base);
        stick(m, faces[3], {7, 0, 7}, {9, 14, 9}, {7, 2});
        constexpr std::array slots{"brewing_stand_slot_a_bit", "brewing_stand_slot_b_bit",
                                   "brewing_stand_slot_c_bit"};
        for (int slot = 0; slot < 3; ++slot) {
            BlockModel arm;
            const bool bottle = stateNumber(s, slots[slot]) != 0;
            auto sprite = faces[3];
            sprite.renderMethod = "alpha_test";
            mappedFace(arm, {.5f, 0, .5f}, {1, 1, .5f}, 5, sprite, {.5f, 0}, {bottle ? -.5f : .5f, 1});
            applyTransform(arm, transform(center, {0, 120.f * slot, 0}));
            merge(m, arm);
        }
    } else {
        return false;
    }
    return true;
}
} // namespace mp::blocks::detail
