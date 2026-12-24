#pragma once
#include "terrain/terrain.hpp"
#include <optional>
#include <chrono>
#include <thread>

namespace mp {
using Clock = std::chrono::steady_clock;

struct Manifest {
    Bounds bounds;
    std::string name, root;
    std::optional<Point> spawn;
    std::vector<int> dims;
    std::vector<std::string> notes;
    uint64_t revision = 0;
    bool delta = false;
    std::vector<Key> removed;
    size_t expected = 0, total = 0, records = 0;
    bool streaming = false;
    int dim = 0;
    double scan = 0;
};

struct Request {
    Input input;
    bool reload = false;
    std::optional<Point> focus;
    uint64_t base = 0;
    bool complete = false;
};

class Pipeline {
    std::mutex mutex;
    std::condition_variable condition;
    std::deque<Packets> pending;
    size_t queued = 0;
    std::optional<Request> request;
    std::optional<Manifest> meta;
    std::vector<std::string> choices;
    std::string error;
    std::atomic<uint64_t> ticket{0};
    bool quitting = false;
    Point focus{};
    uint64_t focusRevision = 0;
    std::thread worker;
    void run();

  public:
    std::atomic<bool> done{false}, same{false}, initialReady{false};
    std::atomic<size_t> made{0};
    std::atomic<double> seconds{0};
    Pipeline();
    ~Pipeline();
    void start(Request req);
    void cancel();
    void aim(Point center);
    std::optional<Manifest> metadata();
    std::vector<std::string> pickWorld();
    std::string problem();
    bool pop(Packets& packet);
    bool drained();
};
} // namespace mp
