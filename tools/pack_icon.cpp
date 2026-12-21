#include <array>
#include <cstdint>
#include <fstream>
#include <string>
#include <vector>
#define NANOSVG_IMPLEMENTATION
#include <nanosvg.h>
#define NANOSVGRAST_IMPLEMENTATION
#include <nanosvgrast.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include <stb_image_write.h>

namespace {
using Bytes = std::vector<uint8_t>;

void append(void* output, void* src, int bytes) {
    auto& data = *static_cast<Bytes*>(output);
    const auto* input = static_cast<uint8_t*>(src);
    data.insert(data.end(), input, input + bytes);
}

void write16(std::ofstream& file, uint16_t value) {
    file.put(char(value));
    file.put(char(value >> 8));
}

void write32(std::ofstream& file, uint32_t value) {
    write16(file, uint16_t(value));
    write16(file, uint16_t(value >> 16));
}
} // namespace

int main(int argc, char** argv) {
    if (argc != 3) {
        return 1;
    }
    std::ifstream input(argv[1]);
    std::string svg(std::istreambuf_iterator<char>(input), {});
    auto* image = nsvgParse(svg.data(), "px", 96);
    if (!image || image->width <= 0) {
        return 2;
    }
    auto* raster = nsvgCreateRasterizer();
    if (!raster) {
        return 3;
    }
    std::ofstream file(argv[2], std::ios::binary);
    constexpr std::array sizes = {16, 24, 32, 48, 64, 128, 256};
    write16(file, 0);
    write16(file, 1);
    write16(file, sizes.size());
    uint32_t offset = 6 + 16 * sizes.size();
    Bytes content;
    for (int size : sizes) {
        Bytes data(size * size * 4);
        nsvgRasterize(raster, image, 0, 0, size / image->width, data.data(), size, size, size * 4);
        auto start = content.size();
        if (!stbi_write_png_to_func(append, &content, size, size, 4, data.data(), size * 4)) {
            return 4;
        }
        file.put(char(size));
        file.put(char(size));
        write16(file, 0);
        write16(file, 1);
        write16(file, 32);
        write32(file, uint32_t(content.size() - start));
        write32(file, offset + uint32_t(start));
    }
    nsvgDeleteRasterizer(raster);
    nsvgDelete(image);
    file.write(reinterpret_cast<const char*>(content.data()), content.size());
    return file.flush() ? 0 : 5;
}
