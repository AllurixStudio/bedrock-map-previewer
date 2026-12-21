#include "blocks/embedded_pack.hpp"
#include <algorithm>
#include <iterator>

namespace mp::blocks {
namespace {
#include "vanilla.inc"
} // namespace

const EmbeddedFile* embeddedFile(std::string_view name) {
    const auto* it = std::lower_bound(std::begin(entries), std::end(entries), name,
                                      [](const EmbeddedFile& file, std::string_view key) {
                                          return file.name < key;
                                      });
    return it != std::end(entries) && it->name == name ? it : nullptr;
}
} // namespace mp::blocks
