#include "render/face_codec.hpp"
#include <bit>

namespace mp {
namespace {
constexpr size_t groupSize = 128;
constexpr uint32_t subchunkMask = 0x00f0f0f0;

uint32_t cellIndex(uint32_t xyz, bool local) {
    if (local) {
        return (xyz & 15) | ((xyz >> 4) & 0xf0) | ((xyz >> 8) & 0xf00);
    }
    // A page spans 64 x 256 x 64 blocks.
    return (xyz & 63) | ((xyz >> 2) & 0xfffc0);
}
} // namespace

std::vector<uint32_t> packFaces(std::span<const Instance> faces) {
    if (faces.size() < 128) {
        return {};
    }
    // One dictionary entry preserves the model, both repeat extents and all four
    // fluid heights. Keep the original instance order, including adjacent ties.
    const size_t groups = (faces.size() + groupSize - 1) / groupSize;
    std::vector<uint32_t> words(1 + groups * 2);
    words[0] = uint32_t(words.size());
    std::unordered_map<uint64_t, uint32_t> palette;
    std::vector<uint16_t> indices;
    indices.reserve(faces.size());
    for (auto face : faces) {
        if (face.face >= (1u << 24) || (face.xyz & 0x00c000c0u)) {
            return {};
        }
        const uint32_t shape = face.face | (face.xyz & 0xff000000u);
        const uint64_t key = (uint64_t(face.water) << 32) | shape;
        auto [entry, added] = palette.try_emplace(key, uint32_t(palette.size()));
        if (added) {
            if (palette.size() > 4096) {
                return {};
            }
            words.push_back(shape);
            words.push_back(face.water);
        }
        indices.push_back(uint16_t(entry->second));
    }
    const unsigned indexBits = std::bit_width(uint32_t(palette.size() - 1));
    words.reserve(words.size() + faces.size());
    for (size_t group = 0; group < groups; ++group) {
        const auto start = group * groupSize;
        const auto batch = faces.subspan(start, std::min(groupSize, faces.size() - start));
        const auto origin = batch.front().xyz & subchunkMask;
        const bool local = std::all_of(batch.begin(), batch.end(), [origin](Instance f) {
            return (f.xyz & subchunkMask) == origin;
        });
        const unsigned cellBits = local ? 12 : 20;
        const unsigned width = cellBits + indexBits;
        words[1 + group * 2] = (width << 24) | (local ? origin : 0x80000000u);
        words[2 + group * 2] = uint32_t(words.size());
        uint64_t stream = 0;
        unsigned used = 0;
        for (size_t i = 0; i < batch.size(); ++i) {
            const uint32_t value =
                cellIndex(batch[i].xyz, local) | (uint32_t(indices[start + i]) << cellBits);
            stream |= uint64_t(value) << used;
            used += width;
            if (used >= 32) {
                words.push_back(uint32_t(stream));
                stream >>= 32;
                used -= 32;
            }
        }
        if (used) {
            words.push_back(uint32_t(stream));
        }
    }
    if (words.size() * sizeof(uint32_t) >= faces.size_bytes()) {
        return {};
    }
    return words;
}
} // namespace mp
