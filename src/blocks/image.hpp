#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace mp {
struct Image {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> rgba;
};

Image decodeImage(const std::filesystem::path& file, std::string& error);
} // namespace mp