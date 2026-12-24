#include "shaders.hpp"
#include "RmlUi_Include_GL3.h"
#include "render/gpu.hpp"
#include "render/page_cache.hpp"
#include "render/face_codec.hpp"
#include <stb_image_write.h>
#include <fstream>
#include <iostream>
#include <cmath>
#include <bit>
#include <cstddef>

namespace mp {
namespace {
GLuint program(const char* vert, const char* frag) {
    auto id = glCreateProgram();
    char msg[1024];
    int ok = 0;
    for (GLenum type : {GL_VERTEX_SHADER, GL_FRAGMENT_SHADER}) {
        GLuint shader = glCreateShader(type);
        const char* source = type == GL_VERTEX_SHADER ? vert : frag;
        glShaderSource(shader, 1, &source, nullptr);
        glCompileShader(shader);
        glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
        if (!ok) {
            glGetShaderInfoLog(shader, 1024, nullptr, msg);
            throw std::runtime_error(msg);
        }
        glAttachShader(id, shader);
        glDeleteShader(shader);
    }
    glLinkProgram(id);
    glGetProgramiv(id, GL_LINK_STATUS, &ok);
    if (!ok) {
        glGetProgramInfoLog(id, 1024, nullptr, msg);
        throw std::runtime_error(msg);
    }
    return id;
}

struct DrawPrograms {
    const GLuint world = program(shaders::terrain_vert, shaders::terrain_frag);
    const GLuint lod = program(shaders::lod_vert, shaders::lod_frag);
    const GLuint glass = program(shaders::glass_vert, shaders::glass_frag);

    ~DrawPrograms() {
        glDeleteProgram(world);
        glDeleteProgram(lod);
        glDeleteProgram(glass);
    }
};

using DrawBase = void(GLAD_API_PTR*)(GLenum, GLint, GLsizei, GLsizei, GLuint);

struct Buffers {
    GLuint vbo = 0, vao = 0, texture = 0;
    int n = 0, base = 0, wordOffset = -1;
    size_t bytes = 0;
    DrawArena* arena = nullptr;
    PageCache* cache = nullptr;
    std::unique_ptr<Mapped> mapped;

    void upload(std::span<const Instance> data, PageCache& owner, bool solid = false, bool fast = false) {
        if (data.empty()) {
            return;
        }
        cache = &owner;
        n = int(data.size());
        std::vector<uint32_t> words;
        if (solid && owner.supportsPacking()) {
            words = packFaces(data);
        }
        if (solid && (fast || !words.empty())) {
            const int slots = words.empty() ? n : int((words.size() + 2) / 3);
            arena = owner.acquire(slots);
            if (arena) {
                ++arena->live;
                vbo = arena->data;
                base = arena->used;
                arena->used += slots;
            }
        }
        if (!arena && !owner.reserve(data.size_bytes())) {
            mapped = owner.store(data);
            return;
        }
        glGenVertexArrays(1, &vao);
        glBindVertexArray(vao);
        if (arena && !words.empty()) {
            texture = arena->textureBuffer();
            wordOffset = base * 3;
            bytes = words.size() * sizeof(uint32_t);
            glBindBuffer(GL_ARRAY_BUFFER, vbo);
            glBufferSubData(GL_ARRAY_BUFFER, base * sizeof(Instance), bytes, words.data());
            return;
        }
        bytes = data.size_bytes();
        if (arena) {
            glBindBuffer(GL_ARRAY_BUFFER, vbo);
            glBufferSubData(GL_ARRAY_BUFFER, base * sizeof(Instance), bytes, data.data());
        } else {
            glGenBuffers(1, &vbo);
            glBindBuffer(GL_ARRAY_BUFFER, vbo);
            glBufferData(GL_ARRAY_BUFFER, bytes, data.data(), GL_STATIC_DRAW);
        }
        glEnableVertexAttribArray(0);
        glVertexAttribIPointer(0, 3, GL_UNSIGNED_INT, sizeof(Instance),
                               reinterpret_cast<const void*>(base * sizeof(Instance)));
        glVertexAttribDivisor(0, 1);
    }

