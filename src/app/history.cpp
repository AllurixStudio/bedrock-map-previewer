#include "app/history.hpp"
#include <cmath>
#include <fstream>
#include <random>

namespace mp {
namespace {
constexpr size_t capacity = 12;

std::string lens(Projection p) {
    if (p == Projection::Top) {
        return "top";
    }
    return p == Projection::Perspective ? "perspective" : "spatial";
}

Json serialize(const RecentMap& item) {
    const ViewPose& v = item.view;
    return {{"path", utf(item.path)},
            {"root", item.root},
            {"name", item.name},
            {"dimension", item.dimension},
            {"view", lens(v.mode)},
            {"from", lens(v.returnMode)},
            {"x", v.position.x},
            {"y", v.position.y},
            {"z", v.position.z},
            {"yaw", v.yaw},
            {"pitch", v.pitch},
            {"halfSpan", v.extent},
            {"orbitDistance", v.orbitDistance},
            {"overviewDistance", v.overviewDistance}};
}

std::optional<RecentMap> decode(const Json& j) {
    for (const auto key : {"path", "root", "name", "view", "from"}) {
        if (!j.contains(key) || !j[key].is_string() ||
            j[key].get_ref<const std::string&>().find('\0') != std::string::npos) {
            return {};
        }
    }
    for (const auto key : {"x", "y", "z", "pitch", "yaw", "halfSpan", "dimension"}) {
        if (!j.contains(key) || !j[key].is_number() || !std::isfinite(j[key].get<double>())) {
            return {};
        }
    }
    if (!j["dimension"].is_number_integer() || j["dimension"].get<double>() <= INT_MIN ||
        j["dimension"].get<double>() > INT_MAX) {
        return {};
    }
    RecentMap entry;
    entry.path = pathFromUtf8(j["path"].get<std::string>());
    entry.name = j["name"].get<std::string>();
    entry.root = j["root"].get<std::string>();
    entry.dimension = j["dimension"].get<int>();
    auto& v = entry.view;
    v.position = {j["x"].get<double>(), j["y"].get<double>(), j["z"].get<double>()};
    v.pitch = j["pitch"].get<double>();
    v.yaw = j["yaw"].get<double>();
    v.extent = j["halfSpan"].get<double>();
    // Older history has only an eye and lens. Discard invalid optional radii,
    // not the user's saved position.
    auto readDistance = [&](const char* key, double fallback) {
        auto value = j.find(key);
        if (value == j.end() || !value->is_number()) {
            return fallback;
        }
        const double distance = value->get<double>();
        return distance > 0 && distance <= 250000000 ? distance : fallback;
    };
    v.orbitDistance = readDistance("orbitDistance", v.orbitDistance);
    v.overviewDistance = readDistance("overviewDistance", v.overviewDistance);
    v.mode = j["view"] == "top"           ? Projection::Top
             : j["view"] == "perspective" ? Projection::Perspective
                                          : Projection::Spatial;
    v.returnMode = j["from"] == "perspective" ? Projection::Perspective : Projection::Spatial;
    if (!entry.path.is_absolute() || entry.root.empty() || std::abs(v.pitch) > 89 ||
        glm::any(glm::greaterThan(glm::abs(v.position), Point(250000000))) || v.extent <= 0 ||
        v.extent > 250000000) {
        return {};
    }
    return entry;
}

std::vector<RecentMap> readItems(const Path& file) {
    std::vector<RecentMap> result;
    std::error_code ec;
    if (file.empty() || !fs::is_regular_file(fs::symlink_status(file, ec)) ||
        fs::file_size(file, ec) > (2u << 20)) {
        return result;
    }
    std::ifstream stream(file, std::ios::binary);
    if (!stream) {
        return result;
    }
    auto data = Json::parse(stream, nullptr, false);
    if (!data.is_array()) {
        return result;
    }
    for (const auto& j : data) {
        if (auto item = decode(j)) {
            result.push_back(std::move(*item));
            if (result.size() == capacity) {
                break;
            }
        }
    }
    return result;
}

bool writeItems(const Path& file, const std::vector<RecentMap>& entries) {
    Json data = Json::array();
    for (const auto& item : entries) {
        data.push_back(serialize(item));
    }
    Path stage = file;
    stage += "." + std::to_string(std::random_device{}()) + ".tmp";
    std::error_code error;
    if (fs::exists(stage, error) || error) {
        return false;
    }
    std::ofstream output(stage, std::ios::binary);
    if (!output) {
        return false;
    }
    output << data.dump(2, ' ', false, Json::error_handler_t::replace);
    output.close();
    if (output) {
        fs::rename(stage, file, error);
        if (!error) {
            return true;
        }
    }
    fs::remove(stage, error);
    return false;
}
} // namespace

History::History(Path path)
    : file(std::move(path))
    , items(readItems(file)) {
}

const std::vector<RecentMap>& History::entries() const {
    return items;
}

const RecentMap* History::find(const Input& input) const {
    for (const auto& item : items) {
        if (item.path == input.path && (input.root.empty() || item.root == input.root) &&
            (input.dim == INT_MIN || item.dimension == input.dim)) {
            return &item;
        }
    }
    return nullptr;
}

bool History::remember(const Input& active, const std::string& name, const ViewPose& view) {
    if (file.empty()) {
        return true;
    }
    // Merge with the latest list on disk when more than one previewer is running.
    auto updated = readItems(file);
    std::erase_if(updated, [&](const RecentMap& item) {
        return item.path == active.path && item.root == active.root && item.dimension == active.dim;
    });
    updated.insert(updated.begin(), RecentMap{active.path, name, active.root, active.dim, view});
    if (updated.size() > capacity) {
        updated.resize(capacity);
    }
    if (!writeItems(file, updated)) {
        return false;
    }
    items = std::move(updated);
    return true;
}
} // namespace mp
