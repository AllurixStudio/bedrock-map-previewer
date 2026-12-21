#include "blocks/block_model_internal.hpp"
#include <string_view>

namespace mp::blocks::detail {
namespace {
struct Letter {
    unsigned code;
    unsigned color;
};

// Decode one scalar at a time so multibyte names
// use one glyph per character and unsupported supplementary pages stay visible.
unsigned nextCode(std::string_view& bytes) {
    unsigned first = uint8_t(bytes.front());
    bytes.remove_prefix(1);
    if (first < 128) {
        return first;
    }
    int rest = first < 224 ? 1 : first < 240 ? 2 : 3;
    unsigned cp = first & (63u >> rest);
    while (rest-- > 0) {
        if (bytes.empty() || (bytes.front() & 0xc0) != 0x80) {
            return 0xfffd;
        }
        cp = cp * 64 + (bytes.front() & 63);
        bytes.remove_prefix(1);
    }
    return cp;
}

std::array<std::vector<Letter>, 4> lines(std::string_view text, unsigned base) {
    constexpr std::array<unsigned, 16> palette{0x000000, 0x0000aa, 0x00aa00, 0x00aaaa, 0xaa0000, 0xaa00aa,
                                               0xffaa00, 0xaaaaaa, 0x555555, 0x5555ff, 0x55ff55, 0x55ffff,
                                               0xff5555, 0xff55ff, 0xffff55, 0xffffff};
    std::array<std::vector<Letter>, 4> result;
    unsigned row = 0, color = base;
    while (!text.empty() && row < 4) {
        unsigned cp = nextCode(text);
        if (cp == '\n') {
            ++row;
        } else if (cp == 0xa7 && !text.empty()) {
            unsigned key = nextCode(text);
            auto i = std::string_view("0123456789abcdef").find(char(key));
            if (i < palette.size()) {
                color = palette[i];
            } else if (key == 'r') {
                color = base;
            }
        } else if (cp >= 32 && result[row].size() < 64) {
            result[row].push_back({cp, color});
        }
    }
    return result;
}

BlockSurface glyph(BlockModel& model, Letter letter, const TextureFile& file) {
    constexpr char hex[] = "0123456789ABCDEF";
    auto [cp, rgb] = letter;
    BlockSurface ink;
    if (cp < 128) {
        ink.texture = file("font/default8");
    }
    if (ink.texture.empty() && cp < 65536) {
        ink.texture = file(std::string("font/glyph_") + hex[cp >> 12] + hex[(cp >> 8) & 15]);
    }
    if (ink.texture.empty()) {
        note(model, "Missing sign font glyph page", "MISSING_GLYPH");
        ink.texture = file("font/default8");
        cp = '?';
    }
    ink.glyph = int(cp & 255);
    ink.renderMethod = "alpha_test";
    ink.tint = {float((rgb >> 16) & 255) / 255, float((rgb >> 8) & 255) / 255, float(rgb & 255) / 255, 1};
    return ink;
}

void lettering(BlockModel& m, const Json& entity, V3 lo, V3 hi, const TextureFile& file) {
    for (int side : {4, 5}) {
        auto face = entity.find(side == 5 ? "FrontText" : "BackText");
        if (face == entity.end()) {
            continue;
        }
        auto rows = lines(stateText(*face, "Text"), stateNumber(*face, "SignTextColor"));
        const float spacing = (hi[1] - lo[1]) * .23f;
        const float z = side == 5 ? hi[2] + .004f : lo[2] - .004f;
        for (int i = 0; i < 4; ++i) {
            if (rows[i].empty()) {
                continue;
            }
            auto width = [](unsigned cp) {
                return cp == 32 ? .42f : cp < 128 ? .75f : 1.f;
            };
            float length = 0;
            for (auto letter : rows[i]) {
                length += width(letter.code);
            }
            float unit = std::min(spacing * .94f, (hi[0] - lo[0] - .05f) / length);
            float cursor = .5f - unit * length / 2;
            const float top = (lo[1] + hi[1] + unit) * .5f + (1.5f - i) * spacing;
            for (auto letter : rows[i]) {
                float step = unit * width(letter.code);
                if (letter.code != 32) {
                    float x = side == 5 ? cursor : 1 - cursor - step;
                    auto ink = glyph(m, letter, file);
                    ink.faceDimming = !stateNumber(*face, "IgnoreLighting");
                    mappedFace(m, {x, top - unit, z}, {x + step, top, z}, side, ink, {0, 0},
                               {letter.code < 128 ? .75f : 1.f, 1});
                }
                cursor += step;
            }
        }
    }
}
} // namespace

void signShape(BlockModel& m,
               const std::string& name,
               const Json& s,
               const Json& entity,
               const Faces& faces,
               const TextureFile& file) {
    const bool wall = name.ends_with("wall_sign"), hanging = name.ends_with("hanging_sign");
    const V3 lo = wall      ? V3{0, 4.67f / 16, 0}
                  : hanging ? V3{1 / 16.f, 0, 7 / 16.f}
                            : V3{0, 7.33f / 16, 7.33f / 16};
    const V3 hi = wall      ? V3{1, 12.67f / 16, 1.33f / 16}
                  : hanging ? V3{15 / 16.f, .625f, 9 / 16.f}
                            : V3{1, 15.33f / 16, 8.67f / 16};
    box(m, lo, hi, faces);
    lettering(m, entity, lo, hi, file);
    if (hanging) {
        const bool suspended = stateNumber(s, "hanging", 1) != 0;
        for (float x : {.1875f, .75f}) {
            box(m, {x, .625f, .46875f}, {x + .0625f, suspended ? 1.f : .875f, .53125f}, faces);
        }
        if (!suspended) {
            box(m, {0, .875f, .375f}, {1, 1, .625f}, faces);
        }
    } else if (!wall) {
        box(m, {.458f, 0, .458f}, {.542f, lo[1], .542f}, faces);
    }
    if (wall || (hanging && !stateNumber(s, "attached_bit"))) {
        constexpr std::array sides{"south", "south", "north", "south", "west", "east"};
        const int facing = std::clamp(stateNumber(s, "facing_direction", 2), 0, 5);
        turn(m, "south", stateText(s, "facing_direction", sides[facing]));
    } else {
        applyTransform(
            m, transform({.5f, .5f, .5f}, {0, -22.5f * (stateNumber(s, "ground_sign_direction") & 15), 0}));
    }
}
} // namespace mp::blocks::detail
