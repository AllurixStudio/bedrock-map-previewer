#pragma once

#include "blocks/image.hpp"
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>
#include <nlohmann/json.hpp>

namespace mp::blocks {
struct BlockVertex {
    float x, y, z, u, v;
};

struct BlockSurface {
    TextureRef texture;
    std::string renderMethod = "opaque";
    std::array<float, 4> tint{1, 1, 1, 1};
    bool firstFrame = false;
    bool tintMask = false;
    bool faceDimming = true;
    int glyph = -1; // 16 x 16 font page cell, or the full image when negative.
};

struct BlockTriangle {
    std::array<BlockVertex, 3> vertices;
    BlockSurface surface;
    // West, east, down, up, north, south. Interior and slanted triangles have no cull neighbour.
    int boundary = -1;
};

enum class StairCorner : std::uint8_t { Straight, OuterLeft, OuterRight, InnerLeft, InnerRight };

struct BlockModel {
    std::vector<BlockTriangle> triangles;
    bool occludes = false;
    bool invisible = false;
    // Preview gaps; codes[i] is the stable diagnostic code of diagnostics[i]
    std::vector<std::string> diagnostics;
    std::vector<std::string> codes;
    // Clearly labelled approximate shapes: reported as APPROXIMATE_SHAPE warnings without blocking strict
    // renders
    std::vector<std::string> approximations;
    std::string connectionGroup;
    // netease:connection block list; the mesh feeds matching neighbours back as query.is_connect bits
    std::vector<std::string> connectBlocks;
    std::string fluidGroup;
    float fluidHeight = 0;
    int stairDirection = -1;
    bool stairTop = false;
};

class BlockAssets {
  public:
    // Both stacks are ordered from lowest to highest priority.
    BlockAssets(const std::vector<std::filesystem::path>& resourcePacks,
                const std::vector<std::filesystem::path>& behaviorPacks = {});
    TextureRef textureFile(const std::string& reference) const;
    // connected: bit n answers query.is_connect(n) for netease:connection blocks, in the order down, up,
    // north, south, west, east
    BlockModel resolve(const std::string& identifier,
                       const nlohmann::json& states,
                       std::uint8_t neighbours = 0,
                       StairCorner corner = StairCorner::Straight,
                       std::uint8_t connected = 0,
                       const nlohmann::json& entity = nullptr) const;

  private:
    struct Data;
    std::shared_ptr<Data> data_;
};
} // namespace mp::blocks
