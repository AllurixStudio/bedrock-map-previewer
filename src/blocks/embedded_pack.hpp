#pragma once
#include <span>
#include <string_view>

namespace mp::blocks {
// Both the index and the encoded file contents live in the executable for its entire lifetime.
struct EmbeddedFile {
    std::string_view name;
    std::span<const unsigned char> bytes;
};

const EmbeddedFile* embeddedFile(std::string_view name);
} // namespace mp::blocks
