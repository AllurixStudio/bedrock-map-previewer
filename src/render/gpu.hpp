#pragma once
#include "view/camera.hpp"

namespace mp {
struct DrawStats {
    uint64_t visible = 0, bytes = 0, faces = 0, blend = 0, lod = 0;
};

class Graphics {
    struct Impl;
    std::unique_ptr<Impl> p;

  public:
    static constexpr size_t defaultBudget = 768ull << 20;
    // Staging scenes share programs only within the same GL context.
    explicit Graphics(const Graphics* activeScene = nullptr, size_t budget = defaultBudget);
    ~Graphics();
    void submit(const Packets& batch);
    bool enableFilter(bool enable);
    void clear();
    void remove(Key);
    size_t bytes() const;
    size_t rawBytes() const;
    size_t reservedBytes() const;
    size_t spilledBytes() const;
    bool canPatch(size_t bytes) const;
    DrawStats draw(const Camera&,
                   int cut,
                   bool showWater,
                   bool grid,
                   std::optional<glm::ivec2> depthPixel = std::nullopt);
    std::optional<Point> pick(const Camera&, double, double);
    void glass(int width, int height, float density, const std::vector<glm::vec4>& panes, bool dark);
    void capture(int w, int h, const Path& path);
};
} // namespace mp