    void draw() const {
        if (mapped) {
            cache->draw(*mapped, 0, n, 1);
        } else if (n) {
            glBindVertexArray(vao);
            glDrawArraysInstanced(GL_TRIANGLES, 0, 6, n);
        }
    }

    void drawRange(int first, int count, DrawBase drawBase, int cells = 1) const {
        if (mapped) {
            cache->draw(*mapped, first, count, cells);
            return;
        }
        if (count == n && drawBase) {
            draw();
            return;
        }
        glBindVertexArray(vao);
        if (drawBase) {
            drawBase(GL_TRIANGLES, 0, 6, count, GLuint(first));
            return;
        }
        // OpenGL 3.3 and macOS 4.1 do not guarantee a base-instance entry point.
        glBindBuffer(GL_ARRAY_BUFFER, vbo);
        glVertexAttribIPointer(0, 3, GL_UNSIGNED_INT, sizeof(Instance),
                               reinterpret_cast<const void*>(first * sizeof(Instance)));
        // Vertex IDs 0..5 expand a full rectangle; 6 and up draw its unit cells.
        constexpr int faceVertices = 6;
        glDrawArraysInstanced(GL_TRIANGLES, cells > 1 ? faceVertices : 0, cells * faceVertices, count);
    }

    ~Buffers() {
        if (vao) {
            glDeleteVertexArrays(1, &vao);
        }
        if (arena) {
            if (--arena->live == 0) {
                arena->used = 0;
            }
        } else if (vbo) {
            cache->release(bytes);
            glDeleteBuffers(1, &vbo);
        }
    }
};

struct Slice {
    float height;
    int first, count;
    int batchStart = 0, batchEnd = 0;
};

struct GPage {
    Buffers solid, blend;
    std::vector<Slice> slices;

    struct Batch {
        int first, count, cells;
    };

    std::vector<Batch> batches;

    // Preserve the order of transparent layers. Within each layer place only
    // merged horizontal surfaces into size buckets; leave unit faces together.
    void prepareCloseUp(std::vector<Instance>& ordered) {
        auto bucket = [](const Instance& face) {
            const unsigned width = ((face.xyz >> 24) & 15) + 1;
            const unsigned height = (face.xyz >> 28) + 1;
            // Round the area up to 1, 4, 16, 64 or 256 cells per instance.
            return (std::bit_width(width * height - 1) + 1) / 2;
        };
        for (auto& slice : slices) {
            auto begin = ordered.begin() + slice.first;
            const auto end = begin + slice.count;
            slice.batchStart = int(batches.size());
            for (int group = 0; group <= 4 && begin != end; ++group) {
                auto next = std::stable_partition(begin, end, [&](const Instance& face) {
                    return int(bucket(face)) == group;
                });
                if (next != begin) {
                    batches.push_back({int(begin - ordered.begin()), int(next - begin), 1 << (2 * group)});
                    begin = next;
                }
            }
            slice.batchEnd = int(batches.size());
        }
    }

    void drawBlend(const Slice& slice, DrawBase drawBase, bool nearby) const {
        if (!nearby || slice.batchStart == slice.batchEnd) {
            blend.drawRange(slice.first, slice.count, drawBase);
            return;
        }
        for (int i = slice.batchStart; i < slice.batchEnd; ++i) {
            const auto& batch = batches[i];
            blend.drawRange(batch.first, batch.count, drawBase, batch.cells);
        }
    }

