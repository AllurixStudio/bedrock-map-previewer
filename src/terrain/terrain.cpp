#include "terrain/special_blocks.hpp"
#include "terrain/terrain.hpp"
#include <cmath>
#include <algorithm>
#include <cstring>

namespace mp {
Terrain::Terrain(World& world)
    : w(world) {
    if (!w.snapshot.rp.empty()) {
        assets = std::make_unique<blocks::BlockAssets>(w.snapshot.rp, w.snapshot.bp);
    }
    for (auto& [p, r] : w.active().records) {
        pages[pageOf(p)].push_back(p);
    }
    for (auto& [k, list] : pages) {
        std::sort(list.begin(), list.end());
    }
    models.emplace_back();
}

const Sub* Terrain::get(Pos p) {
    if (auto it = loaded.find(p); it != loaded.end()) {
        recent.splice(recent.begin(), recent, it->second);
        return &it->second->second;
    }
    auto& records = w.active().records;
    auto it = records.find(p);
    if (it == records.end()) {
        return nullptr;
    }
    auto version = w.cache.read(it->second.offset, 1)[0];
    if (version != 8 && version != 9) {
        return nullptr;
    }
    auto s = w.decode(it->second, p);
    recent.emplace_front(p, std::move(s));
    loaded.emplace(p, recent.begin());
    if (loaded.size() > 1536) {
        loaded.erase(recent.back().first);
        recent.pop_back();
    }
    return &recent.front().second;
}

StateId Terrain::block(int x, int y, int z, int l) {
    auto s = get({divide(x, 16), divide(y, 16), divide(z, 16)});
    return s ? s->at(((x & 15) << 8) | ((z & 15) << 4) | (y & 15), l) : 0;
}

glm::vec4 Terrain::image(const blocks::BlockSurface& mat) {
    auto key = std::make_tuple(mat.texture, mat.firstFrame, mat.glyph);
    if (auto it = atlas.find(key); it != atlas.end()) {
        return it->second;
    }
    Image im;
    if (mat.glyph >= 0 && mat.glyph < 256 && !mat.texture.empty()) {
        auto page = fontPages.find(mat.texture);
        if (page == fontPages.end()) {
            if (fontPages.size() >= 4) {
                fontPages.clear();
            }
            std::string error;
            auto decoded = decodeImage(mat.texture, error);
            if (!error.empty() || decoded.width < 16 || decoded.width != decoded.height ||
                decoded.width % 16 != 0 || decoded.width > 1024) {
                warn(utf(mat.texture) + ": Invalid bitmap font page " + error);
                return image({});
            }
            page = fontPages.emplace(mat.texture, std::move(decoded)).first;
        }
        const auto& font = page->second;
        const int size = font.width / 16;
        im.width = im.height = size;
        im.rgba.resize(size * size * 4);
        for (int row = 0; row < size; ++row) {
            int source = (mat.glyph / 16 * size + row) * font.width + mat.glyph % 16 * size;
            std::memcpy(im.rgba.data() + row * size * 4, font.rgba.data() + source * 4, size * 4);
        }
    } else if (!mat.texture.empty()) {
        std::string error;
        im = decodeImage(mat.texture, error);
        if (!error.empty()) {
            warn(utf(mat.texture) + ": " + error);
        }
    }
    if (!im.width) {
        im = {1, 1, {255, 255, 255, 255}};
    }
    if (mat.firstFrame && im.height >= im.width) {
        im.height = im.width;
        im.rgba.resize(size_t(im.width) * im.height * 4);
    }
    if (px + im.width > 4096) {
        px = 0;
        py += rowH;
        rowH = 0;
    }
    ensure(im.width <= 4096 && py + im.height <= 4096, "Texture atlas capacity reached");
    glm::vec4 rect(px, py, im.width, im.height);
    atlas[key] = rect;
    uploads.push_back({px, py, im.width, im.height, std::move(im.rgba)});
    px += (im.width + 15) & ~15;
    rowH = std::max(rowH, (im.height + 15) & ~15);
    return rect;
}

static Vec colour(const std::string& s) {
    static const std::pair<const char*, unsigned> colors[] = {
        {"grass", 0x84ab56},      {"leaves", 0x427038}, {"water", 0x4485c9},  {"glass", 0xadd6da},
        {"sand", 0xdacc96},       {"dirt", 0x996a4a},   {"wood", 0x835537},   {"planks", 0xaa8555},
        {"log", 0x795338},        {"snow", 0xe4eeef},   {"ice", 0x9dc9ed},    {"deepslate", 0x44454c},
        {"stone", 0x898989},      {"brick", 0x985c4a},  {"lava", 0xf56718},   {"copper", 0xb8744c},
        {"terracotta", 0xb76f4c}, {"clay", 0xad9c91},   {"basalt", 0x4a4b58}, {"tuff", 0x697267},
        {"gold", 0xf3c460},       {"torch", 0xffcc77},  {"light", 0xfada8b},  {"quartz", 0xeae4de},
        {"wool", 0xbbaca1}};
    for (auto& [k, c] : colors) {
        if (s.find(k) != s.npos) {
            return Vec(c >> 16, (c >> 8) & 255, c & 255) / 255.f;
        }
    }
    return {.63f, .54f, .64f};
}

blocks::BlockModel
Terrain::resolve(const State& state, uint8_t mask, blocks::StairCorner corner, uint8_t linked) const {
    if (!assets) {
        return {};
    }
    auto model = assets->resolve(state.name, state.values, mask, corner, linked, state.entity);
    buildSpecialBlock(state, w.snapshot.rp, model);
    return model;
}

Model Terrain::prototype(StateId id, uint8_t mask, blocks::StairCorner corner, uint8_t linked) {
    const auto& state = w.states.at(id);
    auto& name = state.name;
    Model m;
    m.ice = name == "minecraft:ice" || name == "minecraft:frosted_ice";
    blocks::BlockModel b;
    if (assets) {
        b = resolve(state, mask, corner, linked);
        for (auto& note : b.diagnostics) {
            warn(name + ": " + note);
        }
        for (auto& note : b.approximations) {
            warn(name + ": " + note);
        }
        if (b.invisible && b.diagnostics.empty()) {
            return m;
        }
    }
    if (!assets || b.triangles.empty()) {
        if (name == "minecraft:structure_void" || name == "minecraft:air" ||
            name == "minecraft:light_block") {
            return m;
        }
        bool water = name == "minecraft:water" || name == "minecraft:flowing_water";
        bool glass = name.find("glass") != name.npos;
        b.occludes = !water && !glass && !m.ice;
        if (water) {
            b.fluidGroup = "water";
            b.fluidHeight = .88f;
        }
        for (int i = 0; i < 6; ++i) {
            int a = i / 2, u = (a + 1) % 3, v = (a + 2) % 3;
            for (int j : {0, 3}) {
                blocks::BlockTriangle t{};
                t.boundary = i;
                t.surface.renderMethod = (water || glass || m.ice) ? "blend" : "opaque";
                Vec c = colour(name);
                t.surface.tint = {c.x, c.y, c.z, water ? .73f : glass ? .42f : m.ice ? .745f : 1.f};
                for (int h = 0; h < 3; h++) {
                    int q = std::array{0, 1, 3, 0, 3, 2}[j + h];
                    Vec p(0);
                    p[a] = float(i % 2);
                    p[u] = float(q & 1);
                    p[v] = float(q >> 1);
                    t.vertices[h] = {p.x, p.y, p.z, p[u], p[v]};
                }
                b.triangles.push_back(t);
            }
        }
    }
    m.opaque = b.occludes;
    m.group = b.connectionGroup;
    m.top = b.stairTop;
    m.stair = b.stairDirection;
    m.accepts = b.connectBlocks;
    m.driven = m.stair >= 0 || !m.group.empty() || !m.accepts.empty();
    m.height = b.fluidHeight;
    if (!b.fluidGroup.empty()) {
        m.fluid = (name.find("lava") != name.npos ? 2 : 1);
    }
    std::array<std::vector<const blocks::BlockTriangle*>, 14> sorted;
    for (auto& t : b.triangles) {
        int side = t.boundary < 0 ? 6 : t.boundary;
        if (m.fluid && std::all_of(t.vertices.begin(), t.vertices.end(), [&](auto v) {
                return std::abs(v.y - m.height) < .00001f;
            })) {
            side = 3;
        }
        bool alpha = t.surface.renderMethod == "blend";
        sorted.at(side + 7 * int(alpha)).push_back(&t);
    }
    for (int idx = 0; idx < 14; ++idx) {
        auto& bucket = sorted[idx];
        int side = idx % 7;
        for (size_t i = 0; i < bucket.size(); i += 2) {
            const size_t begin = templates.size();
            ensure(last < 1000000, "Model geometry budget exceeded");
            m.sides[side].push_back(last++ | (idx >= 7 ? 0x80000000u : 0u));
            for (int j = 0; j < 2; ++j) {
                if (i + j == bucket.size()) {
                    for (int h = 0; h < 3; h++) {
                        templates.push_back(templates.back());
                    }
                    break;
                }
                auto& t = *bucket[i + j];
                auto& mat = t.surface;
                auto rect = image(mat);
                int mode = mat.renderMethod == "blend"                  ? 2
                           : mat.renderMethod.starts_with("alpha_test") ? 1
                                                                        : 0;
                auto tint = mat.tint;
                if (m.fluid == 1 && tint[3] >= .99f) {
                    tint[3] = .72f;
                }
                for (auto v : t.vertices) {
                    templates.push_back({{v.x, v.y, v.z, float(side)},
                                         {v.u, v.v, float(mode), mat.tintMask ? 1.f : 0.f},
                                         {tint[0], tint[1], tint[2], tint[3]},
                                         rect});
                }
            }
            if (side < 6 && bucket.size() == 2) {
                const int a = side / 2, u = (a + 1) % 3, v = (a + 2) % 3;
                int mask[2]{};
                glm::vec2 uv[4]{};
                bool ok = true;
                for (int h = 0; h < 6; h++) {
                    auto& vert = templates[begin + h];
                    auto& p = vert.position;
                    int j = (p[u] > .5f) + 2 * (p[v] > .5f);
                    if (p[u] != (j & 1) || p[v] != (j >> 1) || vert.rect != templates[begin].rect ||
                        vert.tint != templates[begin].tint) {
                        ok = false;
                    }
                    if (((mask[0] | mask[1]) & (1 << j)) && uv[j] != glm::vec2(vert.uv)) {
                        ok = false;
                    }
                    uv[j] = glm::vec2(vert.uv);
                    mask[h / 3] |= 1 << j;
                }
                int common = mask[0] & mask[1];
                glm::vec2 du = uv[1] - uv[0], dv = uv[2] - uv[0];
                ok = ok && (mask[0] | mask[1]) == 15 && (common == 6 || common == 9) &&
                     uv[0] + du + dv == uv[3] && du == glm::round(du) && dv == glm::round(dv) &&
                     glm::dot(du, du) == 1.f && glm::dot(dv, dv) == 1.f;
                if (ok) {
                    m.repeat[side] = true;
                    for (int h = 0; h < 6; h++) {
                        auto& vert = templates[begin + h];
                        // Encode the signed texture gradients in integral fields of the rectangle.
                        vert.rect.z += float(int(du.x) + 3 * int(du.y) + 4) * 8192;
                        vert.rect.w += float(int(dv.x) + 3 * int(dv.y) + 4) * 8192;
                    }
                }
            }
        }
    }
    m.unit = m.sides[6].empty() && b.triangles.size() == 12;
    for (int j = 0; j < 6; j++) {
        m.unit = m.unit && m.sides[j].size() == 1;
    }
    for (auto& t : b.triangles) {
        if (t.boundary < 0 && !m.fluid) {
            m.unit = false;
        }
        for (auto& v : t.vertices) {
            if ((v.x != 0 && v.x != 1) || (v.z != 0 && v.z != 1) ||
                (v.y != 0 && v.y != 1 && v.y != m.height)) {
                m.unit = false;
            }
        }
    }
    m.ice = m.ice && m.unit && !m.opaque;
    return m;
}

const Model& Terrain::variant(StateId id, const StateId* n) {
    using C = blocks::StairCorner;
    auto& m = models[id];
    uint8_t mask = 0, linked = 0;
    C corner = C::Straight;
    if (!m.group.empty()) {
        for (int i = 0; i < 4; ++i) {
            auto v = n[i < 2 ? i : i + 2];
            if (v && (models[v].opaque || models[v].group == m.group)) {
                mask |= 1 << i;
            }
        }
    }
    if (!m.accepts.empty()) {
        for (int i = 0; i < 6; ++i) {
            auto v = n[(i + 2) % 6];
            if (v && std::find(m.accepts.begin(), m.accepts.end(), w.states[v].name) != m.accepts.end()) {
                linked |= 1 << i;
            }
        }
    }
    int d = m.stair;
    if (d >= 0 && d <= 3) {
        auto stair = [&](int k) {
            auto& a = models[n[std::array{1, 0, 5, 4}[k]]];
            return a.top == m.top ? a.stair : -1;
        };
        int front = stair(d), back = stair(d ^ 1), left = std::array{3, 2, 0, 1}[d];
        if (front >= 0 && front / 2 != d / 2 && stair(front ^ 1) != d) {
            corner = front == left ? C::OuterLeft : C::OuterRight;
        } else if (back >= 0 && back / 2 != d / 2 && stair(back ^ 1) != d) {
            corner = back == left ? C::InnerLeft : C::InnerRight;
        }
    }
    if (!mask && !linked && corner == C::Straight) {
        return m;
    }
    auto [it, added] = variants.try_emplace({id, mask, corner, linked});
    if (added) {
        it->second = prototype(id, mask, corner, linked);
    }
    return it->second;
}

uint32_t Terrain::water(int x, int y, int z, const Model& m) {
    // Adjacent columns in both storage layers influence the four liquid corners.
    auto depth = [&](int i, int h, int k) {
        for (int l : {0, 1}) {
            auto id = block(i, h, k, l);
            if (id >= models.size()) {
                continue;
            }
            if (models[id].fluid == m.fluid) {
                return models[id].height;
            }
        }
        return 0.f;
    };
    if (depth(x, y + 1, z) > 0) {
        return 0xffffffffu;
    }
    uint32_t corners = 0;
    for (int c = 0; c < 4; ++c) {
        int a = x + (c & 1), b = z + (c >> 1);
        float sum = 0, w = 0;
        bool full = false;
        for (int i : {a - 1, a}) {
            for (int k : {b - 1, b}) {
                float h = depth(i, y, k);
                if (h <= 0) {
                    continue;
                }
                float weight = h >= .8f ? 10.f : 1.f;
                full |= h >= 1 || depth(i, y + 1, k) > 0;
                sum += h * weight;
                w += weight;
            }
        }
        corners |= uint32_t(round(255 * std::clamp(full ? 1.f
                                                   : w  ? sum / w
                                                        : m.height,
                                                   0.f, 1.f)))
                   << (8 * c);
    }
    return corners;
}

namespace {
constexpr int delta[6] = {-256, 256, -1, 1, -16, 16};
constexpr Pos dir[6] = {{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}};
} // namespace

void Terrain::buildSub(Pos p, Page& page) {
    auto src = get(p);
    if (!src || (!src->used && !src->extra)) {
        return;
    }
    const Sub* around[6];
    for (int s = 0; s < 6; ++s) {
        around[s] = get({p.x + dir[s].x, p.y + dir[s].y, p.z + dir[s].z});
    }
    // Ensure water also sees across a horizontal diagonal on a fresh page.
    for (int dx : {-1, 0, 1}) {
        for (int dz : {-1, 0, 1}) {
            for (int dy : {0, 1}) {
                get({p.x + dx, p.y + dy, p.z + dz});
            }
        }
    }
    while (models.size() < w.states.size()) {
        models.push_back(prototype(StateId(models.size())));
    }
    bool filled = src->uniform && models[src->first[0]].opaque && !models[src->first[0]].driven &&
                  models[src->first[0]].unit;
    if (filled && std::all_of(std::begin(around), std::end(around), [&](auto a) {
            return a && a->uniform && models[a->first[0]].opaque;
        })) {
        return;
    }
    for (int n = 0; n < 4096; ++n) {
        auto main = src->first[n];
        if (!main && !src->extra) {
            continue;
        }
        int ix = n >> 8, iz = (n >> 4) & 15, iy = n & 15;
        bool border[] = {ix == 0, ix == 15, iy == 0, iy == 15, iz == 0, iz == 15};
        if (filled && ix && ix < 15 && iz && iz < 15 && iy && iy < 15) {
            continue;
        }
        StateId adj[2][6] = {};
        for (int side = 0; side < 6; ++side) {
            auto sub = border[side] ? around[side] : src;
            if (!sub) {
                continue;
            }
            int index = n + delta[side] * (border[side] ? -15 : 1);
            adj[0][side] = sub->first[index];
            if (sub->extra) {
                adj[1][side] = (*sub->extra)[index];
            }
        }
        for (int l = 0; l < 1 + int(bool(src->extra)); ++l) {
            StateId id = src->at(n, l);
            if (!id || (l && (id == main || models[main].opaque))) {
                continue;
            }
            auto& m = models[id].driven ? variant(id, adj[l]) : models[id];
            int x = p.x * 16 + ix, y = p.y * 16 + iy, z = p.z * 16 + iz;
            uint32_t xyz = uint32_t((x - page.key.x) | ((y - page.key.y) << 8) | ((z - page.key.z) << 16)),
                     liquid = 0;
            for (int s = 0; s < 7; ++s) {
                if (m.sides[s].empty()) {
                    continue;
                }
                if (s != 6) {
                    auto a = adj[0][s], b = adj[1][s];
                    if ((models[a].opaque || models[b].opaque) && (!m.fluid || s != 3 || m.height >= 1)) {
                        continue;
                    }
                    if (m.fluid && (models[a].fluid == m.fluid || models[b].fluid == m.fluid)) {
                        continue;
                    }
                    // A change of frost age changes the texture, not the ice volume.
                    if (m.ice && (models[a].ice || models[b].ice)) {
                        continue;
                    }
                    if (m.unit && (a == id || b == id)) {
                        continue;
                    }
                }
                if (m.fluid && !liquid) {
                    liquid = water(x, y, z, m);
                }
                for (uint32_t face : m.sides[s]) {
                    auto& list = (face >> 31) ? page.blend : page.solid;
                    if (list.size() >= 8000000) {
                        throw std::runtime_error("Geometry page budget exceeded");
                    }
                    // Only complete, repeating, planar faces qualify; variable water corners stay exact.
                    bool planar = s < 6 && m.repeat[s] &&
                                  (m.opaque || (m.ice && (s == 2 || s == 3)) ||
                                   (m.fluid && s == 3 && liquid == (liquid & 255) * 0x1010101u));
                    list.push_back({xyz | (planar ? ((s + 1u) << 24) : 0u), face & 0x7fffffff, liquid});
                }
                page.bounds.add(x, y, z);
            }
        }
    }
}

// Merge runs within a 16³ subchunk (4 bits each for the two repeat extents).
// The model is unchanged. Vertex shader expands in the two tangential axes only.
static void coalesce(std::vector<Instance>& list, size_t start) {
    if (start == list.size()) {
        return;
    }
    static const bool noMerge = std::getenv("MP_NO_MERGE") != nullptr;
    if (noMerge) {
        for (size_t i = start; i < list.size(); i++) {
            list[i].xyz &= 0xffffff;
        }
        return;
    }
    thread_local std::array<int, 4096 * 6> seen;
    int begin[6], end[6];
    for (int i = 0; i < 6; i++) {
        begin[i] = 4096;
        end[i] = -1;
    }
    thread_local std::vector<Instance> keep;
    keep.clear();
    for (size_t i = start; i < list.size(); ++i) {
        auto a = list[i];
        int s = int(a.xyz >> 24) - 1;
        if (s < 0) {
            keep.push_back(a);
            continue;
        }
        a.xyz &= 0xffffff;
        int axis = s / 2;
        int v[3] = {int(a.xyz & 15), int(a.xyz >> 8 & 15), int(a.xyz >> 16 & 15)};
        int q = v[axis] * 256 + v[(axis + 2) % 3] * 16 + v[(axis + 1) % 3];

        begin[s] = std::min(begin[s], q);
        end[s] = std::max(end[s], q);
        seen[s * 4096 + q] = int(i) + 1;
    }
    // Preserve all source values until each run has been consumed.
    thread_local std::vector<Instance> merged;
    merged.clear();
    for (int side = 0; side < 6; side++) {
        auto* ids = seen.data() + side * 4096;
        for (int i = begin[side]; i <= end[side]; i++) {
            if (ids[i]) {
                auto item = list[ids[i] - 1];
                item.xyz &= 0xffffff;
                auto eq = [&](int j) {
                    int n = ids[j];
                    return n && list[n - 1].face == item.face && list[n - 1].water == item.water;
                };
                int a = 1, b = 1;
                while ((i & 15) + a < 16 && eq(i + a)) {
                    a++;
                }
                while (((i >> 4) & 15) + b < 16) {
                    int x = 0;
                    while (x < a && eq(i + b * 16 + x)) {
                        ++x;
                    }
                    if (x < a) {
                        break;
                    }
                    b++;
                }
                for (int z = 0; z < b; z++) {
                    for (int x = 0; x < a; x++) {
                        ids[i + z * 16 + x] = 0;
                    }
                }
                item.xyz |= uint32_t((a - 1) + 16 * (b - 1)) << 24;
                merged.push_back(item);
            }
        }
    }
    list.resize(start);
    list.insert(list.end(), keep.begin(), keep.end());
    list.insert(list.end(), merged.begin(), merged.end());
}

Packets Terrain::build(Key k, const std::function<bool()>& stop) {
    Packets result;
    auto& page = result.page;
    page.key = k;
    for (auto p : pages.at(k)) {
        if (stop()) {
            throw std::runtime_error("Cancelled");
        }
        auto rec = w.active().records.at(p);
        uint8_t version = w.cache.read(rec.offset, 1)[0];
        if (version != 8 && version != 9) {
            warn("Unsupported subchunk version " + std::to_string(version));
            continue;
        }
        auto start = page.solid.size(), blendStart = page.blend.size();
        buildSub(p, page);
        coalesce(page.solid, start);
        coalesce(page.blend, blendStart);
    }
    result.uploads.swap(uploads);
    result.templates.swap(templates);
    result.notes.swap(warnings);
    return result;
}
} // namespace mp

namespace mp {
Key pageOf(Pos p) {
    return {divide(p.x, 4) * 64, divide(p.y, 16) * 256, divide(p.z, 4) * 64};
}

size_t Page::bytes() const {
    return (solid.size() + blend.size()) * sizeof(Instance);
}

void Terrain::inheritModels(const Terrain& old) {
    w.inheritPalette(old.w);
    atlas = old.atlas;
    models = old.models;
    variants = old.variants;
    seen = old.seen;
    last = old.last;
    px = old.px;
    py = old.py;
    rowH = old.rowH;
}

void Terrain::warn(std::string s) {
    if (seen.insert(s).second) {
        warnings.push_back(s);
    }
}
} // namespace mp
