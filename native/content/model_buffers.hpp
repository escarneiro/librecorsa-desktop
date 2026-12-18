#pragma once

// The part of reading a GLB that deals with its raw numbers. Only for model.cpp.

#include <nlohmann/json.hpp>

#include <cstddef>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace lcd::glb {

using Json = nlohmann::json;

[[noreturn]] inline void fail(const std::string& why) {
    throw std::runtime_error("Can't read the model: " + why);
}

/// A whole number that isn't negative
std::optional<std::size_t> number(const Json& object, const char* key);
/// The same, which has to be there
std::size_t need(const Json& object, const char* key);
/// A place in a list of `count`
std::optional<std::size_t> place(const Json& object, const char* key, std::size_t count);
/// The list of that name, or an empty one
const Json& list(const Json& object, const char* key);
/// The object of that name, or an empty one
const Json& child(const Json& object, const char* key);

/// Gives out the file's numbers, unpacked where they are compressed
class Buffers {
public:
    /// Both have to outlive this
    Buffers(const Json& document, std::span<const std::byte> binary);

    /// The bytes of a bufferView
    std::span<const std::byte> view(std::size_t index);
    /// An accessor's numbers, `components` for each element, with normalized integers as fractions
    std::vector<float> floats(std::size_t accessor, std::size_t components);
    /// An accessor of single whole numbers
    std::vector<std::uint32_t> indices(std::size_t accessor);

private:
    struct Elements {
        std::span<const std::byte> bytes;
        std::size_t count;
        std::size_t stride;
        std::size_t type;
        bool normalized;
    };
    Elements elements(std::size_t accessor, std::size_t components);
    std::vector<std::byte> unpack(const Json& compression);
    std::span<const std::byte> slice(const Json& where, std::size_t length) const;

    const Json& document_;
    std::span<const std::byte> binary_;
    std::vector<std::optional<std::vector<std::byte>>> unpacked_;
    std::size_t unpackedBytes_ = 0;
};

} // namespace lcd::glb
