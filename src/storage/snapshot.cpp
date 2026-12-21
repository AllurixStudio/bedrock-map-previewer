#include "storage/world.hpp"
#include "storage/nbt.hpp"
#include <miniz.h>
#include <fstream>
#include <set>
#include <regex>
#include <cstring>
#include <cstdlib>
#ifdef _WIN32
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#include <sys/mman.h>
#endif
namespace mp {
void Mapped::open(const Path& f) {
    length = fs::file_size(f);
    if (!length) {
        return;
    }
#ifdef _WIN32
    auto h = CreateFileW(f.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
    ensure(h != INVALID_HANDLE_VALUE, "Open cache failed");
    auto m = CreateFileMappingW(h, nullptr, PAGE_READONLY, 0, 0, nullptr);
    CloseHandle(h);
    ensure(m != nullptr, "Create mapping failed");
    data = (const uint8_t*)MapViewOfFile(m, FILE_MAP_READ, 0, 0, 0);
    CloseHandle(m);
#else
    int fd = ::open(f.c_str(), O_RDONLY);
    ensure(fd >= 0, "Open cache failed");
    auto p = mmap(nullptr, length, PROT_READ, MAP_PRIVATE, fd, 0);
    close(fd);
    if (p != MAP_FAILED) {
        data = (const uint8_t*)p;
    }
#endif
    ensure(data != nullptr, "Mapping failed");
}

Mapped::~Mapped() {
    if (!data) {
        return;
    }
#ifdef _WIN32
    UnmapViewOfFile(data);
#else
    munmap(const_cast<uint8_t*>(data), length);
#endif
}

namespace {
bool worldDir(const Path& p) {
    return fs::is_regular_file(p / "level.dat") && fs::is_regular_file(p / "db/CURRENT");
}

bool dbFile(const std::string& s) {
    static const std::regex ok(R"(CURRENT|MANIFEST-[0-9]+|[0-9]+\.(ldb|log|sst))",
                               std::regex_constants::icase);
    return std::regex_match(s, ok);
}

bool wanted(const std::string& s) {
    return s == "level.dat" || s == "levelname.txt" || s == "world_resource_packs.json" ||
           s == "world_behavior_packs.json" || s.starts_with("resource_packs/") ||
           s.starts_with("behavior_packs/") || (s.starts_with("db/") && dbFile(s.substr(3)));
}

std::string select(const std::set<std::string>& roots,
                   const std::string& preferred,
                   std::vector<std::string>& choices) {
    ensure(!roots.empty(), "No Bedrock world: expected level.dat and db/CURRENT");
    if (preferred.empty() && roots.size() == 1) {
        return *roots.begin();
    }
    for (auto& s : roots) {
        auto path = s;
        std::replace(path.begin(), path.end(), char(92), '/');
        if (!preferred.empty() && (s == preferred || path == preferred || path == preferred + "/")) {
            return s;
        }
    }
    if (preferred == "." && roots.contains("")) {
        return "";
    }
    choices.assign(roots.begin(), roots.end());
    return {};
}

void zipCopy(const Input& in, Path world, std::string& root, std::vector<std::string>& choices) {
    struct Archive {
        mz_zip_archive z{};

        ~Archive() {
            mz_zip_reader_end(&z);
        }
    } archive;

    std::unique_ptr<FILE, decltype(&fclose)> fh(
#ifdef _WIN32
        _wfopen(in.path.c_str(), L"rb"),
#else
        fopen(in.path.c_str(), "rb"),
#endif
        &fclose);
    auto z = &archive.z;
    ensure(fh && mz_zip_reader_init_cfile(z, fh.get(), fs::file_size(in.path), 0),
           "Invalid .mcworld / ZIP");
    auto n = mz_zip_reader_get_num_files(z);
    ensure(n <= 100000, "Archive entry budget exceeded");
    std::map<std::string, unsigned> files;
    std::set<std::string> roots;
    for (unsigned i = 0; i < n; ++i) {
        if (mz_zip_reader_is_file_a_directory(z, i)) {
            continue;
        }
        unsigned len = mz_zip_reader_get_filename(z, i, nullptr, 0);
        ensure(len && len <= 4096, "Invalid path length");
        std::string s(len, '\0');
        mz_zip_reader_get_filename(z, i, s.data(), len);
        s.pop_back();
        std::replace(s.begin(), s.end(), '\\', '/');
        ensure(!s.empty() && !s.starts_with('/') && s.find(':') == s.npos && s.find('\0') == s.npos,
               "Invalid archive path");
        for (const auto& component : pathFromUtf8(s)) {
            const auto name = utf(component);
            ensure(name != "." && name != ".." && !name.ends_with('.') && !name.ends_with(' '),
                   "Invalid archive component");
        }
        ensure(files.emplace(s, i).second, "Duplicate entry");
    }
    for (auto& [s, i] : files) {
        if (s == "level.dat" || s.ends_with("/level.dat")) {
            auto prefix = s.substr(0, s.size() - 9);
            if (files.contains(prefix + "db/CURRENT")) {
                roots.insert(prefix);
            }
        }
    }
    root = select(roots, in.root, choices);
    if (!choices.empty()) {
        return;
    }
    auto parent = pathFromUtf8(root).parent_path().parent_path();
    std::string outer;
    if (parent.filename() == "worlds") {
        auto base = parent.parent_path().generic_u8string();
        outer.assign(base.begin(), base.end());
        if (!outer.empty()) {
            outer += "/";
        }
    }
    uint64_t total = 0;
    for (auto& [s, i] : files) {
        std::string rel;
        if (s.starts_with(root)) {
            rel = s.substr(root.size());
        } else if (parent.filename() == "worlds" && s.starts_with(outer)) {
            rel = s.substr(outer.size());
            if (!rel.starts_with("resource_packs/") && !rel.starts_with("behavior_packs/")) {
                continue;
            }
            if (files.contains(root + rel)) {
                continue;
            }
        } else {
            continue;
        }
        if (!wanted(rel)) {
            continue;
        }
        mz_zip_archive_file_stat st{};
        ensure(mz_zip_reader_file_stat(z, i, &st) && !st.m_is_encrypted, "Encrypted or corrupt record");
        ensure(st.m_uncomp_size <= (4ull << 30) && (total += st.m_uncomp_size) <= (8ull << 30),
               "ZIP exceeds snapshot budget");
        auto out = world / pathFromUtf8(rel);
        ensure(!fs::exists(out), "Archive collision");
        fs::create_directories(out.parent_path());
        std::ofstream stream(out, std::ios::binary);
        auto write = [](void* dst, mz_uint64, const void* data, size_t size) -> size_t {
            return static_cast<std::ofstream*>(dst)->write((const char*)data, size) ? size : 0;
        };
        ensure(stream && mz_zip_reader_extract_to_callback(z, i, write, &stream, 0) && stream.flush(),
               "ZIP decompression failed");
    }
}

using Index = std::map<Path, std::pair<uintmax_t, fs::file_time_type>>;

Index indexFiles(const Path& src) {
    Index files;
    uint64_t total = 0;
    for (auto& f : fs::recursive_directory_iterator(src)) {
        auto rel = f.path().lexically_relative(src);
        auto name = utf(rel.lexically_normal());
        std::replace(name.begin(), name.end(), char(92), char(47));
        if (!wanted(name) || f.is_directory()) {
            continue;
        }
        ensure(f.is_regular_file() && !f.is_symlink() &&
                   fs::canonical(f).lexically_relative(src).begin()->string() != "..",
               "Unsafe snapshot source");
        ensure(f.file_size() <= (4ull << 30) && (total += f.file_size()) <= (8ull << 30) &&
                   files.size() < 100000,
               "Source exceeds snapshot budget");
        files[rel] = {f.file_size(), f.last_write_time()};
    }
    return files;
}

std::string text(const Path& p) {
    ensure(fs::file_size(p) <= 16777216, "Oversize metadata");
    std::ifstream in(p, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
} // namespace

Snapshot::Snapshot(const Input& in)
    : world(tmp.root / "world") {
    fs::create_directory(world);
    title = utf(in.path.stem());
    Path server;
    if (fs::is_regular_file(in.path)) {
        zipCopy(in, world, root, choices);
        if (!choices.empty()) {
            return;
        }
    } else {
        Path dir = fs::canonical(in.path);
        std::set<std::string> roots;
        if (worldDir(dir)) {
            roots.insert("");
        } else {
            for (auto& base : {dir, dir / "worlds"}) {
                if (fs::is_directory(base)) {
                    for (auto& item : fs::directory_iterator(base)) {
                        if (item.is_directory() && !item.is_symlink() && worldDir(item.path())) {
                            roots.insert(utf(item.path().lexically_relative(dir)));
                        }
                    }
                }
            }
        }
        root = select(roots, in.root, choices);
        if (!choices.empty()) {
            return;
        }
        dir /= pathFromUtf8(root);
        dir = fs::canonical(dir);
        if (dir.parent_path().filename() == "worlds") {
            server = dir.parent_path().parent_path();
        }
        auto snapshot = indexFiles(dir);
        for (auto& [rel, stamp] : snapshot) {
            fs::create_directories((world / rel).parent_path());
            fs::copy_file(dir / rel, world / rel);
        }
        ensure(indexFiles(dir) == snapshot,
               "World changed during snapshot. Export a stable copy and retry.");
    }
    auto current = text(world / "db/CURRENT");
    while (!current.empty() && (current.back() == '\n' || current.back() == '\r')) {
        current.pop_back();
    }
    ensure(std::regex_match(current, std::regex("MANIFEST-[0-9]+")) &&
               fs::is_regular_file(world / "db" / current),
           "Invalid LevelDB manifest");
    auto dat = text(world / "level.dat");
    ensure(dat.size() >= 8, "Truncated level.dat");
    uint32_t n;
    memcpy(&n, dat.data() + 4, 4);
    ensure(n && n <= dat.size() - 8, "Bad level.dat length");
    size_t consumed = 0;
    auto meta = nbt::readLittleEndian(Bytes((const uint8_t*)dat.data() + 8, n), consumed);
    if (auto it = meta.fields().find("LevelName");
        it != meta.fields().end() && it->second.type == nbt::Type::String) {
        title = it->second.text();
    }
    const auto& fields = meta.fields();
    const auto x = fields.find("SpawnX");
    const auto z = fields.find("SpawnZ");
    constexpr auto integer = nbt::Type::Int;
    if (x != fields.end() && z != fields.end() && x->second.type == integer && z->second.type == integer) {
        const auto sx = x->second.integer(integer);
        const auto sz = z->second.integer(integer);
        if (std::abs(sx) <= 30000000 && std::abs(sz) <= 30000000) {
            spawn = Pos{int(sx), 128, int(sz)};
        }
    }
    if (title.empty()) {
        title = utf(in.path.stem());
    }
    auto game = in.game;
    if (game.empty()) {
        if (auto* s = std::getenv("MAP_PREVIEWER_GAME_DATA")) {
            game = pathFromUtf8(s);
        }
    }
    for (auto& kind : {std::string("resource"), std::string("behavior")}) {
        auto& roots = kind == "resource" ? rp : bp;
        auto dir = kind + "_packs";
        if (!game.empty()) {
            for (auto id : {"vanilla_base", "vanilla", "vanilla_netease"}) {
                if (fs::is_directory(game / dir / id)) {
                    roots.push_back(game / dir / id);
                }
            }
        }
        auto stack = world / ("world_" + dir + ".json");
        if (!fs::exists(stack)) {
            continue;
        }
        auto j = Json::parse(text(stack), nullptr, false, true);
        if (!j.is_array()) {
            notes.push_back("Invalid pack stack: " + dir);
            continue;
        }
        std::vector<Path> candidates = {world / dir};
        if (!server.empty() && !fs::is_symlink(server / dir)) {
            candidates.push_back(server / dir);
        }
        for (auto& cfg : j) {
            bool found = false;
            for (const auto& folder : candidates) {
                if (found || !fs::is_directory(folder)) {
                    continue;
                }
                for (auto& file : fs::directory_iterator(folder)) {
                    if (file.is_symlink() || !file.is_directory()) {
                        continue;
                    }
                    auto manifest = file.path() / "manifest.json";
                    if (fs::is_symlink(manifest) || !fs::is_regular_file(manifest)) {
                        continue;
                    }
                    auto doc = Json::parse(text(manifest), nullptr, false, true);
                    if (!doc.is_object() || !doc.contains("header") || !cfg.is_object()) {
                        continue;
                    }
                    auto& h = doc["header"];
                    if (!h.is_object()) {
                        continue;
                    }
                    if (h.value("uuid", "") == cfg.value("pack_id", "?") &&
                        h["version"] == cfg["version"]) {
                        roots.push_back(file.path());
                        found = true;
                        break;
                    }
                }
            }
            if (!found) {
                notes.push_back("Missing pack: " + cfg.dump());
            }
        }
    }
    for (auto& p : in.packs) {
        if (fs::is_directory(p)) {
            rp.push_back(p);
        }
    }
    if (rp.empty()) {
        notes.push_back("Vanilla textures unavailable; using material colours.");
    }
    if (in.strict && !notes.empty()) {
        throw std::runtime_error(notes.front());
    }
}
} // namespace mp
