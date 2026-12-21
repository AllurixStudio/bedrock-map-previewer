#include "storage/world.hpp"
#include <random>
#ifdef _WIN32
#include <windows.h>
#elif defined(__APPLE__)
#include <mach-o/dyld.h>
#endif

namespace mp {
Path executableDirectory() {
#ifdef _WIN32
    std::wstring path(512, L'\0');
    for (;;) {
        const DWORD length = GetModuleFileNameW(nullptr, path.data(), static_cast<DWORD>(path.size()));
        ensure(length != 0, "Cannot locate the running executable");
        if (length < path.size()) {
            path.resize(length);
            return fs::canonical(path).parent_path();
        }
        path.resize(path.size() * 2);
    }
#elif defined(__APPLE__)
    uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::vector<char> path(size);
    ensure(_NSGetExecutablePath(path.data(), &size) == 0, "Cannot locate the running executable");
    return fs::canonical(path.data()).parent_path();
#else
    return fs::canonical("/proc/self/exe").parent_path();
#endif
}

namespace {
bool localDirectory(const Path& path) {
#ifdef _WIN32
    const auto attributes = GetFileAttributesW(path.c_str());
    return attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY) &&
           !(attributes & FILE_ATTRIBUTE_REPARSE_POINT);
#else
    std::error_code error;
    return fs::is_directory(fs::symlink_status(path, error));
#endif
}
} // namespace

Temporary::Temporary() {
    const Path base = executableDirectory() / "temp";
    std::error_code error;
    fs::create_directory(base, error);
    if (error || !localDirectory(base)) {
        throw std::runtime_error("无法使用程序旁的临时目录，请检查目录类型和写入权限：" + utf(base));
    }
    std::random_device random;
    for (int attempt = 0; attempt < 16; ++attempt) {
        auto path = base / ("mp-world-" + std::to_string(random()) + "-" + std::to_string(random()));
        if (fs::create_directory(path, error)) {
            root = std::move(path);
            return;
        }
        if (error) {
            break;
        }
    }
    throw std::runtime_error("无法创建地图快照，请确认临时目录可写且磁盘空间充足：" + utf(base));
}

Temporary::~Temporary() {
    // Only the session directory created above belongs to this instance. A refresh can
    // keep the old and new snapshots alive simultaneously, as can separate windows.
    if (root.empty() || root.parent_path().filename() != "temp" ||
        !root.filename().string().starts_with("mp-world-") || !localDirectory(root.parent_path()) ||
        !localDirectory(root)) {
        return;
    }
    std::error_code error;
    fs::remove_all(root, error);
}
} // namespace mp
