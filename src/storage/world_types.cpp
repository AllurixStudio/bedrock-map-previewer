
#include "storage/world.hpp"

namespace mp {
std::string utf(const Path& p) {
    auto u = p.u8string();
    return {u.begin(), u.end()};
}

Path pathFromUtf8(std::string_view text) {
    return Path(std::u8string(text.begin(), text.end()));
}

void ensure(bool b, const std::string& message) {
    if (!b) {
        throw std::runtime_error(message);
    }
}

int divide(int a, int b) {
    return a / b - (a % b < 0);
}

void Bounds::add(int i, int h, int k) {
    x = std::min(i, x);
    y = std::min(h, y);
    z = std::min(k, z);
    u = std::max(i, u);
    v = std::max(h, v);
    w = std::max(k, w);
}

bool Bounds::valid() const {
    return x <= u;
}

Json Bounds::json() const {
    return valid() ? Json::array({x, y, z, u, v, w}) : Json(nullptr);
}

Bytes Mapped::read(uint64_t offset, size_t n) const {
    ensure(offset <= length && n <= length - offset, "Page range outside cache");
    return {data + offset, n};
}

StateId Sub::at(unsigned n, int layer) const {
    return layer == 0 ? first[n] : extra ? (*extra)[n] : 0;
}

void World::inheritPalette(const World& old) {
    lookup = old.lookup;
    states = old.states;
}

Dimension& World::active() {
    return dimensions.at(dim);
}
} // namespace mp

size_t mp::Hash::operator()(const Pos& p) const noexcept {
    return p.x * 73856093u ^ p.y * 19349663u ^ p.z * 83492791u;
}