    // Merging a liquid plane appends it after unmerged faces, irrespective of depth.
    // Bin once at upload so neighbouring pages share a single bottom-to-top order.
    void uploadBlend(const std::vector<Instance>& faces,
                     const std::vector<Vertex>& vertices,
                     bool classic,
                     PageCache& cache) {
        if (faces.empty()) {
            return;
        }
        // A recessed water surface and the ice bottom above it must never tie,
        // even when the two fragments come from different pages.
        constexpr std::array<float, 4> heights{0.f, .5f, .875f, 1.f};
        constexpr int slots = int(heights.size());
        auto bin = [&](const Instance& item) {
            const int side = int(vertices[item.face * 6].position.w);
            const int y = int((item.xyz >> 8) & 255);
            int band = 1;
            if (side == 2) {
                band = 0;
            } else if (side == 3) {
                band = item.water && item.water != 0xffffffffu ? 2 : 3;
            }
            return y * slots + band;
        };
        std::array<int, 256 * slots> offsets{};
        bool merged = false;
        bool liquid = false, other = false;
        int highestSurface = 0;
        for (const auto& face : faces) {
            const int i = bin(face);
            ++offsets[i];
            merged |= (face.xyz >> 24) != 0;
            highestSurface = std::max(highestSurface, i);
            liquid |= face.water != 0;
            other |= face.water == 0;
        }
        auto height = [&](int i) {
            return float(i / slots) + heights[i % slots];
        };
        // Preserve one draw for open water and ordinary transparent scenery.
        // Only mixed pages need to interleave a liquid and its covering surfaces.
        if (!liquid || !other) {
            slices.push_back({height(highestSurface), 0, int(faces.size())});
            if (classic && merged) {
                auto ordered = faces;
                prepareCloseUp(ordered);
                blend.upload(ordered, cache);
            } else {
                blend.upload(faces, cache);
            }
            return;
        }
        int start = 0;
        for (int i = 0; i < int(offsets.size()); ++i) {
            const int count = offsets[i];
            if (count) {
                slices.push_back({height(i), start, count});
                offsets[i] = start;
                start += count;
            }
        }
        std::vector<Instance> ordered(faces.size());
        for (const auto& face : faces) {
            ordered[offsets[bin(face)]++] = face;
        }
        if (classic && merged) {
            prepareCloseUp(ordered);
        }
        blend.upload(ordered, cache);
    }

    Bounds b;
    size_t size = 0;
};

struct LodProxy {
    glm::vec4 low;
    glm::vec4 high;
    glm::vec4 color;
};

GLint uniform(GLuint id, const char* name) {
    return glGetUniformLocation(id, name);
}

// Use the same pixel centers as the viewport before its clipping guard. Scale
// once per frame; even at the far corners each direction component is < 2^28
// and its moment about the fractional eye is < 2^29.
void setPixelRays(GLuint id, const Camera& camera, Point eyeFraction) {
    const double slope = std::tan(camera.fov() * .5);
    const double scale = double(1 << 28) / (1. + slope * (camera.aspect() + 1.));
    const auto dx = camera.right() * (2. * slope / camera.height);
    const auto dy = camera.up() * (2. * slope / camera.height);
    const auto start = -camera.back() + dx * (.5 - camera.width * .5) + dy * (.5 - camera.height * .5);
    auto set = [&](const char* name, Point value) {
        const glm::ivec3 fixed(glm::round(value * scale));
        glUniform3iv(uniform(id, name), 1, &fixed[0]);
    };
    set("rayBase", start);
    set("rayDx", dx);
    set("rayDy", dy);
    set("momentBase", glm::cross(eyeFraction, start));
    set("momentDx", glm::cross(eyeFraction, dx));
    set("momentDy", glm::cross(eyeFraction, dy));
    const Vec eye(eyeFraction);
    glUniform3fv(uniform(id, "eyeFraction"), 1, &eye[0]);
}

void valid(const char* where) {
    auto code = glGetError();
    if (code != GL_NO_ERROR) {
        throw std::runtime_error(std::string(where) + " OpenGL error " + std::to_string(code));
    }
}
} // namespace

struct Graphics::Impl {
    std::shared_ptr<const DrawPrograms> programs;
    GLuint atlas = 0, model = 0, table = 0, back = 0, quad = 0, lodVao = 0, lodVbo = 0;
    bool filterEnabled = true;
    bool atlasChanged = false;
    std::vector<Vertex> prototypes;
    size_t capacity = 0, bytes = 0, raw = 0;
    int width = 0, height = 0;
    PageCache cache;
    Accelerator fast;
    DrawBase drawBase = nullptr;
    GLint viewportLimit[2]{};
    std::map<Key, GPage> loaded;
    size_t lodCapacity = 0;

