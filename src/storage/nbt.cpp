#include "storage/nbt.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstring>
#include <stdexcept>
#include <utility>

namespace mp::nbt {
namespace {
class Decoder {
  public:
    explicit Decoder(std::span<const std::uint8_t> input)
        : input_(input) {
    }

    Tag root() {
        if (type() != Type::Compound) {
            fail("expected an uncompressed little-endian root compound");
        }
        string();
        return payload(Type::Compound, 0);
    }

    std::size_t position() const {
        return cursor_;
    }

  private:
    std::span<const std::uint8_t> input_;
    std::size_t cursor_ = 0, remainingTags_ = 1u << 20;

    [[noreturn]] void fail(std::string_view reason) const {
        throw std::runtime_error("Bedrock NBT at byte " + std::to_string(cursor_) + ": " +
                                 std::string(reason));
    }

    std::span<const std::uint8_t> take(std::size_t length) {
        if (length > input_.size() - cursor_) {
            fail("truncated payload");
        }
        auto result = input_.subspan(cursor_, length);
        cursor_ += length;
        return result;
    }

    template <class T> T scalar() {
        auto bytes = take(sizeof(T));
        T result;
        std::memcpy(&result, bytes.data(), sizeof(T));
        static_assert(std::endian::native == std::endian::little,
                      "Bedrock native decoder needs a little-endian host");
        return result;
    }

    Type type() {
        auto id = scalar<std::uint8_t>();
        if (id > static_cast<unsigned>(Type::LongArray)) {
            fail("unknown tag type");
        }
        return static_cast<Type>(id);
    }

    std::size_t count() {
        auto n = scalar<std::int32_t>();
        if (n < 0) {
            fail("negative list or array length");
        }
        return static_cast<std::size_t>(n);
    }

    std::string string() {
        auto data = take(scalar<std::uint16_t>());
        return {reinterpret_cast<const char*>(data.data()), data.size()};
    }

    template <class T> std::vector<T> array(std::size_t n) {
        if (n > (input_.size() - cursor_) / sizeof(T)) {
            fail("truncated array");
        }
        auto bytes = take(n * sizeof(T));
        std::vector<T> out(n);
        if (n) {
            std::memcpy(out.data(), bytes.data(), bytes.size());
        }
        return out;
    }

    Tag payload(Type id, unsigned depth) {
        if (depth > 64 || remainingTags_ == 0) {
            fail("compound/list complexity limit exceeded");
        }
        --remainingTags_;
        Tag t;
        t.type = id;
        switch (id) {
        case Type::Byte:
            t.value = static_cast<std::int64_t>(scalar<std::int8_t>());
            break;
        case Type::Short:
            t.value = static_cast<std::int64_t>(scalar<std::int16_t>());
            break;
        case Type::Int:
            t.value = static_cast<std::int64_t>(scalar<std::int32_t>());
            break;
        case Type::Long:
            t.value = scalar<std::int64_t>();
            break;
        case Type::Float:
            t.value = static_cast<double>(scalar<float>());
            break;
        case Type::Double:
            t.value = scalar<double>();
            break;
        case Type::String:
            t.value = string();
            break;
        case Type::ByteArray:
            t.value = array<std::int8_t>(count());
            break;
        case Type::IntArray:
            t.value = array<std::int32_t>(count());
            break;
        case Type::LongArray:
            t.value = array<std::int64_t>(count());
            break;
        case Type::List: {
            t.element = type();
            auto n = count();
            if (t.element == Type::Int) {
                t.value = array<std::int32_t>(n);
                break;
            }
            if ((t.element == Type::End && n) || n > remainingTags_ || n > input_.size() - cursor_) {
                fail("invalid or excessive list length");
            }
            auto& list = t.value.emplace<Tag::List>();
            // The count can be dishonest at several nested levels; grow beyond this prefix
            // only after actual child payloads have passed the shared tag budget.
            list.reserve(std::min<std::size_t>(n, 1024));
            for (std::size_t i = 0; i < n; ++i) {
                list.push_back(payload(t.element, depth + 1));
            }
            break;
        }
        case Type::Compound: {
            auto& fields = t.value.emplace<Tag::Compound>();
            for (auto child = type(); child != Type::End; child = type()) {
                auto name = string();
                auto [it, inserted] = fields.try_emplace(std::move(name));
                if (!inserted) {
                    fail("duplicate compound key");
                }
                it->second = payload(child, depth + 1);
            }
            break;
        }
        case Type::End:
            fail("unexpected end tag");
        }
        return t;
    }
};

void consume(std::size_t& remaining, std::size_t count) {
    if (count > remaining) {
        throw std::runtime_error("NBT metadata exceeds the decoded value budget");
    }
    remaining -= count;
}
} // namespace

Tag readLittleEndian(std::span<const std::uint8_t> bytes, std::size_t& consumed) {
    Decoder decoder(bytes);
    auto tag = decoder.root();
    consumed = decoder.position();
    return tag;
}

const Tag::Compound& Tag::fields() const {
    if (type != Type::Compound) {
        throw std::runtime_error("Expected NBT compound");
    }
    return std::get<Compound>(value);
}

const Tag& Tag::require(std::string_view key) const {
    const auto& object = fields();
    auto it = object.find(key);
    if (it == object.end()) {
        throw std::runtime_error("Missing NBT field: " + std::string(key));
    }
    return it->second;
}

std::int64_t Tag::integer(Type expected) const {
    if (type != expected) {
        throw std::runtime_error("Unexpected NBT integer type");
    }
    return std::get<std::int64_t>(value);
}

const std::string& Tag::text() const {
    if (type != Type::String) {
        throw std::runtime_error("Expected NBT string");
    }
    return std::get<std::string>(value);
}

nlohmann::json Tag::plain(std::size_t& remaining) const {
    consume(remaining, 1);
    return std::visit(
        [&](const auto& v) -> nlohmann::json {
            using T = std::decay_t<decltype(v)>;
            if constexpr (std::is_same_v<T, Compound>) {
                auto result = nlohmann::json::object();
                for (const auto& [key, child] : v) {
                    result[key] = child.plain(remaining);
                }
                return result;
            } else if constexpr (std::is_same_v<T, List>) {
                auto result = nlohmann::json::array();
                for (const auto& child : v) {
                    result.push_back(child.plain(remaining));
                }
                return result;
            } else if constexpr (std::is_same_v<T, double>) {
                if (!std::isfinite(v)) {
                    return std::isnan(v) ? "NaN" : (v < 0 ? "-Infinity" : "Infinity");
                }
                return v;
            } else {
                if constexpr (!std::is_arithmetic_v<T> && !std::is_same_v<T, std::string>) {
                    consume(remaining, v.size());
                }
                return v;
            }
        },
        value);
}
} // namespace mp::nbt
