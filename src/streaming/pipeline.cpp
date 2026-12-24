#include "streaming/pipeline.hpp"
#include <iostream>
#include <cstring>

namespace mp {
namespace {
// Material IDs must keep their meaning in unchanged GPU pages.
// Changes to embedded packs invalidate all templates. External packs can be force-reloaded.
bool reusable(const World& a, const World& b) {
    return a.dim == b.dim && a.snapshot.root == b.snapshot.root && a.snapshot.rp == b.snapshot.rp &&
           a.snapshot.bp == b.snapshot.bp && a.snapshot.notes == b.snapshot.notes &&
           !fs::exists(b.snapshot.world / "resource_packs") &&
           !fs::exists(b.snapshot.world / "behavior_packs");
}

std::set<Key> differences(World& a, World& b) {
    std::set<Key> dirty;
    // Across a page boundary water corners include horizontal diagonals and the layer above.
    auto mark = [&](Pos p) {
        for (int x = -1; x <= 1; x++) {
            for (int y = -1; y <= 1; y++) {
                for (int z = -1; z <= 1; z++) {
                    dirty.insert(pageOf({p.x + x, p.y + y, p.z + z}));
                }
            }
        }
    };
    // Block entity records can change without any palette or block index changing.
    const auto& oldVisuals = a.active().entities;
    const auto& newVisuals = b.active().entities;
    for (const auto& [position, visuals] : oldVisuals) {
        auto found = newVisuals.find(position);
        if (found == newVisuals.end() || found->second != visuals) {
            mark(position);
        }
        if (dirty.size() > 128) {
            return dirty;
        }
    }
    for (const auto& [position, visuals] : newVisuals) {
        if (!oldVisuals.contains(position)) {
            mark(position);
        }
        if (dirty.size() > 128) {
            return dirty;
        }
    }
    auto& before = a.active().records;
    auto& after = b.active().records;
    for (auto& [k, r] : before) {
        auto x = after.find(k);
        if (x == after.end() || r.hash != x->second.hash || r.n != x->second.n ||
            std::memcmp(a.cache.read(r.offset, r.n).data(), b.cache.read(x->second.offset, r.n).data(),
                        r.n)) {
            mark(k);
        }
        if (dirty.size() > 128) {
            return dirty;
        }
    }
    for (auto& [k, r] : after) {
        if (!before.contains(k)) {
            mark(k);
        }
        if (dirty.size() > 128) {
            break;
        }
    }
    return dirty;
}
} // namespace

void Pipeline::run() {
    std::unique_ptr<World> previous;
    std::unique_ptr<Terrain> retained;
    uint64_t committed = 0;
    unsigned rounds = 0;
    for (;;) {
        Request next;
        uint64_t rev;
        {
            std::unique_lock lock(mutex);
            condition.wait(lock, [&] {
                return quitting || request.has_value();
            });
            if (quitting) {
                return;
            }
            next = std::move(*request);
            request.reset();
            rev = ticket.load();
        }
        auto stop = [&] {
            return ticket.load() != rev;
        };
        try {
            auto start = Clock::now();
            auto ptr = std::make_unique<World>(next.input, stop);
            auto& w = *ptr;
            if (stop()) {
                continue;
            }
            if (!w.snapshot.choices.empty()) {
                std::lock_guard lock(mutex);
                if (!stop()) {
                    choices = std::move(w.snapshot.choices);
                    done = true;
                }
                continue;
            }
            auto ptrMesh = std::make_unique<Terrain>(w);
            Terrain& mesh = *ptrMesh;
            Manifest info;
            info.revision = rev;
            std::set<Key> dirty;
            if (next.reload && previous && next.base == committed && reusable(*previous, w) &&
                next.input.packs.empty()) {
                dirty = differences(*previous, w);
                if (dirty.empty() && previous->snapshot.title == w.snapshot.title &&
                    previous->dimensions.size() == w.dimensions.size() &&
                    previous->fingerprint == w.fingerprint &&
                    previous->active().columns == w.active().columns) {
                    std::lock_guard lock(mutex);
                    if (!stop()) {
                        same = true;
                        done = true;
                        seconds = std::chrono::duration<double>(Clock::now() - start).count();
                    }
                    continue;
                }
                if (dirty.size() <= 128 && rounds < 16 &&
                    dirty.size() <= std::max<size_t>(8, mesh.pages.size() / 4)) {
                    info.delta = true;
                    mesh.inheritModels(*retained);
                    for (auto k : dirty) {
                        if (!mesh.pages.contains(k) && retained->pages.contains(k)) {
                            info.removed.push_back(k);
                        }
                    }
                }
            }
            info.bounds = w.active().bounds;
            info.dim = w.dim;
            info.total = mesh.pages.size();
            info.name = w.snapshot.title;
            info.root = w.snapshot.root.empty() ? "." : w.snapshot.root;
            if (const auto& spawn = w.snapshot.spawn; spawn && w.dim == 0) {
                info.spawn = Point(spawn->x, spawn->y, spawn->z);
            }
            info.notes = w.snapshot.notes;
            info.records = w.active().records.size();
            for (auto& [dim, a] : w.dimensions) {
                info.dims.push_back(dim);
            }
            if (w.active().unsupported) {
                info.notes.push_back("Unsupported layers: " + std::to_string(w.active().unsupported));
            }
            if (!info.total && w.active().unsupported) {
                throw std::runtime_error("Unsupported legacy format: convert a copy before opening");
            }
            if (!info.bounds.valid()) {
                throw std::runtime_error("No stored subchunks in this dimension");
            }
            auto b = info.bounds;
            const Point middle = (Point(b.x, b.y, b.z) + Point(b.u, b.v, b.w)) * .5;
            Point point = next.focus.value_or(info.spawn.value_or(middle));
            std::vector<Key> order;
            for (auto& [k, v] : mesh.pages) {
                if (!info.delta || dirty.contains(k)) {
                    order.push_back(k);
                }
            }
            const size_t initialPages =
                next.complete || info.delta ? order.size() : std::min(order.size(), size_t(1024));
            info.expected = initialPages;
            info.streaming = initialPages < order.size();
            info.scan = std::chrono::duration<double>(Clock::now() - start).count();
            {
                std::lock_guard lock(mutex);
                if (stop()) {
                    continue;
                }
                meta = info;
                focus = point;
            }

            uint64_t last = uint64_t(-1);
            size_t built = 0;
            if (info.expected == 0) {
                initialReady = true;
            }
            while (!order.empty() && !stop()) {
                bool sort = false;
                {
                    std::lock_guard lock(mutex);
                    if (focusRevision != last) {
                        point = focus;
                        last = focusRevision;
                        sort = true;
                    }
                }
                if (sort) {
                    auto score = [&](Key q) {
                        double dx = q.x + 32 - point.x, dz = q.z + 32 - point.z,
                               dy = std::max(0., std::abs(q.y + 128 - point.y) - 128);
                        return dx * dx + dz * dz + 4 * dy * dy;
                    };
                    std::sort(order.begin(), order.end(), [&](auto a, auto b) {
                        return score(a) > score(b);
                    });
                }
                auto k = order.back();
                order.pop_back();
                auto packet = mesh.build(k, stop);
                if (next.input.strict && !packet.notes.empty()) {
                    throw std::runtime_error(packet.notes.front());
                }
                std::unique_lock lock(mutex);
                condition.wait(lock, [&] {
                    return stop() || (queued < (24u << 20) && pending.size() < 48);
                });
                if (stop()) {
                    break;
                }
                queued += packet.page.bytes() + packet.templates.size() * sizeof(Vertex);
                pending.push_back(std::move(packet));
                ++made;
                ++built;
                if (built == info.expected) {
                    initialReady = true;
                }
            }
            std::lock_guard lock(mutex);
            if (stop()) {
                continue;
            }
            mesh.loaded.clear();
            mesh.recent.clear();
            committed = rev;
            rounds = info.delta ? rounds + 1 : 0;
            retained = std::move(ptrMesh);
            previous = std::move(ptr);
            seconds = std::chrono::duration<double>(Clock::now() - start).count();
            done = true;
        } catch (std::exception& e) {
            std::lock_guard lock(mutex);
            if (!stop()) {
                error = e.what();
                done = true;
            }
        }
    }
}
} // namespace mp

