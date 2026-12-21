#pragma once
#include "storage/world.hpp"
#include "blocks/block_assets.hpp"
#include "blocks/image.hpp"
#include <array>
#include <deque>
#include <mutex>
#include <condition_variable>
#include <thread>
#include <unordered_set>
#include <list>
#include <set>
#include <glm/glm.hpp>

namespace mp {
using Vec = glm::vec3;
using Point = glm::dvec3;

struct Vertex {
    glm::vec4 position, uv, tint, rect;
};

struct TileShape {
    int x, y, w, h;
    std::vector<uint8_t> rgba;
};

struct Instance {
    uint32_t xyz, face, water;
};

static_assert(sizeof(Instance) == 12);

struct Key {
    int x, y, z;
    auto operator<=>(const Key&) const = default;
};

Key pageOf(Pos p);

struct Page {
    Key key{};
    Bounds bounds;
    uint64_t hash = 0;
    std::vector<Instance> solid, blend;
    size_t bytes() const;
};

struct Packets {
    Page page;
    std::vector<TileShape> uploads;
    std::vector<Vertex> templates;
    std::vector<std::string> notes;
};

struct Model {
    std::array<std::vector<uint32_t>, 7> sides;
    std::array<bool, 6> repeat{};
    bool opaque = false, driven = false, top = false, unit = false;
    bool ice = false;
    float height = 0;
    int stair = -1, fluid = 0;
    std::string group;
    std::vector<std::string> accepts;
};

struct Terrain {
    World& w;
    std::unique_ptr<blocks::BlockAssets> assets;
    uint32_t last = 0;
    int px = 0, py = 0, rowH = 0;
    std::map<std::tuple<Path, bool, int>, glm::vec4> atlas;
    std::map<Path, Image> fontPages;
    std::vector<Model> models;
    std::map<std::tuple<StateId, uint8_t, blocks::StairCorner, uint8_t>, Model> variants;
    std::vector<TileShape> uploads;
    std::vector<Vertex> templates;
    std::set<std::string> seen;
    std::vector<std::string> warnings;
    using Recent = std::list<std::pair<Pos, Sub>>;
    Recent recent;
    std::unordered_map<Pos, Recent::iterator, Hash> loaded;
    std::map<Key, std::vector<Pos>> pages;
    Terrain(World& world);
    void inheritModels(const Terrain& old);
    void warn(std::string s);
    const Sub* get(Pos p);
    StateId block(int x, int y, int z, int layer = 0);
    glm::vec4 image(const blocks::BlockSurface&);
    blocks::BlockModel resolve(const State& state,
                               uint8_t mask = 0,
                               blocks::StairCorner corner = blocks::StairCorner::Straight,
                               uint8_t linked = 0) const;
    Model prototype(StateId id,
                    uint8_t mask = 0,
                    blocks::StairCorner corner = blocks::StairCorner::Straight,
                    uint8_t linked = 0);
    const Model& variant(StateId, const StateId*);
    uint32_t water(int x, int y, int z, const Model& m);
    void buildSub(Pos p, Page& page);
    Packets build(Key key, const std::function<bool()>& stop);
};
} // namespace mp
