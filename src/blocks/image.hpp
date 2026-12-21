#pragma once

#include "blocks/embedded_pack.hpp"
#include <compare>
#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace mp {
// A texture refers to either a canonical external file or an immutable entry in this executable.
struct TextureRef {
    std::filesystem::path file;
    const blocks::EmbeddedFile* embedded = nullptr;

    bool empty() const;
    std::filesystem::path path() const;
    auto operator<=>(const TextureRef&) const = default;
};

struct Image {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
};

Image decodeImage(const std::filesystem::path& file, std::string& error);
Image decodeImage(const TextureRef& texture, std::string& error);
} // namespace mp