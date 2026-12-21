#include "entities.hpp"
#include "blocks/block_model_internal.hpp"
#include "terrain/special_blocks.hpp"
#include "storage/block_entities.hpp"
#include <leveldb/db.h>
#include <fstream>
#include <stb_image_write.h>

namespace fixture {
using namespace mp;

namespace {
void texture(const Path& path,
             int size,
             bool letters = false,
             std::array<uint8_t, 4> color = {255, 255, 255, 255}) {
    fs::create_directories(path.parent_path());
    std::vector<uint8_t> pixels(size * size * 4);
    for (size_t i = 0; i < pixels.size(); i += 4) {
        std::copy(color.begin(), color.end(), pixels.begin() + i);
    }
    if (letters) {
        for (int y = 0; y < size; ++y) {
            for (int x = 0; x < size; ++x) {
                if (((x / 8) % 2 == 0) != (x % 8 < 4)) {
                    pixels[(x + y * size) * 4 + 3] = 0;
                }
            }
        }
    }
    std::ofstream out(path, std::ios::binary);
    auto emit = [](void* stream, void* bytes, int count) {
        static_cast<std::ofstream*>(stream)->write(static_cast<char*>(bytes), count);
    };
    ensure(stbi_write_png_to_func(emit, &out, size, size, 4, pixels.data(), size * 4) && out.good(),
           "Cannot write test pack");
}

void stringTag(std::string& data, const std::string& value) {
    auto size = uint16_t(value.size());
    data.append(reinterpret_cast<const char*>(&size), 2);
    data += value;
}
} // namespace

void makeFlatIcePack(const Path& pack) {
    // The seam test measures colour discontinuities, not the noise in vanilla ice.
    texture(pack / "textures/blocks/flat_ice.png", 16, false, {157, 201, 237, 190});
    texture(pack / "textures/blocks/flat_water.png", 16);
    std::ofstream(pack / "blocks.json")
        << R"({"ice":{"textures":"textures/blocks/flat_ice"},"water":{"textures":"textures/blocks/flat_water"}})";
}

void makePack(const Path& game) {
    auto pack = game / "resource_packs/vanilla";
    texture(pack / "textures/blocks/test.png", 16);
    texture(pack / "textures/blocks/cap.png", 16);
    texture(pack / "textures/blocks/cracked.png", 16);
    texture(pack / "font/default8.png", 128, true);
    texture(pack / "textures/entity/chest/normal.png", 64);
    texture(pack / "textures/entity/chest/double_normal.png", 128);
    texture(pack / "textures/entity/banner/banner_base.png", 64);
    texture(pack / "textures/entity/banner/banner_cross.png", 64);
    std::ofstream(pack / "blocks.json")
        << R"({"standing_sign":{"textures":"test"},"stone":{"textures":"test"},"portal":{"textures":"test"},
               "bamboo_mosaic":{"textures":"test"},"ice":{"textures":"test"},"packed_ice":{"textures":"test"},
               "blue_ice":{"textures":"test"},"frosted_ice":{"textures":"frosted_ice"},
               "basalt":{"textures":{"up":"cap","down":"cap","side":"test"}}})";
    std::ofstream(pack / "textures/terrain_texture.json")
        << R"({"texture_data":{"test":{"textures":"textures/blocks/test"},"cap":{"textures":"textures/blocks/cap"},
               "frosted_ice":{"textures":["textures/blocks/test","textures/blocks/test",
                                          "textures/blocks/test","textures/blocks/cracked"]}}})";
}

void writeSign(const Path& world, const std::string& text, bool create) {
    leveldb::Options options;
    options.compression = leveldb::kZlibRawCompression;
    leveldb::DB* raw = nullptr;
    auto status = leveldb::DB::Open(options, utf(world / "db"), &raw);
    ensure(status.ok(), status.ToString());
    std::unique_ptr<leveldb::DB> db(raw);
    // The test block at (-1,-1,-1) is last in all three local dimensions.
    const std::string key(8, char(0xff));
    if (create) {
        std::string layer("\x09\x01\xff\x02", 4);
        layer.append(512, 0);
        layer.back() = char(0x80);
        layer.append("\x02\0\0\0", 4);
        for (auto name : {"minecraft:air", "minecraft:standing_sign"}) {
            layer.append("\x0a\0\0\x08", 4);
            stringTag(layer, "name");
            stringTag(layer, name);
            layer.push_back(0);
        }
        status = db->Put({}, key + "\x2f\xff", layer);
        ensure(status.ok(), status.ToString());
    }
    std::string data("\x0a\0\0\x08", 4);
    stringTag(data, "id");
    stringTag(data, "Sign");
    for (auto coordinate : {"x", "y", "z"}) {
        data.push_back(3);
        stringTag(data, coordinate);
        data.append(4, char(0xff));
    }
    data.push_back(10);
    stringTag(data, "FrontText");
    data.push_back(8);
    stringTag(data, "Text");
    stringTag(data, text);
    data.append(2, 0);
    status = db->Put({}, key + "\x31", data);
    ensure(status.ok(), status.ToString());
}

