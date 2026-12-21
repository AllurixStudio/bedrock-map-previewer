#include "storage/world.hpp"
#include "storage/nbt.hpp"
#include "storage/block_entities.hpp"
#include <leveldb/db.h>
#include <leveldb/options.h>
#include <leveldb/iterator.h>
#include <cstring>
#include <fstream>
#include <limits>
#include <bit>

namespace mp {
static_assert(std::endian::native == std::endian::little);

namespace {
int32_t number(const char* p) {
    int32_t i;
    memcpy(&i, p, 4);
    return i;
}

uint64_t fingerprintBytes(const char* bytes, size_t n) {
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i < n; ++i) {
        h ^= uint8_t(bytes[i]);
        h *= 1099511628211ull;
    }
    return h;
}

struct Reader {
    Bytes bytes;

    Bytes take(size_t n) {
        ensure(n <= bytes.size(), "Truncated Bedrock record");
        auto v = bytes.first(n);
        bytes = bytes.subspan(n);
        return v;
    }

    uint8_t byte() {
        return take(1)[0];
    }

    int32_t integer() {
        return number((const char*)take(4).data());
    }
};
} // namespace

World::World(const Input& in, const std::function<bool()>& stop)
    : snapshot(in)
    , dim(in.dim) {
    if (!snapshot.choices.empty()) {
        return;
    }
    states.push_back({"minecraft:air", Json::object()});
    auto pagefile = snapshot.tmp.root / "subchunks.bin";
    std::ofstream file(pagefile, std::ios::binary);
    uint64_t offset = 0;
    size_t count = 0;
    {
        leveldb::Options o;
        o.create_if_missing = false;
        o.paranoid_checks = true;
        o.compression = leveldb::kZlibRawCompression;
        leveldb::DB* db = nullptr;
        auto result = leveldb::DB::Open(o, utf(snapshot.world / "db"), &db);
        ensure(result.ok(), "LevelDB: " + result.ToString());
        std::unique_ptr<leveldb::DB> owner(db);
        leveldb::ReadOptions read;
        read.fill_cache = false;
        read.verify_checksums = true;
        std::unique_ptr<leveldb::Iterator> it(db->NewIterator(read));
        for (it->SeekToFirst(); it->Valid(); it->Next()) {
            if ((++count & 1023) == 0 && stop()) {
                throw std::runtime_error("Cancelled");
            }
            auto k = it->key();
            size_t len = k.size();
            if (len != 9 && len != 10 && len != 13 && len != 14) {
                continue;
            }
            auto p = k.data();
            int end = len >= 13 ? 12 : 8;
            int type = uint8_t(p[end]);
            bool layer = len == end + 2 && type == 47;
            if (!layer && !(len == end + 1 && (type == 44 || type == 118 || type == 48 || type == 49))) {
                continue;
            }
            int x = number(p), z = number(p + 4), d = end == 12 ? number(p + 8) : 0;
            ensure(x >= -2000000 && x <= 2000000 && z >= -2000000 && z <= 2000000,
                   "Out-of-range chunk key");
            if (type == 49) {
                auto value = it->value();
                readBlockEntities(dimensions[d], x, z,
                                  {reinterpret_cast<const uint8_t*>(value.data()), value.size()}, in.strict,
                                  snapshot.notes);
                continue;
            }
            auto& a = dimensions[d];
            a.columns[{x, 0, z}] |= layer ? 2 : 1;
            if (!layer) {
                if (type == 48) {
                    ++a.unsupported;
                }
                continue;
            }
            int y = int8_t(p[end + 1]);
            auto v = it->value();
            ensure(v.size() >= 2 && v.size() <= 16777216, "Invalid subchunk size");
            int ver = uint8_t(v.data()[0]);
            ++a.versions[ver];
            if (ver != 9 && ver != 8) {
                ++a.unsupported;
            }
            a.bounds.add(x * 16, y * 16, z * 16);
            a.bounds.add(x * 16 + 15, y * 16 + 15, z * 16 + 15);
            uint64_t h = fingerprintBytes(v.data(), v.size());
            fingerprint ^= h + fingerprintBytes(p, len);
            a.records.emplace(Pos{x, y, z}, Record{offset, uint32_t(v.size()), h});
            offset += v.size();
            ensure(offset <= (8ull << 30) && a.records.size() <= 16000000, "Snapshot page budget exceeded");
            file.write(v.data(), v.size());
            ensure(file.good(), "Cannot write snapshot");
        }
        ensure(it->status().ok(), "Corrupt LevelDB: " + it->status().ToString());
    }
    file.close();
    ensure(!file.fail(), "Snapshot not committed");
    cache.open(pagefile);
    if (dim == INT_MIN) {
        dim = dimensions.contains(0) || dimensions.empty() ? 0 : dimensions.begin()->first;
    }
    if (dimensions.empty()) {
        dimensions.emplace(dim, Dimension{});
    }
    ensure(dimensions.contains(dim), "Dimension is not present");
    if (in.strict) {
        ensure(!active().unsupported, "Unsupported legacy terrain");
    }
}

