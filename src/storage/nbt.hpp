#pragma once

#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>
#include <nlohmann/json.hpp>

namespace mp::nbt {
enum class Type : std::uint8_t {
    End,
    Byte,
    Short,
    Int,
    Long,
    Float,
    Double,
    ByteArray,
    String,
    List,
    Compound,
    IntArray,
    LongArray
};

struct Tag {
    using List = std::vector<Tag>;
    using Compound = std::map<std::string, Tag, std::less<>>;
    Type type = Type::End, element = Type::End;
    // Lists of Int use one native contiguous vector, including v1 structure block indices.
    std::variant<std::int64_t,
                 double,
                 std::string,
                 std::vector<std::int8_t>,
                 std::vector<std::int32_t>,
                 std::vector<std::int64_t>,
                 List,
                 Compound>
        value;
    const Compound& fields() const;
    const Tag& require(std::string_view key) const;
    std::int64_t integer(Type expected) const;
    const std::string& text() const;
    nlohmann::json plain(std::size_t& remainingValues) const;
};

// Reads one named root compound. consumed allows parsing palettes concatenated inside a subchunk.
Tag readLittleEndian(std::span<const std::uint8_t> bytes, std::size_t& consumed);
} // namespace mp::nbt