void checkModels(const Path& game) {
    const Json states = {{"age", 3}, {"lit", true}};
    using blocks::detail::matches;
    ensure(matches("q.block_state('age') >= 2.5 && q.block_state('age') == 30e-1", states),
           "Decimal or exponent changed the block-state comparison");
    ensure(matches("(-.5 < 0) && q.block_state('lit') == 1 && 2.5e+1 == 25", states),
           "Numeric condition consumed an adjacent operator");
    ensure(!matches("q.block_state('age') > 3.001 || 0.0e-8", states),
           "False numeric condition selected a block permutation");
    for (const auto* invalid : {"+1", "1,5", "1.2.3", "1e", "1e400", "1e-400", "nan", "inf"}) {
        bool rejected = false;
        try {
            matches(invalid, states);
        } catch (const std::runtime_error&) {
            rejected = true;
        }
        ensure(rejected, std::string("Invalid block condition accepted: ") + invalid);
    }

    const auto pack = game / "resource_packs/vanilla";
    blocks::BlockAssets assets({pack});
    auto model = [&](const std::string& name, const Json& entity) {
        return assets.resolve("minecraft:" + name, {{"minecraft:cardinal_direction", "south"}}, 0,
                              blocks::StairCorner::Straight, 0, entity);
    };
    ensure(model("bamboo_mosaic", nullptr).occludes, "Bamboo mosaic did not occlude its neighbour");
    for (const std::string name : {"ice", "frosted_ice", "packed_ice", "blue_ice"}) {
        const auto ice = assets.resolve("minecraft:" + name, {{"age", 3}});
        const bool solid = name == "packed_ice" || name == "blue_ice";
        ensure(ice.codes.empty() && ice.triangles.size() == 12 && ice.occludes == solid,
               "Incorrect ice volume: " + name);
        for (const auto& triangle : ice.triangles) {
            ensure(triangle.surface.renderMethod == (solid ? "opaque" : "blend"), "Incorrect ice layer");
            if (name == "frosted_ice") {
                ensure(triangle.surface.texture.path().filename() == "cracked.png",
                       "Frost age was ignored");
            }
        }
    }
    for (int axis = 0; axis < 3; ++axis) {
        const auto basalt =
            assets.resolve("minecraft:basalt", {{"pillar_axis", std::string(1, "xyz"[axis])}});
        ensure(basalt.codes.empty() && basalt.occludes && basalt.triangles.size() == 12,
               "Basalt was not treated as a solid cube");
        for (const auto& triangle : basalt.triangles) {
            const auto expected = triangle.boundary / 2 == axis ? "cap.png" : "test.png";
            ensure(triangle.boundary >= 0 && triangle.surface.texture.path().filename() == expected,
                   "Basalt end cap does not follow pillar_axis");
        }
    }
    ensure(!model("unknown_test_block", nullptr).codes.empty(), "Unknown block warning lost");
    const auto sign = model("standing_sign", {{"FrontText", {{"Text", "测"}}}});
    ensure(sign.codes.empty() && std::any_of(sign.triangles.begin(), sign.triangles.end(),
                                             [](const auto& tri) {
                                                 const auto& face = tri.surface;
                                                 return face.glyph == 0x4b && face.texture.embedded &&
                                                        face.texture.path().filename() == "glyph_6D.png";
                                             }),
           "A partial font pack did not fall back to the embedded Chinese glyph");
    const auto unsupported = model("standing_sign", {{"FrontText", {{"Text", "\U0001F30D"}}}});
    ensure(std::find(unsupported.codes.begin(), unsupported.codes.end(), "MISSING_GLYPH") !=
               unsupported.codes.end(),
           "Missing font warning lost");
    auto banner = model("wall_banner",
                        {{"Base", 15}, {"Patterns", Json::array({{{"Pattern", "cr"}, {"Color", 1}}})}});
    ensure(banner.codes.empty() && std::any_of(banner.triangles.begin(), banner.triangles.end(),
                                               [](const auto& tri) {
                                                   const auto& texture = tri.surface.texture;
                                                   return texture.embedded &&
                                                          texture.path().filename() == "planks_spruce.png";
                                               }),
           "Banner failed to use the embedded support texture");
    ensure(std::any_of(banner.triangles.begin(), banner.triangles.end(),
                       [](const auto& tri) {
                           const auto& face = tri.surface;
                           return face.texture.path().filename() == "banner_cross.png" &&
                                  face.renderMethod == "alpha_test" && face.tint[0] > face.tint[1];
                       }),
           "Banner cross missing or wrong dye");
    Dimension dimension;
    const Json link = {{"id", "Chest"}, {"dx", 1}, {"dz", 0}};
    dimension.records[{0, 0, 0}] = {};
    ensure(!pairedChest(dimension, {-1, 0, 0}, 0xf00, link), "Dangling chest link accepted");
    dimension.entities[{0, 0, 0}][0] = {{"id", "Chest"}, {"dx", -1}, {"dz", 0}};
    ensure(pairedChest(dimension, {-1, 0, 0}, 0xf00, link), "Pair lost across negative chunk boundary");
    for (int dx : {-1, 0, 1}) {
        auto chest = model("chest", {{"dx", dx}});
        float left = 1, right = 0;
        for (const auto& triangle : chest.triangles) {
            for (auto v : triangle.vertices) {
                left = std::min(left, v.x);
                right = std::max(right, v.x);
            }
        }
        ensure(left == (dx < 0 ? 0.f : .0625f) && right == (dx > 0 ? 1.f : .9375f),
               "Chest seam on wrong side");
    }
}
} // namespace fixture
