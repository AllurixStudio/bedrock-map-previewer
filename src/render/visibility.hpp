#pragma once
#include "RmlUi_Include_GL3.h"
#include "render/gpu.hpp"
// Conservative sample test for orthographic and perspective drawing. Only opaque faces use it.
// Batch non-overlapping slices of a shared arena; keep original primitive order.
#include <SDL3/SDL.h>

namespace mp {
struct DrawArena {
    static constexpr int capacity = 1048576;
    GLuint data = 0, texture = 0;
    GLuint textureBuffer();
    int used = 0, live = 0;
    DrawArena();
    ~DrawArena();
};

struct Work {
    glm::vec4 position;
    glm::uvec4 item;
};

struct Accelerator {
    static constexpr GLenum Storage = 0x90d2, Indirect = 0x8f3f;
    using Dispatch = void(GLAD_API_PTR*)(GLuint, GLuint, GLuint);
    using Barrier = void(GLAD_API_PTR*)(GLbitfield);
    using Draw = void(GLAD_API_PTR*)(GLenum, const void*);
    Dispatch launch = nullptr;
    Barrier barrier = nullptr;
    Draw draw = nullptr;
    GLuint filter = 0, scan = 0, write = 0, table = 0, rects = 0, work = 0, bits = 0, offsets = 0,
           stream = 0, command = 0, vao = 0, tex = 0;
    static constexpr size_t maxGroups = 12288;
    int sampleCount = 1;
    size_t rectCount = 0;
    bool ok = false;
    std::vector<Work> tasks;
    std::vector<glm::vec4> boxes;
    static GLuint compile(const char* src);
    void init();
    void update(const std::vector<Vertex>& verts);
    void render(GLuint id, GLuint arena, const Camera& camera, const glm::mat4& m);
    ~Accelerator();
};
} // namespace mp
