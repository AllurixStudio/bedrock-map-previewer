#pragma once
#include "render/visibility.hpp"

namespace mp {
// A page is either resident in GL or backed by the current scene's private snapshot.
// Pages are destroyed before the cache that owns the directory and GL arenas.
class PageCache {
    static constexpr int batchCapacity = 1 << 18;
    static constexpr size_t batchBytes = batchCapacity * sizeof(Instance);
    bool packing = false;
    size_t limit, allocated = 0, mappedBytes = 0, serial = 0;
    GLuint scratchBuffer = 0, scratchArray = 0;
    std::unique_ptr<Temporary> folder;
    std::deque<DrawArena> arenas;

  public:
    explicit PageCache(size_t budget);
    ~PageCache();
    PageCache(const PageCache&) = delete;
    bool supportsPacking() const;
    void clear();
    bool reserve(size_t bytes);
    void release(size_t bytes);
    size_t reserved() const;
    size_t spilled() const;
    bool canFit(size_t bytes) const;
    DrawArena* acquire(int slots);
    std::unique_ptr<Mapped> store(std::span<const Instance> faces);
    void draw(const Mapped& page, int first, int count, int cells) const;
};
} // namespace mp