    Impl(const Impl* active, size_t budget)
        : programs(active ? active->programs : std::make_shared<DrawPrograms>())
        , cache(budget) {
        glGenTextures(1, &atlas);
        glBindTexture(GL_TEXTURE_2D, atlas);
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 4096, 4096, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 4);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glGenBuffers(1, &model);
        glGenTextures(1, &table);
        glGenTextures(1, &back);
        glGenVertexArrays(1, &quad);
        glGenVertexArrays(1, &lodVao);
        glGenBuffers(1, &lodVbo);
        glBindVertexArray(lodVao);
        glBindBuffer(GL_ARRAY_BUFFER, lodVbo);
        glEnableVertexAttribArray(0);
        glEnableVertexAttribArray(1);
        glEnableVertexAttribArray(2);
        glVertexAttribPointer(0, 4, GL_FLOAT, GL_FALSE, sizeof(LodProxy),
                              reinterpret_cast<const void*>(offsetof(LodProxy, low)));
        glVertexAttribPointer(1, 4, GL_FLOAT, GL_FALSE, sizeof(LodProxy),
                              reinterpret_cast<const void*>(offsetof(LodProxy, high)));
        glVertexAttribPointer(2, 4, GL_FLOAT, GL_FALSE, sizeof(LodProxy),
                              reinterpret_cast<const void*>(offsetof(LodProxy, color)));
        glVertexAttribDivisor(0, 1);
        glVertexAttribDivisor(1, 1);
        glVertexAttribDivisor(2, 1);
        glBindVertexArray(0);
        valid("initialization");
        fast.init();
        glGetIntegerv(GL_MAX_VIEWPORT_DIMS, viewportLimit);
        GLint major = 0, minor = 0;
        glGetIntegerv(GL_MAJOR_VERSION, &major);
        glGetIntegerv(GL_MINOR_VERSION, &minor);
        if (major * 10 + minor >= 42) {
            drawBase =
                reinterpret_cast<DrawBase>(SDL_GL_GetProcAddress("glDrawArraysInstancedBaseInstance"));
        }
    }

    ~Impl() {
        glDeleteBuffers(1, &model);
        glDeleteTextures(1, &atlas);
        glDeleteTextures(1, &table);
        glDeleteTextures(1, &back);
        glDeleteVertexArrays(1, &quad);
        glDeleteVertexArrays(1, &lodVao);
        glDeleteBuffers(1, &lodVbo);
    }
};

Graphics::Graphics(const Graphics* activeScene, size_t budget)
    : p(std::make_unique<Impl>(activeScene ? activeScene->p.get() : nullptr, budget)) {
}

Graphics::~Graphics() = default;

bool Graphics::enableFilter(bool enable) {
    p->filterEnabled = enable;
    return p->fast.ok;
}

void Graphics::clear() {
    p->loaded.clear();
    p->cache.clear();
    p->raw = 0;
    p->fast.rectCount = 0;
    p->bytes = 0;
    p->prototypes.clear();
}

void Graphics::remove(Key k) {
    auto it = p->loaded.find(k);
    if (it != p->loaded.end()) {
        p->raw -= it->second.size;
        p->bytes -= it->second.solid.bytes + it->second.blend.bytes;
        p->loaded.erase(it);
    }
}

size_t Graphics::bytes() const {
    return p->bytes;
}

size_t Graphics::rawBytes() const {
    return p->raw;
}

size_t Graphics::reservedBytes() const {
    return p->cache.reserved();
}

size_t Graphics::spilledBytes() const {
    return p->cache.spilled();
}

bool Graphics::canPatch(size_t bytes) const {
    // A patch must not need disk I/O after removing a live page. Any two
    // first-fit arenas opened by the patch together hold at least one full
    // arena. Account for the last partially filled one as well.
    return !spilledBytes() && p->cache.canFit(bytes * 2 + DrawArena::capacity * sizeof(Instance));
}

