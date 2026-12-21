#include "blocks/block_model_internal.hpp"
#include "blocks/image.hpp"
#include <charconv>
#include <cctype>
#include <fstream>
#include <locale>
#include <map>
#include <set>
#include <sstream>

namespace mp::blocks {
namespace fs = std::filesystem;
using namespace detail;

namespace {
std::string utf8(const fs::path& p) {
    auto s = p.generic_u8string();
    return {s.begin(), s.end()};
}

Json loadJson(const fs::path& f) {
    std::ifstream input(f, std::ios::binary);
    if (!input || fs::file_size(f) > (128ull << 20)) {
        throw std::runtime_error("Cannot read block resource: " + utf8(f));
    }
    std::string text{std::istreambuf_iterator<char>(input), {}};
    // JSONC: retain positions for parse diagnostics. Ignore punctuation inside strings/comments.
    bool quoted = false;
    size_t comma = std::string::npos;
    for (size_t i = 0; i < text.size(); ++i) {
        char c = text[i];
        if (quoted) {
            if (c == '\\') {
                ++i;
            } else if (c == '"') {
                quoted = false;
            }
            continue;
        }
        if (c == '"') {
            quoted = true;
            comma = std::string::npos;
            continue;
        }
        if (c == '/' && i + 1 < text.size() && text[i + 1] == '/') {
            while (i < text.size() && text[i] != '\n') {
                text[i++] = ' ';
            }
            continue;
        }
        if (c == '/' && i + 1 < text.size() && text[i + 1] == '*') {
            auto end = text.find("*/", i + 2);
            if (end == text.npos) {
                throw std::runtime_error("Unclosed comment in " + utf8(f));
            }
            for (; i < end + 2; ++i) {
                if (text[i] != '\n') {
                    text[i] = ' ';
                }
            }
            --i;
            continue;
        }
        if (std::isspace(static_cast<unsigned char>(c))) {
            continue;
        }
        if ((c == ']' || c == '}') && comma != text.npos) {
            text[comma] = ' ';
        }
        comma = c == ',' ? i : text.npos;
    }
    try {
        return Json::parse(text);
    } catch (const std::exception& e) {
        throw std::runtime_error(utf8(f) + ": " + e.what());
    }
}

std::string qualified(std::string id) {
    return id.find(':') == id.npos ? "minecraft:" + id : id;
}

fs::path child(const fs::path& root, const std::string& relative) {
    auto path = fs::path(std::u8string(relative.begin(), relative.end()));
    if (path.empty() || path.is_absolute() || path.has_root_name() || relative.find(':') != relative.npos) {
        throw std::runtime_error("Invalid pack-relative resource path: " + relative);
    }
    auto resolved = fs::weakly_canonical(root / path);
    auto check = resolved.lexically_relative(root);
    if (check.empty() || check.is_absolute() || *check.begin() == "..") {
        throw std::runtime_error("Resource escapes pack: " + relative);
    }
    return resolved;
}

std::vector<fs::path> jsonFiles(const fs::path& dir) {
    std::vector<fs::path> files;
    if (fs::is_directory(dir)) {
        for (const auto& f : fs::recursive_directory_iterator(dir)) {
            if (f.is_regular_file() && f.path().extension() == ".json") {
                files.push_back(f.path());
            }
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}

class Condition {
  public:
    Condition(std::string text, const Json& states, std::uint8_t connected)
        : text_(std::move(text))
        , states_(states)
        , connected_(connected) {
    }

    bool evaluate() {
        auto value = logicalOr();
        skip();
        if (i_ != text_.size()) {
            fail();
        }
        return truth(value);
    }

  private:
    std::string text_;
    const Json& states_;
    std::uint8_t connected_;
    size_t i_ = 0;

    void skip() {
        while (i_ < text_.size() && std::isspace(static_cast<unsigned char>(text_[i_]))) {
            ++i_;
        }
    }

    [[noreturn]] void fail() const {
        throw std::runtime_error("Unsupported block condition: " + text_);
    }

    bool take(const char* symbol) {
        skip();
        size_t length = std::char_traits<char>::length(symbol);
        if (text_.compare(i_, length, symbol)) {
            return false;
        }
        i_ += length;
        return true;
    }

    std::string literal() {
        skip();
        if (i_ >= text_.size() || (text_[i_] != '\'' && text_[i_] != '"')) {
            fail();
        }
        char delim = text_[i_++];
        auto end = text_.find(delim, i_);
        if (end == text_.npos) {
            fail();
        }
        auto s = text_.substr(i_, end - i_);
        i_ = end + 1;
        return s;
    }

    static bool truth(const Json& v) {
        if (v.is_boolean()) {
            return v.get<bool>();
        }
        if (v.is_number()) {
            return v.get<double>() != 0;
        }
        throw std::runtime_error("Expected a boolean block condition");
    }

    Json atom() {
        skip();
        if (i_ == text_.size()) {
            fail();
        }
        if (take("!")) {
            return !truth(atom());
        }
        if (take("(")) {
            auto a = logicalOr();
            if (!take(")")) {
                fail();
            }
            return a;
        }
        if (text_[i_] == '\'' || text_[i_] == '"') {
            return literal();
        }
        if (take("true")) {
            return true;
        }
        if (take("false")) {
            return false;
        }
        if (take("query.block_state") || take("q.block_state") || take("query.block_property") ||
            take("q.block_property")) {
            if (!take("(")) {
                fail();
            }
            auto key = literal();
            if (!take(")")) {
                fail();
            }
            if (!states_.contains(key)) {
                throw std::runtime_error("Missing state for block condition: " + key);
            }
            return states_.at(key);
        }
        // NetEase netease:connection: 0 down, 1 up, 2 north, 3 south, 4 west, 5 east
        if (take("query.is_connect") || take("q.is_connect")) {
            if (!take("(")) {
                fail();
            }
            skip();
            int side = -1;
            auto parsed = std::from_chars(text_.data() + i_, text_.data() + text_.size(), side);
            if (parsed.ec != std::errc() || side < 0 || side > 5) {
                fail();
            }
            i_ = size_t(parsed.ptr - text_.data());
            if (!take(")")) {
                fail();
            }
            return bool(connected_ >> side & 1);
        }
        return number();
    }

    double number() {
        const auto remaining = std::string_view(text_).substr(i_);
        const auto token = remaining.substr(0, remaining.find_first_not_of("-+0123456789.eE"));
        if (token.empty() || token.front() == '+') {
            fail();
        }

        // Most block states are small integers. Even older libc++ supports integer from_chars.
        int integer = 0;
        const auto end = token.data() + token.size();
        const auto parsed = std::from_chars(token.data(), end, integer);
        if (parsed.ec == std::errc() && parsed.ptr == end) {
            i_ += token.size();
            return integer;
        }

        // Xcode 16 lacks floating-point from_chars. Pack numbers always use a decimal point.
        std::istringstream input{std::string(token)};
        input.imbue(std::locale::classic());
        double value = 0;
        if (!(input >> value) || !input.eof() || !std::isfinite(value)) {
            fail();
        }
        const auto mantissa = token.substr(0, token.find_first_of("eE"));
        if (value == 0 && mantissa.find_first_of("123456789") != std::string_view::npos) {
            fail(); // Underflow must not turn a nonzero condition into false.
        }
        i_ += token.size();
        return value;
    }

    Json comparison() {
        auto lhs = atom();
        for (auto op : {"==", "!=", ">=", "<=", ">", "<"}) {
            if (take(op)) {
                auto rhs = atom();
                // TAG_Byte is used both for numerical metadata and boolean block states.
                if (lhs.is_boolean() && rhs.is_number()) {
                    lhs = int(lhs.get<bool>());
                }
                if (rhs.is_boolean() && lhs.is_number()) {
                    rhs = int(rhs.get<bool>());
                }
                if (op == std::string_view("==")) {
                    return lhs == rhs;
                }
                if (op == std::string_view("!=")) {
                    return lhs != rhs;
                }
                if (!lhs.is_number() || !rhs.is_number()) {
                    fail();
                }
                if (op == std::string_view(">=")) {
                    return lhs >= rhs;
                }
                if (op == std::string_view("<=")) {
                    return lhs <= rhs;
                }
                if (op == std::string_view(">")) {
                    return lhs > rhs;
                }
                return lhs < rhs;
            }
        }
        return lhs;
    }

    Json logicalAnd() {
        auto value = comparison();
        while (take("&&")) {
            auto other = comparison();
            value = truth(value) && truth(other);
        }
        return value;
    }

    Json logicalOr() {
        auto value = logicalAnd();
        while (take("||")) {
            auto other = logicalAnd();
            value = truth(value) || truth(other);
        }
        return value;
    }
};

std::string faceTexture(const Json& block, int face) {
    auto it = block.find("textures");
    if (it == block.end()) {
        return {};
    }
    if (it->is_string()) {
        return it->get<std::string>();
    }
    if (it->is_object()) {
        if (it->contains(faceNames[face])) {
            return it->at(faceNames[face]).get<std::string>();
        }
        if (face != 2 && face != 3 && it->contains("side")) {
            return it->at("side").get<std::string>();
        }
        return it->value("all", it->value("*", ""));
    }
    throw std::runtime_error("Unsupported block face texture assignment");
}

std::string renderMethod(std::string name) {
    // *_to_opaque switch to opaque only at distance; previews are close-up, so use the near method
    if (name == "blend_to_opaque") {
        return "blend";
    }
    if (name == "alpha_test_to_opaque") {
        return "alpha_test";
    }
    if (name == "alpha_test_single_sided_to_opaque") {
        return "alpha_test_single_sided";
    }
    if (name == "opaque" || name == "alpha_test" || name == "alpha_test_single_sided" ||
        name == "double_sided" || name == "blend") {
        return name;
    }
    throw std::runtime_error("Unsupported block render method: " + name);
}

std::array<float, 4> color(const std::string& hex) {
    if (hex.size() != 7 || hex[0] != '#') {
        throw std::runtime_error("Unsupported texture tint: " + hex);
    }
    unsigned rgb = 0;
    auto end = std::from_chars(hex.data() + 1, hex.data() + 7, rgb, 16);
    if (end.ec != std::errc() || end.ptr != hex.data() + 7) {
        throw std::runtime_error("Invalid texture tint: " + hex);
    }
    return {((rgb >> 16) & 255) / 255.f, ((rgb >> 8) & 255) / 255.f, (rgb & 255) / 255.f, 1};
}

// Pick the texture array entry that the game's hard-coded renderer uses for this block
std::size_t textureVariant(const std::string& ref, const std::string& name, const Json& states) {
    if (ref == "door_lower" || ref == "door_upper") {
        static const std::map<std::string, std::size_t, std::less<>> doors{
            {"wooden_door", 0}, {"spruce_door", 1},   {"birch_door", 2}, {"jungle_door", 3},
            {"acacia_door", 4}, {"dark_oak_door", 5}, {"iron_door", 6}};
        auto it = doors.find(name);
        return it == doors.end() ? 0 : it->second;
    }
    if (ref == "frosted_ice") {
        return std::clamp(stateNumber(states, "age"), 0, 3);
    }
    if (ref == "farmland") {
        return stateNumber(states, "moisturized_amount") == 0 ? 1 : 0;
    }
    if (ref == "barrel_top") {
        return stateNumber(states, "open_bit") ? 1 : 0;
    }
    // pumpkin_face lists the carved face first and the lit face second
    if (ref == "pumpkin_face") {
        return name == "lit_pumpkin" ? 1 : 0;
    }
    return 0;
}

Json materialInstance(const Json& table, std::string key, int face) {
    if (!table.is_object()) {
        throw std::runtime_error("Invalid material_instances");
    }
    if (!table.contains(key)) {
        key = table.contains(faceNames[face]) ? faceNames[face] : "*";
    }
    if (!table.contains(key)) {
        return Json::object();
    }
    std::set<std::string> seen;
    while (table.at(key).is_string()) {
        if (!seen.insert(key).second) {
            throw std::runtime_error("Cyclic material alias: " + key);
        }
        key = table.at(key).get<std::string>();
    }
    return table.at(key);
}
} // namespace

namespace detail {
bool matches(const Json& expression, const Json& states, std::uint8_t connected) {
    if (expression.is_boolean()) {
        return expression.get<bool>();
    }
    if (expression.is_number()) {
        return expression.get<double>() != 0;
    }
    return Condition(expression.get<std::string>(), states, connected).evaluate();
}
} // namespace detail

namespace {
struct PackTables {
    std::map<std::string, Json> blocks, terrain;
    std::set<std::string> animated;

    void merge(Json table, Json atlas, const Json& flipbooks) {
        if (!table.is_null()) {
            for (auto& [id, b] : table.items()) {
                if (id == "format_version") {
                    continue;
                }
                auto key = qualified(id);
                // Modern and legacy names denote the same block across pack layers.
                // Normalize stateless aliases at registration, without collapsing metadata variants.
                if (key == "minecraft:iron_chain" || key == "minecraft:sea_lantern" ||
                    key == "minecraft:grass_block" || key == "minecraft:oak_door" ||
                    key == "minecraft:oak_trapdoor" || key == "minecraft:dirt_path") {
                    key = "minecraft:" + legacyName(key.substr(10), Json::object());
                }
                blocks[key] = std::move(b);
            }
        }
        if (!atlas.is_null()) {
            for (auto& [id, texture] : atlas.at("texture_data").items()) {
                terrain[id] = std::move(texture);
            }
        }
        if (flipbooks.is_array()) {
            for (const auto& entry : flipbooks) {
                if (entry.contains("flipbook_texture")) {
                    animated.insert(entry.at("flipbook_texture").get<std::string>());
                }
            }
        }
    }
};

Json embeddedJson(std::string_view name) {
    const auto* entry = embeddedFile(name);
    if (!entry) {
        throw std::runtime_error("Missing embedded resource: " + std::string(name));
    }
    return Json::parse(entry->bytes.begin(), entry->bytes.end());
}

const PackTables& baseTables() {
    static const auto tables = [] {
        PackTables result;
        result.merge(embeddedJson("blocks.json"), embeddedJson("textures/terrain_texture.json"),
                     embeddedJson("textures/flipbook_textures.json"));
        return result;
    }();
    return tables;
}
} // namespace

struct BlockAssets::Data {
    std::vector<fs::path> roots;
    std::unique_ptr<PackTables> overrides;
    std::map<std::string, Json> behavior;
    mutable std::map<std::string, TextureRef> textureFiles;
    mutable std::map<TextureRef, std::array<float, 4>> colormapColors;
    mutable std::map<fs::path, std::map<std::string, Json>> geometryCatalog;
    mutable std::map<fs::path, std::string> malformedModels;

    const PackTables& tables() const {
        return overrides ? *overrides : baseTables();
    }

    void readPack(const fs::path& dir) {
        if (!fs::is_directory(dir)) {
            throw std::runtime_error("Resource pack folder not found: " + utf8(dir));
        }
        auto rp = fs::canonical(dir);
        roots.push_back(rp);
        auto optionalJson = [&](const char* name) {
            const auto file = child(rp, name);
            return fs::is_regular_file(file) ? loadJson(file) : Json{};
        };
        if (!overrides) {
            overrides = std::make_unique<PackTables>(baseTables());
        }
        overrides->merge(optionalJson("blocks.json"), optionalJson("textures/terrain_texture.json"),
                         optionalJson("textures/flipbook_textures.json"));
    }

    void readBehavior(const fs::path& dir) {
        if (!fs::is_directory(dir)) {
            throw std::runtime_error("Behavior pack folder not found: " + utf8(dir));
        }
        const auto root = fs::canonical(dir);
        for (auto folder : {"blocks", "netease_blocks"}) {
            for (auto& f : jsonFiles(child(root, folder))) {
                auto doc = loadJson(child(root, utf8(f.lexically_relative(root))));
                if (!doc.contains("minecraft:block")) {
                    continue;
                }
                const auto& b = doc.at("minecraft:block");
                std::string id = b.at("description").at("identifier");
                behavior[qualified(id)] = b;
            }
        }
    }

    const Json& findGeometry(const std::string& name, bool netease) const {
        std::string key = (netease ? "n:" : "b:") + name;
        for (auto root = roots.rbegin(); root != roots.rend(); ++root) {
            for (auto folder :
                 (netease ? std::vector<std::string>{"models/netease_block"}
                          : std::vector<std::string>{"models/blocks", "models/block", "models/entity"})) {
                auto dir = child(*root, folder);
                auto [it, added] = geometryCatalog.try_emplace(dir);
                if (added) {
                    for (auto& f : jsonFiles(dir)) {
                        try {
                            auto doc = loadJson(child(*root, utf8(f.lexically_relative(*root))));
                            if (netease && doc.contains("netease:block_geometry")) {
                                auto& g = doc.at("netease:block_geometry");
                                std::string id = g.at("description").at("identifier");
                                it->second["n:" + id] = std::move(g);
                            } else if (doc.contains("minecraft:geometry")) {
                                for (auto& g : doc.at("minecraft:geometry")) {
                                    std::string id = g.at("description").at("identifier");
                                    it->second["b:" + id] = std::move(g);
                                }
                            }
                        } catch (const std::exception& e) {
                            malformedModels[f] = e.what();
                        }
                    }
                }
                if (auto found = it->second.find(key); found != it->second.end()) {
                    return found->second;
                }
            }
        }
        std::string details =
            malformedModels.empty() ? "" : "; unindexed model: " + malformedModels.begin()->second;
        throw std::runtime_error("Missing block geometry " + name + details);
    }

    TextureRef textureFile(const std::string& ref) const {
        if (auto hit = textureFiles.find(ref); hit != textureFiles.end()) {
            return hit->second;
        }
        for (auto root = roots.rbegin(); root != roots.rend(); ++root) {
            auto file = child(*root, ref);
            if (file.has_extension() && fs::is_regular_file(file)) {
                return textureFiles[ref] = {file};
            }
            for (auto ext : {".png", ".tga", ".jpg", ".jpeg", ".bmp"}) {
                auto candidate = child(*root, ref + ext);
                if (fs::is_regular_file(candidate)) {
                    return textureFiles[ref] = {candidate};
                }
            }
        }
        auto* entry = embeddedFile(ref);
        if (!entry) {
            entry = embeddedFile(ref + ".png");
        }
        if (!entry) {
            entry = embeddedFile(ref + ".tga");
        }
        return textureFiles[ref] = {{}, entry};
    }

    std::array<float, 4> biomeColor(const std::string& key, const char* fallback) const {
        auto file = textureFile(key);
        if (file.empty()) {
            if (!fallback) {
                throw std::runtime_error("Missing biome colormap: " + key);
            }
            return color(fallback);
        }
        if (auto hit = colormapColors.find(file); hit != colormapColors.end()) {
            return hit->second;
        }
        std::string error;
        auto image = decodeImage(file, error);
        if (!error.empty()) {
            throw std::runtime_error(error);
        }
        // The shared material table has no per-column biome. Sample the pack colormap at plains temperature
        // and downfall.
        size_t x = std::lround((image.width - 1) * .2), y = std::lround((image.height - 1) * .68);
        const auto* rgba = image.rgba.data() + (y * image.width + x) * 4;
        return colormapColors[file] = {rgba[0] / 255.f, rgba[1] / 255.f, rgba[2] / 255.f, 1};
    }

    BlockSurface surface(std::string ref,
                         std::string method,
                         const std::string& name,
                         int face,
                         const Json& states,
                         BlockModel& model) const {
        BlockSurface out;
        out.renderMethod = renderMethod(method);
        const auto& terrain = tables().terrain;
        auto it = terrain.find(ref);
        if (it == terrain.end() && ref.starts_with("minecraft:")) {
            it = terrain.find(ref.substr(10));
        }
        Json tex;
        if (it != terrain.end()) {
            tex = it->second.at("textures");
        } else if (ref.starts_with("textures/")) {
            tex = ref;
        } else {
            note(model, "Missing terrain texture key: " + ref, "MISSING_TEXTURE");
            return out;
        }
        if (tex.is_array()) {
            if (tex.empty()) {
                note(model, "Empty terrain texture: " + ref, "MISSING_TEXTURE");
                return out;
            }
            auto selected = tex.at(std::min(textureVariant(ref, name, states), tex.size() - 1));
            tex = std::move(selected);
        }
        if (tex.is_object()) {
            if (tex.contains("overlay_color")) {
                out.tint = color(tex.at("overlay_color"));
                out.tintMask = true;
            }
            if (tex.contains("tint_color")) {
                out.tint = color(tex.at("tint_color"));
            }
            if (tex.contains("variations")) {
                const auto& v = tex.at("variations").at(0);
                auto first = v.is_string() ? v : v.at("path");
                tex = std::move(first);
                note(model, "Uses the first authored random texture variation: " + ref,
                     "TEXTURE_VARIATION");
            } else {
                auto path = tex.at("path");
                tex = std::move(path);
            }
        }
        std::string path = tex.get<std::string>();
        out.texture = textureFile(path);
        if (out.texture.empty()) {
            note(model, "Missing texture file: " + path, "MISSING_TEXTURE");
        }
        out.firstFrame = tables().animated.contains(path);
        if ((name == "grass" && (face == 3 || out.tintMask)) || name == "short_grass" || name == "fern" ||
            name == "tall_grass" || name == "large_fern") {
            out.tint = biomeColor("textures/colormap/grass", "#92BC59");
        } else if (name == "spruce_leaves") {
            out.tint = biomeColor("textures/colormap/evergreen", "#619961");
        } else if (name == "birch_leaves") {
            out.tint = biomeColor("textures/colormap/birch", "#80A755");
        } else if (name == "mangrove_leaves") {
            out.tint = biomeColor("textures/colormap/mangrove_swamp_foliage", "#8DB127");
        } else if (name == "oak_leaves" || name == "dark_oak_leaves" || name == "jungle_leaves" ||
                   name == "acacia_leaves" || name == "vine") {
            out.tint = biomeColor("textures/colormap/foliage", "#77AB2F");
        }
        if (name == "water" || name == "flowing_water") {
            out.tint = color("#3F76E4");
            out.tint[3] = .68f;
        }
        return out;
    }
};

BlockAssets::BlockAssets(const std::vector<fs::path>& rp, const std::vector<fs::path>& bp)
    : data_(std::make_shared<Data>()) {
    for (const auto& d : rp) {
        data_->readPack(d);
    }
    for (const auto& d : bp) {
        data_->readBehavior(d);
    }
}

TextureRef BlockAssets::textureFile(const std::string& reference) const {
    return data_->textureFile(reference);
}

BlockModel BlockAssets::resolve(const std::string& identifier,
                                const Json& states,
                                std::uint8_t neighbours,
                                StairCorner corner,
                                std::uint8_t connected,
                                const Json& entity) const {
    static const std::string unregistered = "Unregistered block: ";
    BlockModel model;
    const auto id = qualified(identifier);
    bool vanilla = id.starts_with("minecraft:");
    std::string name = vanilla ? legacyName(id.substr(10), states) : id;
    if (vanilla && (name == "air" || name == "cave_air" || name == "void_air" || name == "structure_void" ||
                    name == "barrier" || name.starts_with("light_block"))) {
        model.invisible = true;
        return model;
    }
    try {
        auto key = vanilla ? "minecraft:" + name : id;
        const auto& blocks = data_->tables().blocks;
        auto found = blocks.find(key);
        if (found == blocks.end()) {
            found = blocks.find(id);
        }
        auto b = data_->behavior.find(id);
        auto file = [&](const std::string& key) {
            return data_->textureFile(key);
        };
        if (found == blocks.end() && b == data_->behavior.end()) {
            // Some vanilla entity skins have no terrain entry at all.
            if (vanilla && entityShape(model, name, states, entity, file, *this)) {
                applyTransform(model, {});
                return model;
            }
            throw std::runtime_error(unregistered + id);
        }
        const Json empty = Json::object();
        const auto& block = found == blocks.end() ? empty : found->second;
        Json components = empty, effective = states;
        if (b != data_->behavior.end()) {
            auto declared = b->second.at("description").value("states", empty);
            for (auto& [state, allowed] : declared.items()) {
                if (!effective.contains(state) && allowed.is_array() && !allowed.empty()) {
                    effective[state] = allowed.front();
                }
            }
            components = b->second.value("components", empty);
            for (auto& v : b->second.value("permutations", Json::array())) {
                if (matches(v.at("condition"), effective, connected)) {
                    components.update(v.at("components"));
                }
            }
        }
        if (components.contains("netease:connection")) {
            for (const auto& other : components.at("netease:connection").value("blocks", Json::array())) {
                model.connectBlocks.push_back(qualified(other.get<std::string>()));
            }
        }
        std::string method = vanilla ? defaultMethod(name) : "opaque";
        if (components.contains("netease:render_layer")) {
            auto value = components.at("netease:render_layer").at("value");
            method = value == "alpha" || value == "optionalAlpha" ? "alpha_test" : value.get<std::string>();
        }
        bool netease = block.contains("netease_model");
        std::string geometryId;
        Json boneVisibility = empty;
        if (netease) {
            auto ref = block.at("netease_model");
            if (ref.is_string()) {
                geometryId = ref.get<std::string>();
            } else {
                throw std::runtime_error("Unsupported NetEase model variant assignment");
            }
        } else if (components.contains("minecraft:geometry")) {
            const auto& ref = components.at("minecraft:geometry");
            if (ref.is_string()) {
                geometryId = ref.get<std::string>();
            } else {
                geometryId = ref.at("identifier").get<std::string>();
                boneVisibility = ref.value("bone_visibility", empty);
            }
        }
        bool full = geometryId.empty() || geometryId == "minecraft:geometry.full_block" ||
                    geometryId == "minecraft:geometry.full_block_with_picking";
        const Json* geom = full || geometryId == "customblocks:web_preset"
                               ? nullptr
                               : &data_->findGeometry(geometryId, netease);
        auto instances = components.value("minecraft:material_instances", empty);
        auto textures = block.value("model_textures", Json::array());
        if (geom && netease && textures.empty()) {
            textures = geom->at("description").at("textures");
        }
        auto lookup = [&](int face, std::string slot, int texture) {
            auto mat = materialInstance(instances, slot, face);
            std::string tex;
            if (netease && !textures.empty()) {
                tex = textures.at(texture).get<std::string>();
            } else {
                tex = mat.value("texture", faceTexture(block, face));
            }
            auto surface =
                data_->surface(tex, mat.value("render_method", method), name, face, states, model);
            surface.faceDimming = mat.value("face_dimming", true);
            if (block.contains("use_colormap")) {
                auto map = block.at("use_colormap");
                if (map.is_object()) {
                    auto selected = map.value("overworld", map.value("default", ""));
                    map = selected;
                }
                surface.tint = data_->biomeColor(map.get<std::string>(), nullptr);
            }
            return surface;
        };
        if (geom) {
            geometry(
                model, *geom, netease, lookup,
                [&](const Json& test) {
                    return matches(test, effective, connected);
                },
                boneVisibility);
        } else if (!(vanilla && geometryId.empty() &&
                     entityShape(model, name, states, entity, file, *this))) {
            Faces faces;
            for (int f = 0; f < 6; ++f) {
                faces[f] = lookup(f, faceNames[f], 0);
            }
            if (geometryId == "customblocks:web_preset") {
                vanillaShape(model, "web", states, faces, neighbours);
            } else if (vanilla && geometryId.empty()) {
                auto extra = [&](const std::string& ref) {
                    return data_->surface(ref, method, name, 3, states, model);
                };
                if (name.ends_with("wall_sign") || name.ends_with("standing_sign") ||
                    name.ends_with("hanging_sign")) {
                    signShape(model, name, states, entity, faces, file);
                } else {
                    vanillaShape(model, name, states, faces, neighbours, corner, extra, entity);
                }
            } else {
                box(model, {0, 0, 0}, {1, 1, 1}, faces);
                model.occludes = true;
            }
        }
        if (!model.connectionGroup.empty() ||
            std::any_of(model.triangles.begin(), model.triangles.end(), [](const auto& t) {
                return t.surface.renderMethod != "opaque";
            })) {
            model.occludes = false;
        }
        if (components.contains("netease:face_directional")) {
            auto type = components.at("netease:face_directional").value("type", "");
            V3 rotation{};
            if (type == "direction") {
                constexpr float dir[] = {180, 90, 0, -90};
                rotation[1] = dir[std::clamp(states.value("direction", 0), 0, 3)];
            } else if (type == "facing_direction") {
                constexpr V3 dir[] = {{-90, 0, 0}, {90, 0, 0}, {0, 0, 0},
                                      {0, 180, 0}, {0, 90, 0}, {0, -90, 0}};
                rotation = dir[std::clamp(states.value("facing_direction", 2), 0, 5)];
            } else {
                note(model, "Unsupported NetEase face_directional type: " + type, "UNSUPPORTED_COMPONENT");
            }
            applyTransform(model, transform({.5f, .5f, .5f}, rotation));
        }
        if (block.contains("client_entity")) {
            note(model, "Animated client block entity rendering requires game state", "BLOCK_ENTITY_STATE");
        }
        if (components.contains("minecraft:transformation")) {
            const auto& t = components.at("minecraft:transformation");
            V3 center{.5f, .5f, .5f};
            auto pivot = [&](std::string key) {
                auto v = vec3(t.value(key, Json({0, 0, 0})));
                for (int i = 0; i < 3; ++i) {
                    v[i] += center[i];
                }
                return v;
            };
            auto scale = vec3(t.value("scale", Json({1, 1, 1})));
            auto translation = vec3(t.value("translation", Json({0, 0, 0})));
            auto rotate =
                transform(pivot("rotation_pivot"), vec3(t.value("rotation", Json({0, 0, 0}))), translation);
            applyTransform(model, rotate.compose(transform(pivot("scale_pivot"), {}, {}, scale)));
            model.occludes = false;
        } else {
            applyTransform(model, {});
        }
        if (model.triangles.empty()) {
            model.invisible = true;
        }
    } catch (const std::exception& error) {
        model = {};
        std::string message = error.what();
        note(model, id + ": " + message,
             message.starts_with(unregistered) ? "UNREGISTERED_BLOCK" : "BLOCK_RESOURCE_ERROR");
        box(model, {0, 0, 0}, {1, 1, 1}, Faces{});
        applyTransform(model, {});
    }
    return model;
}
} // namespace mp::blocks
