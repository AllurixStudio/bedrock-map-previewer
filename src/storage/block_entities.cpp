#include "storage/block_entities.hpp"
#include "storage/nbt.hpp"

namespace mp {
namespace {
using Fields = nbt::Tag::Compound;

Json selectFields(const Fields& source, std::initializer_list<const char*> names) {
    Json result = Json::object();
    size_t remaining = 512;
    for (auto key : names) {
        if (auto it = source.find(key); it != source.end()) {
            result[key] = it->second.plain(remaining);
        }
    }
    return result;
}

// Never add inventory, commands, owners, or absolute positions to a reusable model key.
Json appearance(const Fields& fields, const std::string& id, int x, int z) {
    if (id == "Sign" || id == "HangingSign") {
        const auto text = {"Text", "SignTextColor", "IgnoreLighting"};
        Json result = Json::object();
        for (auto side : {"FrontText", "BackText"}) {
            if (auto it = fields.find(side); it != fields.end()) {
                auto face = selectFields(it->second.fields(), text);
                if (!face["Text"].empty() && face["Text"] != "") {
                    result[side] = std::move(face);
                }
            }
        }
        if (!fields.contains("FrontText") && fields.contains("Text")) {
            result["FrontText"] = selectFields(fields, text);
        }
        return result;
    }
    if (id == "FlowerPot") {
        if (auto plant = fields.find("PlantBlock"); plant != fields.end()) {
            return {{"PlantBlock", selectFields(plant->second.fields(), {"name", "states"})}};
        }
        return selectFields(fields, {"item", "mData"});
    }
    if (id == "Banner") {
        return selectFields(fields, {"Base", "Patterns", "Type"});
    }
    if (id == "DecoratedPot") {
        return selectFields(fields, {"sherds", "Sherds"});
    }
    if (id == "Skull") {
        return selectFields(fields, {"Rotation", "SkullType"});
    }
    if (id == "Cauldron") {
        return selectFields(fields, {"CustomColor", "PotionId", "PotionType"});
    }
    if (id == "Lectern" && (fields.contains("book") || fields.contains("Book"))) {
        return {{"hasBook", true}};
    }
    if (id == "Chest" && fields.contains("pairx") && fields.contains("pairz")) {
        const auto dx = fields.at("pairx").integer(nbt::Type::Int) - x;
        const auto dz = fields.at("pairz").integer(nbt::Type::Int) - z;
        if (std::abs(dx) + std::abs(dz) == 1) {
            return {{"dx", dx}, {"dz", dz}};
        }
    }
    return nullptr;
}
} // namespace

// A stale one-way link after editing a map must not leave a half chest.
bool pairedChest(const Dimension& dimension, Pos sub, uint16_t index, const Json& entity) {
    const int dx = entity.at("dx"), dz = entity.at("dz");
    const int x = (index >> 8) + dx, z = ((index >> 4) & 15) + dz;
    const Pos other{sub.x + divide(x, 16), sub.y, sub.z + divide(z, 16)};
    auto group = dimension.entities.find(other);
    if (group == dimension.entities.end() || !dimension.records.contains(other)) {
        return false;
    }
    auto neighbour = group->second.find(uint16_t(((x & 15) << 8) | ((z & 15) << 4) | (index & 15)));
    if (neighbour == group->second.end()) {
        return false;
    }
    const auto& link = neighbour->second;
    return link.at("id") == "Chest" && link.at("dx") == -dx && link.at("dz") == -dz;
}

bool matchesBlockEntity(std::string_view name, const Json& entity) {
    if (name.starts_with("minecraft:")) {
        name.remove_prefix(10);
    } else if (name.find(':') != name.npos) {
        return false;
    }
    const auto& id = entity.at("id");
    return ((id == "Sign" || id == "HangingSign") && name.ends_with("_sign")) ||
           (id == "Chest" && (name == "chest" || name == "trapped_chest")) ||
           (id == "Skull" && (name.ends_with("_skull") || name.ends_with("_head") || name == "skull")) ||
           (id == "Banner" && name.ends_with("_banner")) || (id == "FlowerPot" && name == "flower_pot") ||
           (id == "DecoratedPot" && name == "decorated_pot") || (id == "Cauldron" && name == "cauldron") ||
           (id == "Lectern" && name == "lectern");
}

void readBlockEntities(
    Dimension& dimension, int cx, int cz, Bytes data, bool strict, std::vector<std::string>& notes) {
    // A 0x31 column contains consecutive named little-endian root compounds, not an NBT list.
    try {
        ensure(data.size() <= 16777216, "Oversized block entity record");
        while (!data.empty()) {
            size_t used = 0;
            auto tag = nbt::readLittleEndian(data, used);
            data = data.subspan(used);
            auto coord = [&](const char* key) {
                return int(tag.require(key).integer(nbt::Type::Int));
            };
            int x = coord("x"), y = coord("y"), z = coord("z");
            if (x < cx * 16 || x >= cx * 16 + 16 || z < cz * 16 || z >= cz * 16 + 16 || y < -2048 ||
                y > 2047) {
                continue;
            }
            auto id = tag.require("id").text();
            if (id.starts_with("minecraft:")) {
                id.erase(0, 10);
            }
            auto visual = appearance(tag.fields(), id, x, z);
            if (visual.empty()) {
                continue;
            }
            visual["id"] = id;
            const auto index = uint16_t(((x & 15) << 8) | ((z & 15) << 4) | (y & 15));
            dimension.entities[{cx, divide(y, 16), cz}][index] = std::move(visual);
        }
    } catch (const std::exception& error) {
        if (strict) {
            throw;
        }
        if (notes.size() < 128) {
            notes.push_back("Block entities at chunk " + std::to_string(cx) + "," + std::to_string(cz) +
                            ": " + error.what());
        }
    }
}
} // namespace mp