void Graphics::submit(const Packets& data) {
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, p->atlas);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    for (auto& t : data.uploads) {
        glTexSubImage2D(GL_TEXTURE_2D, 0, t.x, t.y, t.w, t.h, GL_RGBA, GL_UNSIGNED_BYTE, t.rgba.data());
    }
    if (!data.uploads.empty()) {
        p->atlasChanged = true;
    }
    if (!data.templates.empty()) {
        auto& all = p->prototypes;
        size_t base = all.size() * sizeof(Vertex);
        all.insert(all.end(), data.templates.begin(), data.templates.end());
        auto n = all.size() * sizeof(Vertex);
        glBindBuffer(GL_TEXTURE_BUFFER, p->model);
        if (n > p->capacity) {
            p->capacity = std::max<size_t>(1 << 20, std::bit_ceil(n));
            GLint limit;
            glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &limit);
            ensure(p->capacity / 16 <= size_t(limit), "GPU model buffer limit reached");
            glBufferData(GL_TEXTURE_BUFFER, p->capacity, nullptr, GL_DYNAMIC_DRAW);
            base = 0;
            glBindTexture(GL_TEXTURE_BUFFER, p->table);
            glTexBuffer(GL_TEXTURE_BUFFER, GL_RGBA32F, p->model);
        }
        glBufferSubData(GL_TEXTURE_BUFFER, base, n - base,
                        reinterpret_cast<const char*>(all.data()) + base);
    }
    auto& a = data.page;
    remove(a.key);
    auto& b = p->loaded[a.key];
    b.size = a.bytes();
    p->raw += b.size;
    b.b = a.bounds;
    b.solid.upload(a.solid, p->cache, true, p->fast.ok);
    b.uploadBlend(a.blend, p->prototypes, !p->drawBase, p->cache);
    p->bytes += b.solid.bytes + b.blend.bytes;
    glBindVertexArray(0);
    valid("page upload");
}

