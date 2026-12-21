#pragma once
#include "blocks/block_assets.hpp"
#include <algorithm>
#include <cmath>
#include <functional>

namespace mp::blocks::detail {
using Json = nlohmann::json;
using V3 = std::array<float, 3>;
using V2 = std::array<float, 2>;
inline constexpr std::array<const char*, 6> faceNames{"west", "east", "down", "up", "north", "south"};

struct Transform {
    V3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1}, t{};
    V3 dir(const V3& v) const;
    V3 point(const V3& v) const;
    Transform compose(const Transform& other) const;
};

Transform transform(V3 pivot, V3 rotation, V3 translation = {}, V3 scale = {1, 1, 1});
V3 vec3(const Json& value);
int boundary(const std::array<BlockVertex, 3>& v);
void applyTransform(BlockModel& model, const Transform& m);
// Record a preview gap with its stable diagnostic code
void note(BlockModel& model, std::string text, std::string code = "BLOCK_RESOURCE_ERROR");
// Label a shape as an approximation of the game's hard-coded renderer
void approximate(BlockModel& model, std::string text);
using Faces = std::array<BlockSurface, 6>;
// Looks up an extra surface by terrain texture key or pack-relative texture path
using ExtraSurface = std::function<BlockSurface(const std::string&)>;
void box(BlockModel& model, V3 lo, V3 hi, const Faces& faces);
void boxFace(BlockModel& model, V3 lo, V3 hi, int face, const BlockSurface& surface);
void mappedFace(BlockModel& model, V3 lo, V3 hi, int face, const BlockSurface& surface, V2 uv, V2 extent);
bool decorativeShape(BlockModel& model, const std::string& name, const Json& states, const Faces& faces);
std::string legacyDecorName(const std::string& name, const Json& states);
using SurfaceLookup = std::function<BlockSurface(int, std::string, int)>;
void geometry(BlockModel& model,
              const Json& geometry,
              bool netease,
              const SurfaceLookup& surface,
              const std::function<bool(const Json&)>& visible,
              const Json& bonesVisible);
void vanillaShape(BlockModel& model,
                  const std::string& name,
                  const Json& states,
                  const Faces& faces,
                  std::uint8_t neighbours,
                  StairCorner corner = StairCorner::Straight,
                  const ExtraSurface& extra = {},
                  const Json& entity = nullptr);
// Doors, beds, torches, signs and other hard-coded household blocks; false when name is not one of them
bool furnitureShape(BlockModel& model,
                    const std::string& name,
                    const Json& states,
                    const Faces& faces,
                    const ExtraSurface& extra,
                    const Json& entity);
using TextureFile = std::function<std::filesystem::path(const std::string&)>;
void signShape(BlockModel& model,
               const std::string& name,
               const Json& states,
               const Json& entity,
               const Faces& faces,
               const TextureFile& file);
bool entityShape(BlockModel& model,
                 const std::string& name,
                 const Json& states,
                 const Json& entity,
                 const TextureFile& file,
                 const BlockAssets& assets);
// Read a state as an integer, accepting booleans and an optional minecraft: prefix
int stateNumber(const Json& states, const std::string& key, int fallback = 0);
// Read a string state, accepting an optional minecraft: prefix
std::string stateText(const Json& states, const std::string& key, std::string fallback = {});
// Rotate a model about the block centre so that the side `from` ends up at side `to` (north, west, south or
// east)
void turn(BlockModel& model, const std::string& from, const std::string& to);
std::string legacyName(std::string name, const Json& states);
std::string defaultMethod(const std::string& name);
bool matches(const Json& expression, const Json& states, std::uint8_t connected = 0);
} // namespace mp::blocks::detail
