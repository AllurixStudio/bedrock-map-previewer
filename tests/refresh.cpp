#include "entities.hpp"
#include "storage/game_data.hpp"
#include "terrain/special_blocks.hpp"
#include "app/app.hpp"
#include "platform/platform.hpp"
#include <leveldb/db.h>
#include <fstream>
#include <iostream>

namespace {
using namespace mp;

void appendInt(std::string& bytes, int32_t value) {
    bytes.append(reinterpret_cast<const char*>(&value), sizeof(value));
}

// Uncompressed v9 subchunk: one storage, one persistent NBT block state.
std::string solidStone() {
    std::string payload("\x09\x01\x00\x00", 4);
    payload.append("\x0a\x00\x00\x08\x04\x00name\x0f\x00minecraft:stone\x00", 28);
    return payload;
}

void writeColumn(const Path& world, bool create, bool remove) {
    leveldb::Options options;
    options.create_if_missing = create;
    options.compression = leveldb::kZlibRawCompression;
    leveldb::DB* raw = nullptr;
    auto result = leveldb::DB::Open(options, utf(world / "db"), &raw);
    ensure(result.ok(), result.ToString());
    std::unique_ptr<leveldb::DB> db(raw);
    for (int x = -20; x < 24; ++x) {
        if (!create && x != 0) {
            continue;
        }
        std::string key;
        appendInt(key, x);
        appendInt(key, 1);
        key.append("\x2f\x00", 2);
        auto status = remove ? db->Delete({}, key) : db->Put({}, key, solidStone());
        ensure(status.ok(), status.ToString());
    }
}

int checkGameData() {
    Temporary tmp;
    blocks::BlockAssets base({});
    const auto stone = base.resolve("minecraft:stone", Json::object());
    ensure(!stone.triangles.empty(), "Embedded block table did not resolve stone");
    const auto& original = stone.triangles.front().surface.texture;
    ensure(original.embedded && original.file.empty() && original.path().filename() == "stone.png",
           "Stone did not resolve from the executable");
    for (const auto* key : {"textures/blocks/stone", "textures/blocks/grass_side.tga",
                            "textures/blocks/bamboo_stem", "font/default8", "font/glyph_4E"}) {
        const auto texture = base.textureFile(key);
        std::string error;
        const auto pixels = decodeImage(texture, error);
        ensure(texture.embedded && error.empty() && !pixels.rgba.empty(),
               std::string("Missing embedded image: ") + key + " " + error);
    }
    const Path game = tmp.root / pathFromUtf8("游戏 数据");
    fixture::makePack(game);
    const auto selected = findGameData(game);
    const auto pack = selected.resources / "vanilla";
    ensure(selected.resources == game / "resource_packs" &&
               findGameData(pack).resources == selected.resources,
           "Explicit game data and pack roots should both work");
    blocks::BlockAssets custom({pack});
    const auto replaced = custom.resolve("minecraft:stone", Json::object());
    ensure(!replaced.triangles.empty() && fs::equivalent(replaced.triangles.front().surface.texture.file,
                                                         pack / "textures/blocks/test.png"),
           "Explicit pack did not override embedded stone");
    ensure(custom.textureFile("textures/blocks/bamboo_stem").embedded &&
               base.resolve("minecraft:stone", Json::object()).triangles.front().surface.texture ==
                   original,
           "Partial pack hid the embedded fallback or modified shared assets");
    return 0;
}

void waitForRead(App& app) {
    const auto end = Clock::now() + std::chrono::seconds(15);
    while (app.busy && Clock::now() < end) {
        app.update();
        SDL_Delay(1);
    }
    ensure(!app.busy, "Loading timed out");
}

void pressF5(App& app, bool force = false) {
    SDL_Event key{};
    key.type = SDL_EVENT_KEY_DOWN;
    key.key.key = SDLK_F5;
    key.key.mod = force ? SDL_KMOD_SHIFT : SDL_KMOD_NONE;
    ensure(SDL_PushEvent(&key), "Could not queue F5");
    SDL_Event event;
    while (SDL_PollEvent(&event)) {
        app.event(event);
    }
    ensure(app.busy, "Refresh event ignored");
    waitForRead(app);
}

Image pixels(App& app, const Path& out) {
    app.gpu->draw(app.cam, app.cut, app.water, app.grid);
    app.gpu->capture(app.cam.width, app.cam.height, out);
    std::string error;
    auto frame = decodeImage(out, error);
    ensure(error.empty() && frame.width == app.cam.width && frame.height == app.cam.height,
           "Capture does not match the viewport: " + error);
    return frame;
}

void expectSameFrame(const Image& before, const Image& after, const std::string& message) {
    ensure(before.width == after.width && before.height == after.height, message + ": viewport changed");
    if (before.rgba == after.rgba) {
        return;
    }
    // Compare image area, not the number of individual colour channels.
    const size_t pixelCount = size_t(before.width) * before.height;
    const size_t allowed = pixelCount / 20; // At most 5% of pixels may differ.
    size_t changed = 0;
    int left = before.width, right = -1, top = before.height, bottom = -1;
    int peak = 0;
    for (size_t i = 0; i < before.rgba.size(); i += 4) {
        int delta = 0;
        for (size_t c = i; c < i + 4; ++c) {
            delta = std::max(delta, std::abs(int(before.rgba[c]) - int(after.rgba[c])));
        }
        if (delta == 0) {
            continue;
        }
        const int x = int((i / 4) % before.width), y = int((i / 4) / before.width);
        left = std::min(left, x);
        right = std::max(right, x);
        top = std::min(top, y);
        bottom = std::max(bottom, y);
        ++changed;
        peak = std::max(peak, delta);
    }
    if (changed <= allowed) {
        return;
    }
    std::cerr << "Affected rectangle: (" << left << "," << top << ") to (" << right << "," << bottom
              << ")\n";
    throw std::runtime_error(message + ": " + std::to_string(changed) + "/" + std::to_string(pixelCount) +
                             " pixels differ (limit 5%), max delta " + std::to_string(peak));
}

void checkDripleaf() {
    Temporary tmp;
    auto folder = tmp.root / "textures/blocks";
    fs::create_directories(folder);
    for (auto texture : {"top", "side", "stem_top", "stem_bottom"}) {
        std::ofstream(folder / (std::string("small_dripleaf_") + texture + ".png"));
    }
    blocks::BlockAssets assets({tmp.root});
    for (int upper : {0, 1}) {
        State plant{"minecraft:small_dripleaf_block",
                    {{"upper_block_bit", upper}, {"minecraft:cardinal_direction", "east"}}};
        blocks::BlockModel model;
        model.triangles.resize(12);
        model.occludes = true;
        ensure(buildSpecialBlock(plant, assets, model), "Missing dripleaf model");
        ensure(!model.occludes && model.triangles.size() == (upper ? 14 : 4),
               "Dripleaf became an opaque cube");
        for (auto& face : model.triangles) {
            ensure(face.surface.renderMethod == "alpha_test", "Opaque plant texels");
        }
    }
}

void checkTemporaryLocation() {
    const auto expected = fs::canonical(pathFromUtf8(SDL_GetBasePath())) / "temp";
    Path first;
    {
        Temporary active;
        first = active.root;
        ensure(fs::equivalent(first.parent_path(), expected), "Snapshot is not beside the executable");
        Path second;
        {
            Temporary refresh;
            second = refresh.root;
            ensure(second != first && fs::equivalent(second.parent_path(), expected),
                   "Refresh reused the wrong directory");
            std::ofstream(second / "subchunks.bin") << "test";
        }
        ensure(fs::is_directory(first) && !fs::exists(second),
               "Refresh cleanup affected the active session");
    }
    ensure(!fs::exists(first) && fs::is_directory(expected), "Incorrect temporary directory cleanup");
}

glm::dvec2 project(const Camera& cam, Point point) {
    const auto clip = glm::dmat4(cam.matrix()) * glm::dvec4(point - cam.position, 1.);
    return {(1. + clip.x / clip.w) * .5 * cam.width, (1. - clip.y / clip.w) * .5 * cam.height};
}

void checkOrbit(App& app) {
    const auto saved = app.cam;
    app.cam.yaw = 0;
    app.cam.pitch = 45;
    app.cam.focus({8, 16, 24}, 15.);
    int width, height;
    SDL_GetWindowSize(app.win, &width, &height);
    SDL_Event button{};
    button.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    button.button.button = SDL_BUTTON_LEFT;
    button.button.clicks = 1;
    button.button.x = .7f * width;
    button.button.y = .5f * height;
    SDL_Event motion{};
    motion.type = SDL_EVENT_MOUSE_MOTION;
    motion.motion.xrel = 35;
    motion.motion.yrel = -10;
    auto press = [&](float x, Uint8 key = SDL_BUTTON_LEFT) {
        button.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
        button.button.button = key;
        button.button.x = x * width;
        motion.motion.x = button.button.x;
        motion.motion.y = button.button.y;
        app.event(button);
    };
    auto drag = [&] {
        motion.motion.x += motion.motion.xrel;
        motion.motion.y += motion.motion.yrel;
        app.event(motion);
    };
    auto release = [&] {
        button.type = SDL_EVENT_MOUSE_BUTTON_UP;
        app.event(button);
        ensure(!app.orbitAnchor, "Release left a stale pivot");
    };
    const auto start = app.cam;
    const glm::dvec2 center(app.cam.width * .5, app.cam.height * .5);
    std::array<Point, 4> path;
    for (float x : {.3f, .7f}) {
        app.cam = start;
        app.cam.orbitDistance = 5; // Deliberately wrong: the depth must come from the scene.
        press(x);
        ensure(app.orbitAnchor.has_value(), "Missing center pivot");
        const auto pivot = *app.orbitAnchor;
        ensure(std::abs(pivot.y - 16.) < .05, "Center pivot missed the visible surface");
        for (auto& sample : path) {
            drag();
            ensure(glm::distance(project(app.cam, pivot), center) < .01, "Center pivot drifted");
            if (x < .5f) {
                sample = app.cam.eye();
            } else {
                ensure(glm::distance(sample, app.cam.eye()) < 1e-7, "Press position changed orbit path");
            }
        }
        ensure(glm::distance(start.eye(), app.cam.eye()) > 1., "Spatial drag did not move the eye");
        release();
    }
    app.cam = start;
    const auto mods = SDL_GetModState();
    SDL_SetModState(SDL_KMOD_LALT);
    press(.7f);
    SDL_SetModState(mods);
    ensure(app.orbitAnchor.has_value(), "Alt press did not pick the visible stone");
    const Point fixed = *app.orbitAnchor;
    const auto pixel = project(app.cam, fixed);
    ensure(std::abs(fixed.y - 16.) < .02 && std::abs(pixel.x - .7 * app.cam.width) < 1.,
           "Alt orbit did not use the pressed pixel's surface");
    const double radius = glm::distance(app.cam.eye(), fixed);
    for (int i = 0; i < 4; ++i) {
        drag();
        ensure(glm::distance(project(app.cam, fixed), pixel) < .01, "Off-axis pivot drifted");
        ensure(std::abs(glm::distance(app.cam.eye(), fixed) - radius) < 1e-8, "Drag changed orbit radius");
    }
    release();
    app.cam = start;
    app.cam.pitch = -60;
    press(.7f);
    const auto skyPivot = start.eye() - app.cam.back() * start.orbitDistance;
    drag();
    ensure(glm::distance(project(app.cam, skyPivot), center) < .01, "Sky drag switched to free look");
    release();
    app.cam = start;
    press(.6f, SDL_BUTTON_RIGHT);
    const Point surface(8, 16, 24);
    drag();
    const auto delta = project(app.cam, surface) - center;
    ensure(std::abs(delta.x - 35. * app.cam.width / width) < .15 &&
               std::abs(delta.y + 10. * app.cam.height / height) < .15,
           "Pan did not track the center surface");
    release();
    const auto panned = app.cam.eye();
    app.cam = start;
    press(.6f, SDL_BUTTON_MIDDLE);
    drag();
    release();
    ensure(glm::distance(app.cam.eye(), panned) < 1e-8 && !app.picking && !app.recenter,
           "Middle drag must pan without selecting or focusing");
    button.button.clicks = 2;
    press(.6f, SDL_BUTTON_MIDDLE);
    release();
    drag();
    button.button.clicks = 1;
    ensure(!app.recenter && !app.picking && glm::distance(app.cam.eye(), panned) < 1e-8,
           "Middle click picked a block or release did not stop pan");
    app.cam = start;
    SDL_Event q{};
    q.type = SDL_EVENT_KEY_DOWN;
    q.key.key = SDLK_Q;
    app.event(q);
    drag();
    ensure(app.cam.eye() == start.eye(), "Q alone moved the camera");
    press(.6f, SDL_BUTTON_LEFT);
    drag();
    release();
    ensure(glm::distance(app.cam.eye(), panned) < 1e-8, "Q + left no longer pans");
    q.type = SDL_EVENT_KEY_UP;
    app.event(q);
    app.action("fit");
    const auto eyeBeforeTop = app.cam.eye();
    app.action("top");
    app.action("iso");
    ensure(app.cam.overview() && glm::distance(app.cam.eye(), eyeBeforeTop) < 1e-7,
           "Returning from top view changed overview framing");
    press(.7f);
    drag();
    ensure(glm::distance(project(app.cam, app.cam.center), center) < .01, "Overview lost map center");
    release();
    app.cam = saved;
    app.cam.switchTo(Projection::Perspective);
    app.cam.focus({8, 16, 24}, 15.);
    const auto freeEye = app.cam.eye();
    button.type = SDL_EVENT_MOUSE_BUTTON_DOWN;
    app.event(button);
    app.event(motion);
    ensure(app.cam.eye() == freeEye && app.cam.yaw != saved.yaw, "Perspective should turn in place");
    button.type = SDL_EVENT_MOUSE_BUTTON_UP;
    app.event(button);
    app.cam = saved;
}

void checkCameraControls() {
    Camera c;
    c.height = 900;
    c.yaw = c.pitch = 0;
    c.turn(100., -50.);
    ensure(std::abs(c.yaw + 20.) < 1e-9 && std::abs(c.pitch + 10.) < 1e-9,
           "Unexpected spatial rotation sensitivity");
    for (auto projection : {Projection::Spatial, Projection::Perspective}) {
        c.mode = projection;
        c.frame({-1024, 0, -8, 1023, 15, 7}, 0, 45);
        const Point target(0, 16, 0);
        c.position = target + c.back() * 125.;
        const auto sampleClip = c.matrix() * glm::vec4(target - c.position, 1.);
        const float depth = std::round((sampleClip.z / sampleClip.w * .5f + .5f) * 16777215.f) / 16777215.f;
        ensure(depth > 0 && depth < 1 && glm::distance(c.point(.5, .5, depth), target) < .001,
               "Distant picking lost depth precision on a narrow map");
        const auto distantEye = c.eye();
        c.setSceneBounds({-1024, 0, -8, 1023, 159, 159});
        const auto nearPoint = glm::dmat4(c.matrix()) * glm::dvec4(-.1 * c.back(), 1.);
        ensure(c.eye() == distantEye && std::abs(nearPoint.z) < nearPoint.w,
               "Expanded bounds clipped nearby terrain or moved the eye");
        c.frame({-1024, -64, -1024, 1023, 319, 1023});
        for (double x : {-1024., 1024.}) {
            for (double y : {-64., 320.}) {
                for (double z : {-1024., 1024.}) {
                    auto clip = glm::dmat4(c.matrix()) * glm::dvec4(Point(x, y, z) - c.position, 1.);
                    ensure(clip.w > 0 && glm::all(glm::lessThanEqual(glm::abs(Point(clip)), Point(clip.w))),
                           "Overview clips a corner");
                }
            }
        }
        c.focus({0, 100, 0}, .5);
        const auto origin = c.eye();
        const auto before = c.matrix();
        c.scroll(12, 10, .93, .03);
        ensure(glm::length(c.eye() - origin + 30. * c.back()) < 1e-9, "3D wheel steered off axis");
        // Only clip-space depth may change when the eye moves. X, Y and W must not.
        const auto after = c.matrix();
        for (int column = 0; column < 4; ++column) {
            for (int row : {0, 1, 3}) {
                ensure(after[column][row] == before[column][row], "3D wheel changed field of view");
            }
        }
        c.scroll(-12, 10);
        c.turn(140, 52);
        ensure(glm::length(c.eye() - origin) < 1e-9 && c.matrix() != before, "Free turn moved the eye");
        c.switchTo(Projection::Top);
        c.switchTo(projection);
        ensure(glm::length(c.eye() - origin) < 1e-9, "Top transition moved eye");
    }
}

Path sessionFolder;
ViewPose savedPose;

void createMap(const Path& source, int x, int z) {
    fs::create_directory(source);
    std::string body("\x0a\x00\x00", 3);
    auto tag = [&](const char* name, int value) {
        body.append("\x03\x06\x00", 3);
        body += name;
        appendInt(body, value);
    };
    tag("SpawnX", x);
    tag("SpawnY", -12);
    tag("SpawnZ", z);
    body.push_back(0);
    std::string metadata;
    appendInt(metadata, 10);
    appendInt(metadata, int(body.size()));
    metadata += body;
    std::ofstream(source / "level.dat", std::ios::binary).write(metadata.data(), metadata.size());
    writeColumn(source, true, false);
}

// Four chunks meet at the origin on four different drawing pages. Flat colours
// make even a one-pixel change of the order of water and ice detectable.
void addIceSheet(const Path& world) {
    leveldb::Options options;
    options.compression = leveldb::kZlibRawCompression;
    leveldb::DB* raw = nullptr;
    auto status = leveldb::DB::Open(options, utf(world / "db"), &raw);
    ensure(status.ok(), status.ToString());
    std::unique_ptr<leveldb::DB> db(raw);
    std::string layer("\x09\x01\x00\x10", 4);
    for (int column = 0; column < 256; ++column) {
        layer.append(12, 1);
        layer.push_back(2);
        layer.append(3, 0);
    }
    appendInt(layer, 3);
    for (std::string name : {"minecraft:air", "minecraft:water", "minecraft:ice"}) {
        layer.append("\x0a\0\0\x08\x04\0name", 10);
        layer.push_back(char(name.size()));
        layer.push_back(0);
        layer += name;
        layer.push_back(0);
    }
    for (int x : {-1, 0}) {
        for (int z : {-1, 0}) {
            std::string key;
            appendInt(key, x);
            appendInt(key, z);
            key.append("\x2f\0", 2);
            status = db->Put({}, key, layer);
            ensure(status.ok(), status.ToString());
        }
    }
}

int checkPageCache(App& app) {
    Temporary tmp;
    Input input;
    input.path = tmp.root / "world";
    createMap(input.path, 0, 0);
    addIceSheet(input.path);
    // Both renderers must receive the same models, atlas and draw order.
    // Only the second scene is limited to a single streaming batch.
    constexpr size_t budget = 3ull << 20;
    auto limited = std::make_unique<Graphics>(app.gpu.get(), budget);
    auto stop = [] {
        return false;
    };
    World world(input, stop);
    Terrain mesh(world);
    for (const auto& page : mesh.pages) {
        auto packet = mesh.build(page.first, stop);
        app.gpu->submit(packet);
        limited->submit(packet);
    }
    app.cam.mode = Projection::Perspective;
    app.cam.frame(world.active().bounds, 19, 43);
    app.cam.focus({0, 12, 14}, 26.);
    const auto reference = pixels(app, tmp.root / "resident.png");
    const size_t raw = app.gpu->rawBytes();
    ensure(raw > 0 && app.gpu->spilledBytes() == 0, "Unexpected resident page counts");
    const auto expected = app.gpu->draw(app.cam, app.cut, app.water, app.grid);
    ensure(expected.faces > expected.blend && expected.blend > 0, "Fixture requires both render passes");
    app.gpu.swap(limited);
    ensure(app.gpu->spilledBytes() == raw && app.gpu->reservedBytes() <= budget,
           "Streamed pages exceeded the buffer budget or lost instances");
    auto streamed = app.gpu->draw(app.cam, app.cut, app.water, app.grid);
    ensure(streamed.visible == expected.visible && streamed.faces == expected.faces &&
               streamed.blend == expected.blend,
           "Missing solid or transparent faces after streaming");
    expectSameFrame(reference, pixels(app, tmp.root / "streamed.png"), "Streamed geometry differs");
    app.gpu->clear();
    ensure(!app.gpu->reservedBytes() && !app.gpu->spilledBytes(), "Stale cache after clear");
    return 0;
}

int checkIce(App& app) {
    Temporary tmp;
    app.history = History(tmp.root / "test-history.json");
    Input input;
    input.path = tmp.root / "world";
    createMap(input.path, 0, 0);
    addIceSheet(input.path);
    input.packs.push_back(tmp.root / "flat");
    fixture::makeFlatIcePack(input.packs.front());
    app.load(input);
    waitForRead(app);
    ensure(app.ready && !app.failed, "Failed to load ice fixture: " + app.toast);
    app.cam.mode = Projection::Perspective;
    app.cam.yaw = 24;
    auto sample = [&](double pitch, const char* file) {
        app.cam.pitch = pitch;
        app.cam.focus({0, 12, 0}, 3.);
        const auto path = tmp.root / file;
        const auto image = pixels(app, path);
        int darkest = 255, brightest = 0;
        std::array<int, 256> counts{};
        for (int y = image.height / 3; y < image.height * 2 / 3; ++y) {
            for (int x = image.width / 3; x < image.width * 2 / 3; ++x) {
                const int red = image.rgba[(y * image.width + x) * 4];
                ++counts[red];
                darkest = std::min(darkest, red);
                brightest = std::max(brightest, red);
            }
        }
        if (brightest - darkest > 3) {
            const int common = int(std::max_element(counts.begin(), counts.end()) - counts.begin());
            std::cerr << file << " red range " << darkest << ".." << brightest << ", mode " << common
                      << " (" << counts[common] << " pixels)\n";
            int shown = 0;
            for (int y = image.height / 3; y < image.height * 2 / 3 && shown < 6; ++y) {
                for (int x = image.width / 3; x < image.width * 2 / 3 && shown < 6; ++x) {
                    const auto i = (y * image.width + x) * 4;
                    if (std::abs(int(image.rgba[i]) - common) > 1) {
                        std::cerr << x << "," << y << " RGB " << int(image.rgba[i]) << ","
                                  << int(image.rgba[i + 1]) << "," << int(image.rgba[i + 2]) << '\n';
                        ++shown;
                    }
                }
            }
        }
        return std::pair{darkest, brightest - darkest};
    };
    const auto [above, aboveSpread] = sample(52, "above.png");
    const auto [below, belowSpread] = sample(-52, "below.png");
    ensure(aboveSpread <= 3 && belowSpread <= 3, "Ice surface has a seam at a page boundary");
    ensure(above > below + 30, "Submerged camera did not see the water in front of the ice");
    return 0;
}

int checkSignRefresh(App& app) {
    Temporary tmp;
    app.history = History(tmp.root / "test-history.json");
    Input input;
    input.path = tmp.root / "world";
    input.game = tmp.root / "data";
    input.strict = true;
    createMap(input.path, -1, -1);
    fixture::makePack(input.game);
    fixture::checkModels(input.game);
    fixture::writeSign(input.path, "A", true);
    app.load(input);
    waitForRead(app);
    ensure(app.ready && !app.failed, "Failed to load sign fixture: " + app.toast);
    app.cam.yaw = 0;
    app.cam.pitch = 0;
    app.cam.focus({-.5, -.3, -.5}, 2);
    const auto before = pixels(app, tmp.root / "front.png");
    fixture::writeSign(input.path, "B", false);
    pressF5(app);
    ensure(!app.failed && app.manifest.delta && app.pages > 0 && app.pages < app.manifest.total,
           "Sign-only refresh did not invalidate local pages");
    const auto after = pixels(app, tmp.root / "changed.png");
    ensure(before.rgba != after.rgba, "Sign text change did not affect pixels");
    pressF5(app, true);
    ensure(!app.failed, "Full sign reload failed: " + app.toast);
    expectSameFrame(after, pixels(app, tmp.root / "full.png"), "Sign-only F5 differs from full reload");
    return 0;
}

void setBoundaryView(App& app) {
    app.cam.yaw = 21;
    app.cam.pitch = 40;
    app.cam.focus(Point(8, 12, 24), 39);
    app.cut = 21;
    app.grid = true;
}

// Use the original oblique view and real repeating stone texture. Running this
// with MP_NO_COMPUTE also exercises the macOS rendering path on other hosts.
int checkClassicSampling(App& app) {
    Temporary tmp;
    app.history = History(tmp.root / "test-history.json");
    Input input;
    input.path = tmp.root / "world";
    createMap(input.path, -9, 26);
    app.load(input);
    waitForRead(app);
    ensure(app.ready && !app.failed, "Cannot load embedded stone fixture: " + app.toast);
    setBoundaryView(app);
    const auto before = pixels(app, tmp.root / "before.png");
    writeColumn(input.path, false, true);
    pressF5(app);
    ensure(!app.failed && app.manifest.delta && app.pages == 2, "Missing two-page stone refresh");
    const auto after = pixels(app, tmp.root / "after.png");
    ensure(before.rgba != after.rgba, "Stone deletion was not visible");
    expectSameFrame(after, pixels(app, tmp.root / "repeat.png"), "Unchanged stone sampling drifted");
    pressF5(app, true);
    ensure(!app.failed && !app.manifest.delta, "Full stone reload failed: " + app.toast);
    expectSameFrame(after, pixels(app, tmp.root / "full.png"), "Stone sampling changed on full reload");
    return 0;
}

int exercise(App& app) {
    checkTemporaryLocation();
    checkCameraControls();
    checkDripleaf();
    Temporary tmp;
    app.history = History(sessionFolder / "recent-maps.json");
    auto source = sessionFolder / "first map";
    createMap(source, -9, 26);
    std::ifstream level(source / "level.dat", std::ios::binary);
    std::string metadata{std::istreambuf_iterator<char>(level), {}};
    level.close();
    Input input;
    input.path = source;
    // A solid test texture isolates geometry, view state and page invalidation
    // from texel selection. The embedded texture has its own exact check.
    input.game = sessionFolder / "data";
    fixture::makePack(input.game);
    app.load(input);
    waitForRead(app);
    ensure(app.ready && !app.failed, "Initial open failed: " + app.toast);
    ensure(app.cam.eye() == Point(-9, 128, 26), "First open did not use spawn X/Z and eye Y=128");
    checkOrbit(app);
    const auto eye = app.cam.eye();
    SDL_Event wheel{};
    wheel.type = SDL_EVENT_MOUSE_WHEEL;
    wheel.wheel.y = 1;
    app.event(wheel);
    ensure(glm::length(app.cam.eye() - eye + app.cam.back() * 2.5) < 1e-8, "SDL wheel did not fly");
    app.action("minus");
    ensure(glm::length(app.cam.eye() - eye) < 1e-8, "Button did not reverse wheel");
    setBoundaryView(app);
    app.action("save");
    const auto view = app.cam.matrix();
    const auto position = app.cam.position;
    const auto base = pixels(app, tmp.root / "before.png");
    pressF5(app);
    ensure(!app.failed && app.pipe.same && app.pages == 0, "Unchanged refresh uploaded pages");
    writeColumn(source, false, true);
    pressF5(app);
    ensure(!app.failed && app.manifest.delta && app.pages == 2, "Boundary edit should rebuild two pages");
    const auto changed = pixels(app, tmp.root / "changed.png");
    ensure(base.rgba != changed.rgba, "Visible deletion did not affect output");
    expectSameFrame(changed, pixels(app, tmp.root / "repeat.png"), "Repeated delta frame changed");
    pressF5(app, true);
    ensure(!app.failed && !app.manifest.delta && app.pages == app.manifest.total, "Full reload skipped");
    ensure(app.cam.position == position && app.cam.matrix() == view, "Full reload moved the camera");
    expectSameFrame(changed, pixels(app, tmp.root / "full.png"), "Delta disagrees with full reload");
    const auto revision = app.manifest.revision;
    const auto* scene = app.gpu.get();
    std::ofstream(source / "level.dat", std::ios::binary).put(0);
    pressF5(app);
    ensure(app.failed, "Truncated level.dat was accepted");
    ensure(app.ready && app.manifest.revision == revision && app.gpu.get() == scene,
           "Failed refresh replaced the active scene");
    ensure(app.cam.matrix() == view && app.grid && app.cut == 21, "Failed refresh changed the view");
    expectSameFrame(changed, pixels(app, tmp.root / "failed.png"), "Failed refresh changed pixels");
    std::ofstream(source / "level.dat", std::ios::binary).write(metadata.data(), metadata.size());
    writeColumn(source, false, false);
    app.action("refresh");
    waitForRead(app);
    ensure(!app.failed, "Toolbar retry failed: " + app.toast);
    ensure(app.cam.position == position && app.cam.matrix() == view, "Retry moved the camera");
    expectSameFrame(base, pixels(app, tmp.root / "retry.png"), "Toolbar retry did not restore pixels");
    ensure(app.cam.matrix() == view && app.saved.size() == 1 && app.grid && app.cut == 21,
           "Lost view state");
    app.action("persp");
    app.cam.turn(57., -23.);
    app.cam.scroll(3.75, 10.);
    savedPose = app.cam;
    Input second;
    second.path = sessionFolder / pathFromUtf8("第二张 地图");
    ensure(second.path.filename() == Path(u8"第二张 地图"),
           "UTF-8 filename was decoded using the system code page");
    const auto staging = sessionFolder / "second";
    createMap(staging, 18, 19);
    // LevelDB creates the fixture on an ASCII path. Copy the closed database
    // into a Unicode folder without requiring an exclusive directory rename.
    fs::copy(staging, second.path, fs::copy_options::recursive);
    app.load(second);
    waitForRead(app);
    ensure(app.cam.position == Point(18, 128, 19), "Second world inherited previous eye");
    History stored(sessionFolder / "recent-maps.json");
    ensure(stored.find(second) != nullptr, "Non-ASCII world path not preserved");
    app.action("recent:1");
    waitForRead(app);
    ensure(app.cam.position == savedPose.position && app.history.entries().size() == 2, "Switch lost pose");
    app.cam.turn(8, 4);
    savedPose = app.cam;
    app.action("close");
    return app.run();
}

int reopen(App& app) {
    app.history = History(sessionFolder / "recent-maps.json");
    app.draw();
    ensure(app.history.entries().size() == 2, "Missing recent maps");
    auto row = std::find_if(app.hits.begin(), app.hits.end(), [](const auto& hit) {
        return hit.second == "recent:0";
    });
    ensure(row != app.hits.end(), "Missing home screen row");
    app.action(app.hit(row->first.x + 5, row->first.y + 5));
    waitForRead(app);
    ensure(app.cam.orbitDistance == savedPose.orbitDistance &&
               app.cam.overviewDistance == savedPose.overviewDistance,
           "Restart lost orbit context");
    ensure(app.ready && app.cam.eye() == savedPose.position && app.cam.yaw == savedPose.yaw &&
               app.cam.pitch == savedPose.pitch && app.cam.mode == savedPose.mode,
           "Restart lost eye, heading or view");
    return 0;
}
} // namespace

int main(int argc, char** argv) try {
    if (argc == 2 && std::string_view(argv[1]) == "--pack") {
        return checkGameData();
    }
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) {
        return 2;
    }
    mp::Options options;
    options.width = 800;
    options.height = 600;
    const std::string_view mode = argc == 2 ? argv[1] : "";
    if (mode == "--page-cache") {
        const int result = mp::withWindow(options, true, checkPageCache);
        SDL_Quit();
        return result;
    }
    if (mode == "--ice" || mode == "--classic-sampling") {
        const int result = mp::withWindow(options, true, mode == "--ice" ? checkIce : checkClassicSampling);
        SDL_Quit();
        return result;
    }
    mp::Temporary session;
    sessionFolder = session.root;
    int rc = mp::withWindow(options, true, exercise);
    if (!rc) {
        rc = mp::withWindow(options, true, reopen);
    }
    if (!rc) {
        rc = mp::withWindow(options, true, checkSignRefresh);
    }
    if (!rc) {
        rc = mp::withWindow(options, true, checkIce);
    }
    SDL_Quit();
    return rc;
} catch (const std::exception& error) {

    std::cerr << error.what() << std::endl;
    SDL_Quit();
    return 1;
}
