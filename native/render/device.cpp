#include "render/device.hpp"

#include <algorithm>
#include <array>
#include <cstdio>
#include <optional>
#include <stdexcept>
#include <string_view>

namespace lcd {

namespace {

/// Has to be enabled where the driver lists it (MoltenVK)
constexpr const char* kPortabilitySubset = "VK_KHR_portability_subset";
constexpr float kAnisotropy = 8.0F;

bool hasExtension(VkPhysicalDevice card, std::string_view name) {
    const auto extensions =
        listOf<VkExtensionProperties>([&](std::uint32_t* count, VkExtensionProperties* out) {
            check(vkEnumerateDeviceExtensionProperties(card, nullptr, count, out),
                  "vkEnumerateDeviceExtensionProperties");
        });
    return std::ranges::any_of(extensions, [&](const auto& e) { return name == e.extensionName; });
}

/// A queue family that can draw, compute and present to the surface
std::optional<std::uint32_t> queueFamilyFor(VkPhysicalDevice card, VkSurfaceKHR surface) {
    const auto families =
        listOf<VkQueueFamilyProperties>([&](std::uint32_t* count, VkQueueFamilyProperties* out) {
            vkGetPhysicalDeviceQueueFamilyProperties(card, count, out);
        });
    constexpr VkQueueFlags wanted = VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT;
    for (std::uint32_t i = 0; i < families.size(); i++) {
        VkBool32 presents = VK_FALSE;
        check(vkGetPhysicalDeviceSurfaceSupportKHR(card, i, surface, &presents),
              "vkGetPhysicalDeviceSurfaceSupportKHR");
        if ((families[i].queueFlags & wanted) == wanted && presents == VK_TRUE)
            return i;
    }
    return std::nullopt;
}

bool hasFeatures(VkPhysicalDevice card) {
    VkPhysicalDeviceVulkan13Features v13{};
    v13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    VkPhysicalDeviceFeatures2 features{};
    features.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2;
    features.pNext = &v13;
    vkGetPhysicalDeviceFeatures2(card, &features);
    return v13.dynamicRendering == VK_TRUE && v13.synchronization2 == VK_TRUE &&
           v13.shaderDemoteToHelperInvocation == VK_TRUE;
}

int preference(VkPhysicalDeviceType type) {
    switch (type) {
    case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU:
        return 3;
    case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU:
        return 2;
    case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU:
        return 1;
    default:
        return 0;
    }
}

} // namespace

Device::Device(VkInstance instance, VkSurfaceKHR surface) {
    const auto cards = listOf<VkPhysicalDevice>([&](std::uint32_t* count, VkPhysicalDevice* out) {
        check(vkEnumeratePhysicalDevices(instance, count, out), "vkEnumeratePhysicalDevices");
    });
    int best = -1;
    for (VkPhysicalDevice card : cards) {
        VkPhysicalDeviceProperties properties{};
        vkGetPhysicalDeviceProperties(card, &properties);
        if (preference(properties.deviceType) <= best || properties.apiVersion < kVulkanVersion ||
            !hasExtension(card, VK_KHR_SWAPCHAIN_EXTENSION_NAME) || !hasFeatures(card))
            continue;
        const auto family = queueFamilyFor(card, surface);
        if (!family)
            continue;
        best = preference(properties.deviceType);
        physical_ = card;
        queueFamily_ = *family;
        name_ = properties.deviceName;
    }
    if (physical_ == VK_NULL_HANDLE)
        throw std::runtime_error("No graphics card here has Vulkan 1.3 and can draw to this window");

    if (hasExtension(physical_, VK_EXT_PCI_BUS_INFO_EXTENSION_NAME)) {
        VkPhysicalDevicePCIBusInfoPropertiesEXT place{};
        place.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PCI_BUS_INFO_PROPERTIES_EXT;
        VkPhysicalDeviceProperties2 properties{};
        properties.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2;
        properties.pNext = &place;
        vkGetPhysicalDeviceProperties2(physical_, &properties);
        std::array<char, 64> text{};
        std::snprintf(text.data(), text.size(), "%04x:%02x:%02x.%x", place.pciDomain, place.pciBus, place.pciDevice,
                      place.pciFunction);
        pciAddress_ = text.data();
    }

    const float priority = 1.0F;
    VkDeviceQueueCreateInfo queue{};
    queue.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    queue.queueFamilyIndex = queueFamily_;
    queue.queueCount = 1;
    queue.pQueuePriorities = &priority;

    VkPhysicalDeviceVulkan13Features v13{};
    v13.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES;
    v13.synchronization2 = VK_TRUE;
    v13.dynamicRendering = VK_TRUE;
    // What "discard" in a shader becomes
    v13.shaderDemoteToHelperInvocation = VK_TRUE;

    std::vector<const char*> extensions{VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    if (hasExtension(physical_, kPortabilitySubset))
        extensions.push_back(kPortabilitySubset);

    VkPhysicalDeviceFeatures has{};
    vkGetPhysicalDeviceFeatures(physical_, &has);
    VkPhysicalDeviceFeatures wanted{};
    VkPhysicalDeviceProperties properties{};
    vkGetPhysicalDeviceProperties(physical_, &properties);
    largestImage_ = properties.limits.maxImageDimension2D;
    if (has.samplerAnisotropy == VK_TRUE) {
        wanted.samplerAnisotropy = VK_TRUE;
        anisotropy_ = std::min(kAnisotropy, properties.limits.maxSamplerAnisotropy);
    }
    wanted.textureCompressionBC = has.textureCompressionBC;
    readsBlocks_ = has.textureCompressionBC == VK_TRUE;
    wanted.dualSrcBlend = has.dualSrcBlend;
    blendsThrough_ = has.dualSrcBlend == VK_TRUE;

    VkDeviceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    info.pNext = &v13;
    info.pEnabledFeatures = &wanted;
    info.queueCreateInfoCount = 1;
    info.pQueueCreateInfos = &queue;
    info.enabledExtensionCount = static_cast<std::uint32_t>(extensions.size());
    info.ppEnabledExtensionNames = extensions.data();
    check(vkCreateDevice(physical_, &info, nullptr, &device_), "vkCreateDevice");
    vkGetDeviceQueue(device_, queueFamily_, 0, &queue_);
}

Device::~Device() {
    vkDestroyDevice(device_, nullptr);
}

std::optional<std::uint32_t> Device::findMemoryType(std::uint32_t allowed,
                                                    VkMemoryPropertyFlags properties) const {
    VkPhysicalDeviceMemoryProperties memory{};
    vkGetPhysicalDeviceMemoryProperties(physical_, &memory);
    for (std::uint32_t i = 0; i < memory.memoryTypeCount; i++)
        if ((allowed & (1U << i)) != 0 && (memory.memoryTypes[i].propertyFlags & properties) == properties)
            return i;
    return std::nullopt;
}

std::uint32_t Device::memoryType(std::uint32_t allowed, VkMemoryPropertyFlags properties) const {
    if (const auto found = findMemoryType(allowed, properties))
        return *found;
    throw std::runtime_error("The graphics card has no memory of the kind needed");
}

void Device::waitIdle() const {
    // A lost card has nothing left to wait for
    vkDeviceWaitIdle(device_);
}

} // namespace lcd