DrawStats
Graphics::draw(const Camera& camera, int cut, bool wet, bool grid, std::optional<glm::ivec2> depthPixel) {
    auto id = p->programs->world;
    DrawStats stats;
    stats.bytes = p->bytes;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    // Keep the clipper outside the edge pixels on the classic GL path. Apple's
    // rasterizer can lose a column on faces clipped exactly at the window edge.
    // The inverse scale leaves pixel centers, depth and picking unchanged.
    constexpr int margin = 2;
    const bool guard = !p->fast.ok && camera.width + 2 * margin <= p->viewportLimit[0] &&
                       camera.height + 2 * margin <= p->viewportLimit[1];
    const int border = guard ? margin : 0;
    const int rasterWidth = camera.width + 2 * border;
    const int rasterHeight = camera.height + 2 * border;
    glViewport(-border, -border, rasterWidth, rasterHeight);
    if (camera.multisample) {
        glEnable(GL_MULTISAMPLE);
    } else {
        glDisable(GL_MULTISAMPLE);
    }
    glEnable(GL_DEPTH_TEST);
    glDepthFunc(GL_LEQUAL);
    glDepthMask(GL_TRUE);
    glDisable(GL_CULL_FACE);
    if (depthPixel) {
        glEnable(GL_SCISSOR_TEST);
        glScissor(depthPixel->x, camera.height - 1 - depthPixel->y, 1, 1);
    } else {
        glDisable(GL_SCISSOR_TEST);
    }
    glDisable(GL_BLEND);
    glDisable(GL_STENCIL_TEST);
    glClearColor(.68f, .78f, .87f, 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT | GL_STENCIL_BUFFER_BIT);
    glUseProgram(id);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, p->atlas);
    glUniform1i(uniform(id, "tex"), 0);
    if (p->atlasChanged) {
        glGenerateMipmap(GL_TEXTURE_2D);
        p->atlasChanged = false;
    }
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_BUFFER, p->table);
    glUniform1i(uniform(id, "models"), 1);
    const auto m = camera.matrix();
    // Add page and vertex coordinates as exact integers first. Converting each
    // fractional page offset to float separately can split a shared ice edge.
    const Point anchor = glm::floor(camera.position);
    auto raster = glm::translate(m, Vec(anchor - camera.position));
    if (guard) {
        for (int column = 0; column < 4; ++column) {
            raster[column][0] *= float(camera.width) / rasterWidth;
            raster[column][1] *= float(camera.height) / rasterHeight;
        }
    }
    glUniformMatrix4fv(uniform(id, "view"), 1, GL_FALSE, &raster[0][0]);
    const bool stablePlanes = !p->fast.ok && !camera.planar();
    glUniform1i(uniform(id, "stablePlanes"), stablePlanes);
    if (stablePlanes) {
        setPixelRays(id, camera, camera.position - anchor);
    }
    glUniform1i(uniform(id, "wet"), wet);
    glUniform1i(uniform(id, "grid"), grid);
    GLint u = uniform(id, "origin"), h = uniform(id, "cut");

    struct Entry {
        double layerDistance;
        float depth;
        Slice slice;
        Vec offset;
        int y;
        GPage* page;
        bool nearby;
    };

    std::vector<Entry> alpha;
    alpha.reserve(p->loaded.size());
    const auto eye = camera.eye();
    const auto back = camera.back();
    auto& fast = p->fast;
    bool use = fast.ok && p->filterEnabled && camera.halfHeight() > camera.height * .88 && cut >= 2048 &&
               wet && p->raw > 20000000 && camera.depth < 20000;
    std::map<GLuint, std::vector<Work>> groups;
    glUniform1i(uniform(id, "job"), 2);
    glUniform1i(uniform(id, "pageData"), 3);
    const GLint pageOffset = uniform(id, "pageOffset");
    glActiveTexture(GL_TEXTURE3);
    GLuint boundTexture = 0;
    glUniform1i(uniform(id, "accelerated"), 0);
    if (use) {
        fast.update(p->prototypes);
    }
    auto mat = glm::transpose(m);
    std::array<glm::vec4, 6> planes;
    for (int i = 0; i < 6; i++) {
        planes[i] = mat[3] + (i % 2 == 0 ? mat[i / 2] : -mat[i / 2]);
    }
    std::set<Key> proxyKeys;
    std::vector<LodProxy> proxies;
    if (p->loaded.size() > 2048) {
        const double scale = camera.height / (2. * std::tan(camera.fov() * .5));
        const double loadFactor = std::sqrt(double(p->loaded.size()) / 2048.);
        const double pixelThreshold = std::clamp(12. * loadFactor, 8., 48.);
        proxies.reserve(p->loaded.size() / 4);
        for (auto& [k, page] : p->loaded) {
            const auto& b = page.b;
            if (!b.valid() || b.y > cut) {
                continue;
            }
            Vec a = Point(b.x - 3, b.y - 3, b.z - 3) - camera.position,
                t = Point(b.u + 4, b.v + 4, b.w + 4) - camera.position;
            Vec mid = (a + t) * .5f, r = (t - a) * .5f;
            if (std::any_of(planes.begin(), planes.end(), [&](auto v) {
                    return glm::dot(Vec(v), mid) + v.w + glm::dot(glm::abs(Vec(v)), r) < 0;
                })) {
                continue;
            }
            const double distance = std::max(1., double(glm::length(mid)));
            const double extent = camera.planar() ? std::max(b.u - b.x + 1, b.w - b.z + 1)
                                                  : std::max({b.u - b.x + 1, b.v - b.y + 1, b.w - b.z + 1});
            if (extent * scale / distance >= pixelThreshold) {
                continue;
            }
            const auto low = Point(b.x, b.y, b.z) - anchor;
            const auto high = Point(b.u + 1, b.v + 1, b.w + 1) - anchor;
            const uint32_t hash =
                uint32_t(k.x * 73856093) ^ uint32_t(k.y * 19349663) ^ uint32_t(k.z * 83492791);
            const float variation = .85f + float(hash & 31u) / 255.f;
            proxies.push_back({glm::vec4(low, 1.f), glm::vec4(high, 1.f),
                               glm::vec4(.34f * variation, .48f * variation, .38f * variation, 1.f)});
            proxyKeys.insert(k);
        }
    }
    if (!proxies.empty()) {
        glUseProgram(p->programs->lod);
        glBindVertexArray(p->lodVao);
        glBindBuffer(GL_ARRAY_BUFFER, p->lodVbo);
        const size_t bytes = proxies.size() * sizeof(LodProxy);
        if (bytes > p->lodCapacity) {
            p->lodCapacity = std::max<size_t>(1 << 20, std::bit_ceil(bytes));
            glBufferData(GL_ARRAY_BUFFER, p->lodCapacity, nullptr, GL_DYNAMIC_DRAW);
        }
        glBufferSubData(GL_ARRAY_BUFFER, 0, bytes, proxies.data());
        glUniformMatrix4fv(uniform(p->programs->lod, "view"), 1, GL_FALSE, &raster[0][0]);
        glDrawArraysInstanced(GL_TRIANGLES, 0, 36, GLsizei(proxies.size()));
        glBindVertexArray(0);
        glUseProgram(id);
        stats.lod = proxies.size();
        stats.visible += proxies.size();
    }
    for (auto& [k, page] : p->loaded) {
        if (proxyKeys.contains(k)) {
            continue;
        }
        auto& b = page.b;
        if (!b.valid() || b.y > cut) {
            continue;
        }
        Vec a = Point(b.x - 3, b.y - 3, b.z - 3) - camera.position,
            t = Point(b.u + 4, b.v + 4, b.w + 4) - camera.position;
        Vec mid = (a + t) * .5f, r = (t - a) * .5f;
        if (std::any_of(planes.begin(), planes.end(), [&](auto v) {
                return glm::dot(Vec(v), mid) + v.w + glm::dot(glm::abs(Vec(v)), r) < 0;
            })) {
            continue;
        }
        Vec offset = Point(k.x, k.y, k.z) - anchor;
        ++stats.visible;
        if (use && page.solid.arena) {
            const auto& solid = page.solid;
            auto& group = groups[page.solid.vbo];
            for (int i = 0; i < page.solid.n; i += 128) {
                group.push_back({glm::vec4(offset, 0),
                                 glm::uvec4(solid.texture ? i : solid.base + i, std::min(128, solid.n - i),
                                            solid.wordOffset + 1, 0)});
            }
        } else {
            glUniform3fv(u, 1, &offset[0]);
            glUniform1i(h, cut - k.y);
            glUniform1i(pageOffset, page.solid.wordOffset);
            if (page.solid.texture && boundTexture != page.solid.texture) {
                boundTexture = page.solid.texture;
                glBindTexture(GL_TEXTURE_BUFFER, boundTexture);
            }
            page.solid.draw();
        }
        stats.faces += page.solid.n;
        const float depth = float(glm::dot(Point(mid), back));
        // On classic GL, large transparent triangles crossing the eye plane can
        // lose coverage. Only nearby pages can intersect the eye's 16x16 cell.
        const bool nearby = !p->drawBase && !camera.planar() && !page.slices.empty() &&
                            glm::length(glm::max(glm::abs(mid) - r, Vec(0))) < 24.f;
        for (const auto& slice : page.slices) {
            const double height = double(k.y) + slice.height;
            const double distance = camera.planar() ? -height * back.y : std::abs(height - eye.y);
            alpha.push_back({distance, depth, slice, offset, k.y, &page, nearby});
        }
    }
    glUniform1i(pageOffset, -1);
    glBindTexture(GL_TEXTURE_BUFFER, 0);
    if (use) {
        glUniform1i(uniform(id, "accelerated"), 1);
        glUniform1i(h, 2048);
        for (auto& [buffer, work] : groups) {
            for (size_t j = 0; j < work.size(); j += Accelerator::maxGroups) {
                auto n = std::min(Accelerator::maxGroups, work.size() - j);
                fast.tasks.assign(work.begin() + j, work.begin() + j + n);
                fast.render(id, buffer, camera, raster);
            }
        }
        glUniform1i(uniform(id, "accelerated"), 0);
    }
    std::stable_sort(alpha.begin(), alpha.end(), [](auto& a, auto& b) {
        if (a.layerDistance != b.layerDistance) {
            return a.layerDistance > b.layerDistance;
        }
        return a.depth < b.depth;
    });
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    // Include the nearest visible water or glass fragment for orbit picks only.
    glDepthMask(depthPixel ? GL_TRUE : GL_FALSE);
    for (auto& a : alpha) {
        glUniform3fv(u, 1, &a.offset[0]);
        glUniform1i(h, cut - a.y);
        a.page->drawBlend(a.slice, p->drawBase, a.nearby);
        stats.faces += a.slice.count;
        stats.blend += a.slice.count;
    }
    glDepthMask(GL_TRUE);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);
    glActiveTexture(GL_TEXTURE0);
    glBindVertexArray(0);
    glUseProgram(0);
    glEnable(GL_MULTISAMPLE);
    if (depthPixel) {
        glDisable(GL_SCISSOR_TEST);
    }
    if (guard) {
        glViewport(0, 0, camera.width, camera.height);
    }
    valid("world");
    return stats;
}

