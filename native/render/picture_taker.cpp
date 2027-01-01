#include "render/picture_taker.hpp"

#include "core/clip_plan.hpp"
#include "render/barrier.hpp"
#include "render/tone_map.hpp"

#include <utility>

namespace lcd {

namespace {

constexpr ImageUse kCopiedFrom{VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                               VK_ACCESS_2_TRANSFER_READ_BIT};
constexpr ImageUse kCopiedTo{VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT,
                             VK_ACCESS_2_TRANSFER_WRITE_BIT};
/// The last frame's copy from it
constexpr ImageUse kBefore{VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_NONE};
constexpr VkImageSubresourceLayers kPicture{VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1};

clip::Size sizeIn(VkExtent2D extent) {
    return {static_cast<int>(extent.width), static_cast<int>(extent.height)};
}

} // namespace

PictureTaker::PictureTaker(const Device& device, std::size_t frames)
    : device_(device),
      // (a view needs an image that can be looked at)
      image_(device, kGradedFormat,
             VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
             VK_IMAGE_ASPECT_COLOR_BIT),
      taken_(frames) {}

void PictureTaker::resize(VkExtent2D size) {
    image_.resize(size);
    for (Taken& taken : taken_) {
        taken.pixels = std::make_unique<Buffer>(device_, VkDeviceSize{size.width} * size.height * 4,
                                                VK_BUFFER_USAGE_TRANSFER_DST_BIT, Buffer::Memory::Read);
        taken.waits = false;
    }
}

void PictureTaker::take(VkCommandBuffer commands, std::size_t frame, const Attachment& graded) {
    transition(commands, graded.image(), VK_IMAGE_ASPECT_COLOR_BIT, kShaderRead, kCopiedFrom);
    transition(commands, image_.image(), VK_IMAGE_ASPECT_COLOR_BIT, kBefore, kCopiedTo);
    const VkExtent2D size = image_.extent();
    const clip::Part part = clip::partOf(sizeIn(graded.extent()), sizeIn(size));
    VkImageBlit2 blit{};
    blit.sType = VK_STRUCTURE_TYPE_IMAGE_BLIT_2;
    blit.srcSubresource = kPicture;
    blit.srcOffsets[0] = {part.left, part.top, 0};
    blit.srcOffsets[1] = {part.left + part.width, part.top + part.height, 1};
    blit.dstSubresource = kPicture;
    blit.dstOffsets[1] = {static_cast<std::int32_t>(size.width), static_cast<std::int32_t>(size.height), 1};
    VkBlitImageInfo2 info{};
    info.sType = VK_STRUCTURE_TYPE_BLIT_IMAGE_INFO_2;
    info.srcImage = graded.image();
    info.srcImageLayout = kCopiedFrom.layout;
    info.dstImage = image_.image();
    info.dstImageLayout = kCopiedTo.layout;
    info.regionCount = 1;
    info.pRegions = &blit;
    info.filter = VK_FILTER_LINEAR;
    vkCmdBlitImage2(commands, &info);
    transition(commands, graded.image(), VK_IMAGE_ASPECT_COLOR_BIT, kCopiedFrom, kShaderRead);
    transition(commands, image_.image(), VK_IMAGE_ASPECT_COLOR_BIT, kCopiedTo, kCopiedFrom);

    Taken& taken = taken_[frame];
    VkBufferImageCopy copy{};
    copy.imageSubresource = kPicture;
    copy.imageExtent = {size.width, size.height, 1};
    vkCmdCopyImageToBuffer(commands, image_.image(), kCopiedFrom.layout, taken.pixels->handle(), 1, &copy);
    VkMemoryBarrier2 read{};
    read.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2;
    read.srcStageMask = VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT;
    read.srcAccessMask = VK_ACCESS_2_TRANSFER_WRITE_BIT;
    read.dstStageMask = VK_PIPELINE_STAGE_2_HOST_BIT;
    read.dstAccessMask = VK_ACCESS_2_HOST_READ_BIT;
    VkDependencyInfo dependency{};
    dependency.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO;
    dependency.memoryBarrierCount = 1;
    dependency.pMemoryBarriers = &read;
    vkCmdPipelineBarrier2(commands, &dependency);
    taken.waits = true;
}

void PictureTaker::give(std::size_t frame, const Give& to) {
    Taken& taken = taken_[frame];
    if (!std::exchange(taken.waits, false) || !to)
        return;
    to(taken.pixels->read());
}

} // namespace lcd
