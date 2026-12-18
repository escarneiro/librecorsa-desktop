#include "render/vulkan.hpp"

#include <stdexcept>
#include <string>

namespace lcd {

namespace {

/// The errors a player's computer may really give; others go by their number
std::string nameOf(VkResult result) {
    switch (result) {
    case VK_ERROR_OUT_OF_HOST_MEMORY:
        return "out of memory";
    case VK_ERROR_OUT_OF_DEVICE_MEMORY:
        return "out of graphics memory";
    case VK_ERROR_INITIALIZATION_FAILED:
        return "initialisation failed";
    case VK_ERROR_DEVICE_LOST:
        return "the graphics card stopped responding";
    case VK_ERROR_SURFACE_LOST_KHR:
        return "the window's surface was lost";
    case VK_ERROR_NATIVE_WINDOW_IN_USE_KHR:
        return "the window is in use by something else";
    default:
        return "error " + std::to_string(result);
    }
}

} // namespace

void check(VkResult result, const char* call) {
    if (result < 0)
        throw std::runtime_error(std::string(call) + ": " + nameOf(result));
}

} // namespace lcd
