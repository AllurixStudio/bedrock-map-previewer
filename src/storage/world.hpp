#pragma once
#include <nlohmann/json.hpp>
#include <filesystem>
#include <memory>
#include <optional>
#include <map>
#include <climits>
#include <algorithm>
#include <unordered_map>
#include <vector>
#include <array>
#include <atomic>
#include <span>
#include <string>
#include <string_view>
#include <functional>
#include <stdexcept>

namespace mp {
namespace fs = std::filesystem;
using Json = nlohmann::json;
using Path = fs::path;
using Bytes = std::span<const uint8_t>;
using StateId = uint32_t;
std::string utf(const Path& p);
Path pathFromUtf8(std::string_view text);
void ensure(bool b, const std::string& message);
int divide(int a, int b);

struct Pos {
    int x, y, z;
    auto operator<=>(const Pos&) const = default;
};

struct Hash {
    size_t operator()(const Pos& p) const noexcept;
};

struct Bounds {
    int x = INT_MAX, y = INT_MAX, z = INT_MAX, u = INT_MIN, v = INT_MIN, w = INT_MIN;
    void add(int i, int h, int k);
    bool valid() const;
    Json json() const;
};

struct Input {
    Path path, game, cache;
    std::vector<Path> packs;
    int dim = 0;
    bool strict = false;
    std::string root;
};

Path executableDirectory();

struct Temporary {
    Path root;
    Temporary();
    ~Temporary();
    Temporary(const Temporary&) = delete;
};

struct Snapshot {
    Temporary tmp;
    Path world;
    std::string title;
    std::optional<Pos> spawn;
    std::string root;
    std::vector<Path> rp, bp;
    std::vector<std::string> choices;
    std::vector<std::string> notes;
    explicit Snapshot(const Input&);
};

struct Mapped {
    const uint8_t* data = nullptr;
    size_t length = 0;
    Mapped() = default;
    ~Mapped();
    Mapped(const Mapped&) = delete;
    void open(const Path&);
    Bytes read(uint64_t offset, size_t n) const;
};

struct Record {
    uint64_t offset;
    uint32_t n;
    uint64_t hash;
};

struct State {
    std::string name;
    Json values;
    Json entity = nullptr;
};

struct Sub {
    std::array<StateId, 4096> first{};
    std::unique_ptr<std::array<StateId, 4096>> extra;
    uint16_t used = 0;
    bool uniform = false;
    StateId at(unsigned n, int layer) const;
};

struct Dimension {
    Bounds bounds;
    std::unordered_map<Pos, Record, Hash> records;
    std::unordered_map<Pos, uint8_t, Hash> columns;
    // Visual fields only, grouped by subchunk and XZY palette index.
    std::unordered_map<Pos, std::map<uint16_t, Json>, Hash> entities;
    std::map<int, int> versions;
    size_t unsupported = 0;
};

class World {
    std::unordered_map<std::string, StateId> lookup;
    StateId intern(const std::string& name, const Json& state, const Json& entity = nullptr);

  public:
    Snapshot snapshot;
    Mapped cache;
    std::map<int, Dimension> dimensions;
    std::vector<State> states;
    int dim = 0;
    uint64_t fingerprint = 0;
    World(const Input& in, const std::function<bool()>& stop);
    void inheritPalette(const World& old);
    Dimension& active();
    Sub decode(const Record&, Pos position);
    Json report() const;
};
} // namespace mp
