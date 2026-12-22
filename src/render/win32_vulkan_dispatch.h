#pragma once

#include "win32_vulkan_loader.h"

#include <bit>
#include <nk/foundation/logging.h>
#include <string>

namespace nk {

// Rebind on every new instance and device, including recovery after a failed frame.
class Win32VulkanDispatch {
protected:
    PFN_vkCreateInstance vkCreateInstance = nullptr;
    PFN_vkDestroyInstance vkDestroyInstance = nullptr;
#define NK_VK_INSTANCE(name) PFN_##name name = nullptr;
#define NK_VK_DEVICE(name) PFN_##name name = nullptr;
#include "win32_vulkan_commands.inc"
#undef NK_VK_INSTANCE
#undef NK_VK_DEVICE

    bool load_global() {
        entry_ = win32_vulkan_entry();
        return entry_ && resolve(vkCreateInstance, entry_, VK_NULL_HANDLE, "vkCreateInstance");
    }

    bool load_instance(VkInstance instance) {
        if (!resolve(vkDestroyInstance, entry_, instance, "vkDestroyInstance")) {
            return false;
        }
#define NK_VK_INSTANCE(name)                                                                       \
    if (!resolve(name, entry_, instance, #name)) {                                                 \
        return false;                                                                              \
    }
#define NK_VK_DEVICE(name)
#include "win32_vulkan_commands.inc"
#undef NK_VK_INSTANCE
#undef NK_VK_DEVICE
        return true;
    }

    bool load_device(VkDevice device) {
#define NK_VK_INSTANCE(name)
#define NK_VK_DEVICE(name)                                                                         \
    if (!resolve(name, vkGetDeviceProcAddr, device, #name)) {                                      \
        return false;                                                                              \
    }
#include "win32_vulkan_commands.inc"
#undef NK_VK_INSTANCE
#undef NK_VK_DEVICE
        return true;
    }

private:
    template <class Function, class Lookup, class Handle>
    static bool resolve(Function& slot, Lookup lookup, Handle handle, const char* name) {
        slot = std::bit_cast<Function>(lookup(handle, name));
        if (!slot) {
            NK_LOG_WARN("VulkanRenderer", std::string("Missing Vulkan entry point ") + name);
            return false;
        }
        return true;
    }

    PFN_vkGetInstanceProcAddr entry_ = nullptr;
};

} // namespace nk