namespace mp {
Pipeline::Pipeline()
    : worker([this] {
        run();
    }) {
}
} // namespace mp

namespace mp {
Pipeline::~Pipeline() {
    {
        std::lock_guard g(mutex);
        quitting = true;
        ++ticket;
    }
    condition.notify_all();
    worker.join();
}

void Pipeline::start(Request req) {
    std::lock_guard g(mutex);
    ++ticket;
    request = std::move(req);
    pending.clear();
    queued = 0;
    choices.clear();
    error.clear();
    meta.reset();
    done = false;
    same = false;
    initialReady = false;
    made = 0;
    seconds = 0;
    condition.notify_all();
}

void Pipeline::cancel() {
    std::lock_guard g(mutex);
    ++ticket;
    request.reset();
    pending.clear();
    queued = 0;
    meta.reset();
    done = false;
    initialReady = false;
    condition.notify_all();
}

void Pipeline::aim(Point center) {
    std::lock_guard g(mutex);
    if (glm::length(focus - center) > 31.) {
        focus = center;
        ++focusRevision;
    }
}

std::optional<Manifest> Pipeline::metadata() {
    std::lock_guard g(mutex);
    std::optional<Manifest> result;
    result.swap(meta);
    return result;
}

std::vector<std::string> Pipeline::pickWorld() {
    std::lock_guard g(mutex);
    std::vector<std::string> out;
    choices.swap(out);
    return out;
}

std::string Pipeline::problem() {
    std::lock_guard g(mutex);
    std::string e;
    e.swap(error);
    return e;
}

bool Pipeline::pop(Packets& packet) {
    std::lock_guard g(mutex);
    if (pending.empty()) {
        return false;
    }
    queued -= pending.front().page.bytes() + pending.front().templates.size() * sizeof(Vertex);
    packet = std::move(pending.front());
    pending.pop_front();
    condition.notify_all();
    return true;
}

bool Pipeline::drained() {
    std::lock_guard g(mutex);
    return done && pending.empty();
}
} // namespace mp