std::optional<Point> Graphics::pick(const Camera& c, double x, double y) {
    int i = std::clamp(int(x * c.width), 0, c.width - 1),
        j = std::clamp(int(y * c.height), 0, c.height - 1);
    float depth = 1;
    glReadPixels(i, c.height - j - 1, 1, 1, GL_DEPTH_COMPONENT, GL_FLOAT, &depth);
    if (depth >= 1) {
        return {};
    }
    return c.point((i + .5) / c.width, (j + .5) / c.height, depth);
}

void Graphics::glass(int w, int h, float px, const std::vector<glm::vec4>& panes, bool dark) {
    if (panes.empty()) {
        return;
    }
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, p->back);
    if (p->width != w || p->height != h) {
        p->width = w;
        p->height = h;
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        for (GLenum param : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) {
            glTexParameteri(GL_TEXTURE_2D, param, GL_CLAMP_TO_EDGE);
        }
    }
    if (p->loaded.empty()) {
        auto g = p->programs->glass;
        glUseProgram(g);
        glBindVertexArray(p->quad);
        glUniform2f(uniform(g, "size"), float(w), float(h));
        glUniform4f(uniform(g, "pane"), 0, 0, float(w), float(h));
        glUniform1i(uniform(g, "welcome"), 1);
        glUniform1i(uniform(g, "dark"), dark);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
        glUniform1i(uniform(g, "welcome"), 0);
    }
    glCopyTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, 0, 0, w, h);
    glGenerateMipmap(GL_TEXTURE_2D);
    auto g = p->programs->glass;
    glUseProgram(g);
    glBindVertexArray(p->quad);
    glUniform2f(uniform(g, "size"), float(w), float(h));
    glUniform1f(uniform(g, "px"), px);
    glUniform1i(uniform(g, "dark"), dark);
    glUniform1i(uniform(g, "source"), 0);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    for (auto& a : panes) {
        glUniform4fv(uniform(g, "pane"), 1, &a[0]);
        glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    }
    glBindVertexArray(0);
    glDisable(GL_BLEND);
    glUseProgram(0);
    valid("glass");
}

void Graphics::capture(int w, int h, const Path& path) {
    std::vector<uint8_t> pixels(size_t(w) * h * 4);
    glPixelStorei(GL_PACK_ALIGNMENT, 1);
    glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
    valid("screenshot");
    for (size_t i = 3; i < pixels.size(); i += 4) {
        pixels[i] = 255;
    }
    auto write = [](void* file, void* data, int bytes) {
        static_cast<std::ofstream*>(file)->write((char*)data, bytes);
    };
    std::ofstream f(path, std::ios::binary);
    stbi_flip_vertically_on_write(1);
    ensure(stbi_write_png_to_func(write, &f, w, h, 4, pixels.data(), w * 4) && f.flush(),
           "Could not save screenshot");
}
} // namespace mp
