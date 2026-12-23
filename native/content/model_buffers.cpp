#include "content/model_buffers.hpp"

#include <meshoptimizer.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

namespace lcd::glb {

namespace {

/// Of one model, unpacked. Ours are under 100 MB; a small file can claim to hold far more.
constexpr std::size_t kMostUnpacked = std::size_t{1} << 30U;

// glTF's names for number types
constexpr std::size_t kByte = 5120;
constexpr std::size_t kUnsignedByte = 5121;
constexpr std::size_t kShort = 5122;
constexpr std::size_t kUnsignedShort = 5123;
constexpr std::size_t kUnsignedInt = 5125;
constexpr std::size_t kFloat = 5126;

std::size_t sizeOf(std::size_t type) {
    switch (type) {
    case kByte:
    case kUnsignedByte:
        return 1;
    case kShort:
    case kUnsignedShort:
        return 2;
    case kUnsignedInt:
    case kFloat:
        return 4;
    default:
        fail("unknown number type " + std::to_string(type));
    }
}

template <typename T> T readAs(const std::byte* at) {
    T value;
    std::memcpy(&value, at, sizeof value);
    return value;
}

/// @param whole the type's largest value, where integers stand for fractions
template <typename T> float fraction(const std::byte* at, bool normalized, double whole) {
    const double value = readAs<T>(at);
    // The lowest of the signed ones would be a little under -1
    return static_cast<float>(normalized ? std::max(value / whole, -1.0) : value);
}

float readFloat(const std::byte* at, std::size_t type, bool normalized) {
    switch (type) {
    case kByte:
        return fraction<std::int8_t>(at, normalized, 127.0);
    case kUnsignedByte:
        return fraction<std::uint8_t>(at, normalized, 255.0);
    case kShort:
        return fraction<std::int16_t>(at, normalized, 32767.0);
    case kUnsignedShort:
        return fraction<std::uint16_t>(at, normalized, 65535.0);
    case kFloat:
        return readAs<float>(at);
    default:
        fail("these numbers can't be 32-bit integers");
    }
}

} // namespace

std::optional<std::size_t> number(const Json& object, const char* key) {
    const auto found = object.find(key);
    if (found == object.end())
        return std::nullopt;
    if (!found->is_number_unsigned())
        fail(std::string(key) + " isn't a whole number");
    return found->get<std::size_t>();
}

std::size_t need(const Json& object, const char* key) {
    if (const auto value = number(object, key))
        return *value;
    fail(std::string(key) + " is missing");
}

std::optional<std::size_t> place(const Json& object, const char* key, std::size_t count) {
    const auto value = number(object, key);
    if (value && *value >= count)
        fail(std::string(key) + " points past the end of its list");
    return value;
}

const Json& list(const Json& object, const char* key) {
    static const Json none = Json::array();
    const auto found = object.find(key);
    if (found == object.end())
        return none;
    if (!found->is_array())
        fail(std::string(key) + " isn't a list");
    return *found;
}

const Json& child(const Json& object, const char* key) {
    static const Json none = Json::object();
    const auto found = object.find(key);
    if (found == object.end())
        return none;
    if (!found->is_object())
        fail(std::string(key) + " isn't an object");
    return *found;
}

Buffers::Buffers(const Json& document, std::span<const std::byte> binary)
    : document_(document), binary_(binary), unpacked_(list(document, "bufferViews").size()) {}

std::span<const std::byte> Buffers::slice(const Json& where, std::size_t length) const {
    if (need(where, "buffer") != 0 || list(document_, "buffers").empty() ||
        list(document_, "buffers")[0].contains("uri"))
        fail("its data is in another file");
    const std::size_t offset = number(where, "byteOffset").value_or(0);
    if (offset > binary_.size() || length > binary_.size() - offset)
        fail("data past the end of the file");
    return binary_.subspan(offset, length);
}

std::span<const std::byte> Buffers::view(std::size_t index) {
    const Json& view = list(document_, "bufferViews").at(index);
    const std::size_t length = need(view, "byteLength");
    const Json& compression = child(child(view, "extensions"), "EXT_meshopt_compression");
    if (compression.empty())
        return slice(view, length);
    auto& unpacked = unpacked_[index];
    if (!unpacked)
        unpacked = unpack(compression);
    if (unpacked->size() != length)
        fail("compressed data of the wrong length");
    return *unpacked;
}

std::vector<std::byte> Buffers::unpack(const Json& compression) {
    const std::span<const std::byte> packed = slice(compression, need(compression, "byteLength"));
    const auto* from = reinterpret_cast<const unsigned char*>(packed.data());
    const std::size_t count = need(compression, "count");
    const std::size_t stride = need(compression, "byteStride");
    const std::string mode = compression.value("mode", "");
    const std::string filter = compression.value("filter", "NONE");
    // What the functions below take for granted
    const bool vertices = mode == "ATTRIBUTES";
    if (vertices ? stride == 0 || stride > 256 || stride % 4 != 0 : stride != 2 && stride != 4)
        fail("compressed data of an unknown shape");
    if (count > (kMostUnpacked - unpackedBytes_) / stride)
        fail("it unpacks to too much data");
    unpackedBytes_ += count * stride;

    std::vector<std::byte> to(count * stride);
    int problem = 0;
    if (vertices)
        problem = meshopt_decodeVertexBuffer(to.data(), count, stride, from, packed.size());
    else if (mode == "TRIANGLES" && count % 3 == 0)
        problem = meshopt_decodeIndexBuffer(to.data(), count, stride, from, packed.size());
    else if (mode == "INDICES")
        problem = meshopt_decodeIndexSequence(to.data(), count, stride, from, packed.size());
    else
        fail("unknown compression \"" + mode + "\"");
    if (problem != 0)
        fail("damaged compressed data");

    if (filter == "OCTAHEDRAL" && vertices && (stride == 4 || stride == 8))
        meshopt_decodeFilterOct(to.data(), count, stride);
    else if (filter == "QUATERNION" && vertices && stride == 8)
        meshopt_decodeFilterQuat(to.data(), count, stride);
    else if (filter == "EXPONENTIAL" && vertices)
        meshopt_decodeFilterExp(to.data(), count, stride);
    else if (filter != "NONE")
        fail("unknown compression filter \"" + filter + "\"");
    return to;
}

Buffers::Elements Buffers::elements(std::size_t accessor, std::size_t components) {
    const Json& a = list(document_, "accessors").at(accessor);
    if (a.contains("sparse"))
        fail("sparse numbers are not supported");
    const std::string shape = a.value("type", "");
    const std::size_t has = shape == "SCALAR" ? 1
                            : shape == "VEC2" ? 2
                            : shape == "VEC3" ? 3
                            : shape == "VEC4" ? 4
                            : shape == "MAT4" ? 16
                                              : 0;
    if (has != components)
        fail("numbers of an unexpected shape");
    const std::size_t type = need(a, "componentType");
    const std::size_t size = sizeOf(type) * components;
    const std::size_t count = need(a, "count");
    const auto viewIndex = place(a, "bufferView", unpacked_.size());
    if (!viewIndex)
        fail("numbers without data");
    const std::size_t stride =
        number(list(document_, "bufferViews")[*viewIndex], "byteStride").value_or(size);
    const std::span<const std::byte> all = view(*viewIndex);
    const std::size_t offset = number(a, "byteOffset").value_or(0);
    if (count == 0 || stride < size || offset > all.size() || size > all.size() - offset ||
        count - 1 > (all.size() - offset - size) / stride)
        fail("numbers past the end of their data");
    return {all.subspan(offset), count, stride, type, a.value("normalized", false)};
}

std::vector<float> Buffers::floats(std::size_t accessor, std::size_t components) {
    const Elements e = elements(accessor, components);
    const std::size_t size = sizeOf(e.type);
    std::vector<float> out;
    out.reserve(e.count * components);
    for (std::size_t i = 0; i < e.count; i++)
        for (std::size_t c = 0; c < components; c++) {
            const float value = readFloat(e.bytes.data() + i * e.stride + c * size, e.type, e.normalized);
            if (!std::isfinite(value))
                fail("a position or the like is not a number");
            out.push_back(value);
        }
    return out;
}

std::vector<std::uint32_t> Buffers::indices(std::size_t accessor) {
    const Elements e = elements(accessor, 1);
    std::vector<std::uint32_t> out(e.count);
    for (std::size_t i = 0; i < e.count; i++) {
        const std::byte* at = e.bytes.data() + i * e.stride;
        switch (e.type) {
        case kUnsignedByte:
            out[i] = readAs<std::uint8_t>(at);
            break;
        case kUnsignedShort:
            out[i] = readAs<std::uint16_t>(at);
            break;
        case kUnsignedInt:
            out[i] = readAs<std::uint32_t>(at);
            break;
        default:
            fail("triangles of an unknown number type");
        }
    }
    return out;
}

} // namespace lcd::glb