StateId World::intern(const std::string& name, const Json& state, const Json& entity) {
    if (name == "minecraft:air" || name == "air") {
        return 0;
    }
    auto key = name + '\n' + state.dump();
    if (!entity.empty()) {
        key += '\n' + entity.dump(-1, ' ', false, Json::error_handler_t::replace);
    }
    auto [it, add] = lookup.try_emplace(key, StateId(states.size()));
    if (add) {
        ensure(states.size() < 262144, "Too many distinct states");
        states.push_back({name, state, entity});
    }
    return it->second;
}

Sub World::decode(const Record& ref, Pos position) {
    Reader r{cache.read(ref.offset, ref.n)};
    int ver = r.byte();
    ensure(ver == 8 || ver == 9, "Unknown subchunk v" + std::to_string(ver));
    int layers = r.byte();
    ensure(layers <= 2, "Too many block layers");
    if (ver == 9) {
        ensure(int8_t(r.byte()) == position.y, "Layer Y does not match key");
    }
    Sub output;
    for (int l = 0; l < layers; ++l) {
        unsigned hdr = r.byte(), bits = hdr >> 1;
        ensure(!(hdr & 1) && bits <= 16 && ((1u << bits) & 0x1017f), "Unknown palette encoding");
        unsigned per = bits ? 32 / bits : 4096, mask = (1u << bits) - 1;
        auto raw = r.take(bits ? ((4096 + per - 1) / per) * 4 : 0);
        int count = bits ? r.integer() : 1;
        ensure(count > 0 && count <= 4096 && unsigned(count) <= mask + 1, "Invalid palette length");
        std::vector<StateId> dict;
        dict.reserve(count);
        for (int j = 0; j < count; j++) {
            size_t used = 0;
            auto tag = nbt::readLittleEndian(r.bytes, used);
            r.take(used);
            std::string name = tag.require("name").text();
            Json states = Json::object();
            if (auto it = tag.fields().find("states"); it != tag.fields().end()) {
                size_t allowance = 2048;
                states = it->second.plain(allowance);
                ensure(states.is_object(), "Invalid block state");
            } else if (auto legacy = tag.fields().find("val"); legacy != tag.fields().end()) {
                states["legacy_data"] = legacy->second.integer(nbt::Type::Short);
            }
            dict.push_back(intern(name, states));
        }
        if (l == 1) {
            output.extra = std::make_unique<std::array<StateId, 4096>>();
        }
        auto& dst = l ? *output.extra : output.first;
        if (count == 1) {
            dst.fill(dict[0]);
            if (!l && dict[0]) {
                output.used = 4096;
            }
            output.uniform = layers == 1;
        } else {
            for (unsigned i = 0; i < 4096; ++i) {
                unsigned word = uint32_t(number((const char*)raw.data() + 4 * (i / per)));
                auto idx = (word >> ((i % per) * bits)) & mask;
                if (idx >= dict.size()) {
                    throw std::runtime_error("Corrupt palette index");
                }
                dst[i] = dict[idx];
                if (!l && dst[i]) {
                    ++output.used;
                }
            }
        }
    }
    ensure(r.bytes.empty(), "Unexpected trailing bytes");
    const auto& entities = active().entities;
    if (auto found = entities.find(position); found != entities.end()) {
        for (const auto& [index, visual] : found->second) {
            auto& id = output.first[index];
            const auto& base = states[id];
            if (matchesBlockEntity(base.name, visual) &&
                (visual.at("id") != "Chest" || pairedChest(active(), position, index, visual))) {
                id = intern(base.name, base.values, visual);
                output.uniform = false;
            }
        }
    }
    return output;
}

Json World::report() const {
    Json list = Json::array();
    for (auto& [id, d] : dimensions) {
        Json v = Json::object();
        for (auto [version, n] : d.versions) {
            v[std::to_string(version)] = n;
        }
        list.push_back({{"id", id},
                        {"columns", d.columns.size()},
                        {"subchunks", d.records.size()},
                        {"bounds", d.bounds.json()},
                        {"versions", v},
                        {"unsupported", d.unsupported}});
    }
    return {{"title", snapshot.title}, {"root", snapshot.root}, {"active", dim},
            {"dimensions", list},      {"bytes", cache.length}, {"notes", snapshot.notes},
            {"states", states.size()}};
}
} // namespace mp
