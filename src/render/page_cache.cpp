#include "render/page_cache.hpp"
#include <fstream>

namespace mp {
PageCache::PageCache(size_t budget)
    : limit(budget > batchBytes ? budget - batchBytes : 0) {
    ensure(budget >= batchBytes, "Instance budget must fit a streaming batch");
    GLint maximum = 0;
    glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &maximum);
    packing = maximum >= DrawArena::capacity * 3;
}

PageCache::~PageCache() {
    clear();
}

void PageCache::clear() {
    arenas.clear();
    folder.reset();
    if (scratchArray) {
        glDeleteVertexArrays(1, &scratchArray);
        glDeleteBuffers(1, &scratchBuffer);
        scratchArray = scratchBuffer = 0;
    }
    mappedBytes = allocated = serial = 0;
}

bool PageCache::supportsPacking() const {
    return packing;
}

bool PageCache::canFit(size_t bytes) const {
    return bytes <= limit - allocated;
}

bool PageCache::reserve(size_t bytes) {
    if (!canFit(bytes)) {
        return false;
    }
    allocated += bytes;
    return true;
}

void PageCache::release(size_t bytes) {
    allocated -= bytes;
}

size_t PageCache::reserved() const {
    return allocated + (scratchBuffer ? batchBytes : 0);
}

size_t PageCache::spilled() const {
    return mappedBytes;
}

DrawArena* PageCache::acquire(int slots) {
    if (slots > DrawArena::capacity) {
        return nullptr;
    }
    for (auto& arena : arenas) {
        if (arena.used + slots <= DrawArena::capacity) {
            return &arena;
        }
    }
    if (!reserve(DrawArena::capacity * sizeof(Instance))) {
        return nullptr;
    }
    return &arenas.emplace_back();
}

std::unique_ptr<Mapped> PageCache::store(std::span<const Instance> faces) {
    if (!folder) {
        folder = std::make_unique<Temporary>();
        glGenVertexArrays(1, &scratchArray);
        glBindVertexArray(scratchArray);
        glGenBuffers(1, &scratchBuffer);
        glBindBuffer(GL_ARRAY_BUFFER, scratchBuffer);
        glBufferData(GL_ARRAY_BUFFER, batchBytes, nullptr, GL_STREAM_DRAW);
        glEnableVertexAttribArray(0);
        glVertexAttribIPointer(0, 3, GL_UNSIGNED_INT, sizeof(Instance), nullptr);
        glVertexAttribDivisor(0, 1);
    }
    const auto path = folder->root / (std::to_string(++serial) + ".faces");
    std::ofstream out(path, std::ios::binary);
    out.write(reinterpret_cast<const char*>(faces.data()), std::streamsize(faces.size_bytes()));
    out.close();
    ensure(bool(out), "无法写入绘制缓存，请检查程序旁 temp 目录的可用空间和写入权限");
    auto page = std::make_unique<Mapped>();
    page->open(path);
    ensure(page->length == faces.size_bytes(), "绘制缓存不完整");
    mappedBytes += page->length;
    return page;
}

void PageCache::draw(const Mapped& page, int first, int count, int cells) const {
    glBindVertexArray(scratchArray);
    glBindBuffer(GL_ARRAY_BUFFER, scratchBuffer);
    while (count > 0) {
        const int n = std::min(count, batchCapacity);
        auto bytes = page.read(size_t(first) * sizeof(Instance), size_t(n) * sizeof(Instance));
        glBufferSubData(GL_ARRAY_BUFFER, 0, bytes.size(), bytes.data());
        glDrawArraysInstanced(GL_TRIANGLES, cells > 1 ? 6 : 0, cells * 6, n);
        first += n;
        count -= n;
    }
}
} // namespace mp
