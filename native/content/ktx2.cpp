#include "content/ktx2.hpp"

#include <basisu_transcoder.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>

namespace lcd {

namespace {

constexpr std::array<unsigned char, 12> kMagic{0xAB, 'K', 'T', 'X', ' ', '2', '0', 0xBB, '\r', '\n', 0x1A, '\n'};

[[noreturn]] void fail(const std::string& why) {
    throw std::runtime_error("Can't read the KTX2 picture: " + why);
}

/// Whether every copy's sides are whole blocks of 4 (or 1 or 2 pixels below the first): `bcFriendlySize`, WebGL's rule
bool fitsBlocks(std::uint32_t width, std::uint32_t height, std::uint32_t levels) {
    const auto fits = [](std::uint32_t side, std::uint32_t level) { return side % 4 == 0 || (level > 0 && side <= 2); };
    for (std::uint32_t level = 0; level < levels; level++)
        if (!fits(std::max(width >> level, 1U), level) || !fits(std::max(height >> level, 1U), level))
            return false;
    return true;
}

/// The transcoder adds these up without noticing when the sum wraps round, and would read outside the file
void checkRanges(std::span<const std::byte> file) {
    basist::ktx2_header header;
    if (file.size() < sizeof header)
        fail("damaged");
    std::memcpy(static_cast<void*>(&header), file.data(), sizeof header);
    const auto within = [&](std::uint64_t offset, std::uint64_t length) {
        if (offset > file.size() || length > file.size() - offset)
            fail("damaged");
    };
    within(header.m_dfd_byte_offset, header.m_dfd_byte_length);
    within(header.m_kvd_byte_offset, header.m_kvd_byte_length);
    within(header.m_sgd_byte_offset, header.m_sgd_byte_length);
    const std::uint32_t levels = header.m_level_count;
    within(sizeof header, std::uint64_t{levels} * sizeof(basist::ktx2_level_index));
    for (std::uint32_t i = 0; i < levels; i++) {
        basist::ktx2_level_index level;
        std::memcpy(static_cast<void*>(&level), file.data() + sizeof header + i * sizeof level, sizeof level);
        within(level.m_byte_offset, level.m_byte_length);
        // Unpacked it is UASTC's 16 bytes a block, so no more than this is asked for
        const auto blocks = [&](std::uint32_t side) { return (std::uint64_t{std::max(i < 32 ? side >> i : 0U, 1U)} + 3) / 4; };
        if (level.m_uncompressed_byte_length > blocks(header.m_pixel_width) * blocks(header.m_pixel_height) * 16)
            fail("damaged");
    }
}

basist::transcoder_texture_format target(Image::Packing packing) {
    switch (packing) {
    case Image::Packing::Bc1:
        return basist::transcoder_texture_format::cTFBC1_RGB;
    case Image::Packing::Bc3:
        return basist::transcoder_texture_format::cTFBC3_RGBA;
    case Image::Packing::Bc7:
        return basist::transcoder_texture_format::cTFBC7_RGBA;
    default:
        return basist::transcoder_texture_format::cTFRGBA32;
    }
}

} // namespace

bool isKtx2(std::span<const std::byte> file) {
    return file.size() >= kMagic.size() && std::memcmp(file.data(), kMagic.data(), kMagic.size()) == 0;
}

Image decodeKtx2(std::span<const std::byte> file) {
    if (file.size() > std::numeric_limits<std::uint32_t>::max())
        fail("too large");
    // Its tables, made once
    static const bool ready = (basist::basisu_transcoder_init(), true);
    static_cast<void>(ready);
    checkRanges(file);

    basist::ktx2_transcoder reader;
    if (!reader.init(file.data(), static_cast<std::uint32_t>(file.size())))
        fail("damaged, or not in Basis Universal's ETC1S or UASTC");
    if (!reader.is_etc1s() && !reader.is_uastc())
        fail("not in Basis Universal's ETC1S or UASTC");
    if (reader.get_faces() != 1 || reader.get_layers() > 1)
        fail("more than one picture");
    const std::uint32_t width = reader.get_width();
    const std::uint32_t height = reader.get_height();
    const std::uint32_t levels = reader.get_levels();
    if (width < 1 || height < 1 || width > kLargestSide || height > kLargestSide)
        fail(std::to_string(width) + " x " + std::to_string(height) + " pixels");
    if (levels > static_cast<std::uint32_t>(std::bit_width(std::max(width, height))))
        fail("too many smaller copies");
    if (!reader.start_transcoding())
        fail("damaged");

    Image image;
    image.width = static_cast<int>(width);
    image.height = static_cast<int>(height);
    if (fitsBlocks(width, height, levels))
        image.packing = reader.is_uastc()              ? Image::Packing::Bc7
                        : reader.get_has_alpha() != 0 ? Image::Packing::Bc3
                                                      : Image::Packing::Bc1;
    Ktx2Extras& own = image.ktx2.emplace();
    // From the description itself: a damaged file's byte may be none of the enum's values that the reader's
    // getter gives, and that would be undefined behaviour
    constexpr std::uint32_t kPrimariesByte = 13;
    own.srgb = reader.get_dfd().size() > kPrimariesByte &&
               reader.get_dfd()[kPrimariesByte] == basist::KTX2_DF_PRIMARIES_BT709 &&
               reader.get_dfd_transfer_func() == basist::KTX2_KHR_DF_TRANSFER_SRGB;
    own.smaller.resize(levels - 1);

    const bool plain = image.packing == Image::Packing::Rgba;
    const std::size_t unitBytes = plain ? 4 : image.packing == Image::Packing::Bc1 ? 8 : 16;
    for (std::uint32_t level = 0; level < levels; level++) {
        // Of pixels, or of blocks
        const auto units = [&](std::uint32_t side) {
            const std::uint32_t pixels = std::max(side >> level, 1U);
            return plain ? pixels : (pixels + 3) / 4;
        };
        const std::uint32_t count = units(width) * units(height);
        std::vector<std::uint8_t>& out = level == 0 ? image.pixels : own.smaller[level - 1];
        out.resize(count * unitBytes);
        if (!reader.transcode_image_level(level, 0, 0, out.data(), count, target(image.packing)))
            fail("damaged");
    }
    return image;
}

} // namespace lcd
