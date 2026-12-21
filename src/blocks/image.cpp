#include "blocks/image.hpp"
#include <fstream>
#define STB_IMAGE_IMPLEMENTATION
#define STBI_MAX_DIMENSIONS 16384
#define STBI_ONLY_PNG
#define STBI_ONLY_TGA
#define STBI_ONLY_JPEG
#define STBI_ONLY_BMP
#include <stb_image.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

namespace mp {
namespace {
Image decodePixels(std::span<const unsigned char> data, std::string& error) {
    error.clear();
    if (data.empty() || data.size() > 67108864) {
        error = "Texture data size invalid";
        return {};
    }
    Image im;
    int ch;
    if (!stbi_info_from_memory(data.data(), int(data.size()), &im.width, &im.height, &ch) ||
        int64_t(im.width) * im.height > 16777216) {
        error = "Texture dimensions invalid";
        return {};
    }
    auto* x = stbi_load_from_memory(data.data(), int(data.size()), &im.width, &im.height, &ch, 4);
    if (!x) {
        error = "Texture codec unsupported";
        return {};
    }
    im.rgba.assign(x, x + im.width * im.height * 4);
    stbi_image_free(x);
    return im;
}
} // namespace

bool TextureRef::empty() const {
    return !embedded && file.empty();
}

std::filesystem::path TextureRef::path() const {
    return embedded ? std::filesystem::path(embedded->name) : file;
}

Image decodeImage(const std::filesystem::path& file, std::string& error) {
    std::ifstream input(file, std::ios::binary | std::ios::ate);
    if (!input || input.tellg() < 1 || input.tellg() > 67108864) {
        error = "Texture cannot be opened";
        return {};
    }
    std::vector<unsigned char> bytes(static_cast<size_t>(input.tellg()));
    input.seekg(0);
    if (!input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()))) {
        error = "Incomplete texture file";
        return {};
    }
    return decodePixels(bytes, error);
}

Image decodeImage(const TextureRef& texture, std::string& error) {
    if (texture.embedded) {
        return decodePixels(texture.embedded->bytes, error);
    }
    return decodeImage(texture.file, error);
}
} // namespace mp
