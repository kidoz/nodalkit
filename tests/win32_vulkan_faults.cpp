// Linked into test_vulkan_renderer only. Each fault runs in its own process.
#include <bit>
#include <cstdlib>
#include <string_view>
#include <vulkan/vulkan.h>
#include <windows.h>

namespace {

bool injected = false;

// These test-only definitions override individual import-library symbols.
// Forward successful calls to the loader already imported by the executable.
template <typename Function> Function original(const char* name) {
    const auto address = GetProcAddress(GetModuleHandleW(L"vulkan-1.dll"), name);
    if (!address) {
        std::abort();
    }
    return std::bit_cast<Function>(address);
}

std::string_view fault() {
    const auto* value = std::getenv("NK_TEST_VULKAN_FAULT");
    return value ? value : "";
}

bool fail_once(std::string_view operation) {
    if (injected || fault() != operation) {
        return false;
    }
    injected = true;
    return true;
}

} // namespace

VKAPI_ATTR VkResult VKAPI_CALL vkCreateInstance(const VkInstanceCreateInfo* info,
                                                const VkAllocationCallbacks* allocator,
                                                VkInstance* instance) {
    if (fault() == "driver") {
        injected = true;
        return VK_ERROR_INCOMPATIBLE_DRIVER;
    }
    static const auto create = original<PFN_vkCreateInstance>("vkCreateInstance");
    return create(info, allocator, instance);
}

VKAPI_ATTR VkResult VKAPI_CALL vkCreateDevice(VkPhysicalDevice physical,
                                              const VkDeviceCreateInfo* info,
                                              const VkAllocationCallbacks* allocator,
                                              VkDevice* device) {
    if (fault() == "device") {
        injected = true;
        return VK_ERROR_INITIALIZATION_FAILED;
    }
    static const auto create = original<PFN_vkCreateDevice>("vkCreateDevice");
    return create(physical, info, allocator, device);
}

VKAPI_ATTR VkResult VKAPI_CALL vkQueueSubmit(VkQueue queue,
                                             uint32_t count,
                                             const VkSubmitInfo* infos,
                                             VkFence fence) {
    if (fence && count && infos[0].commandBufferCount) {
        if (fail_once("submit")) {
            return VK_ERROR_OUT_OF_HOST_MEMORY;
        }
        if (fail_once("device-lost")) {
            return VK_ERROR_DEVICE_LOST;
        }
    }
    static const auto submit = original<PFN_vkQueueSubmit>("vkQueueSubmit");
    return submit(queue, count, infos, fence);
}

VKAPI_ATTR VkResult VKAPI_CALL vkResetFences(VkDevice device,
                                             uint32_t count,
                                             const VkFence* fences) {
    static const auto reset_fences = original<PFN_vkResetFences>("vkResetFences");
    return fail_once("reset-fence") ? VK_ERROR_OUT_OF_HOST_MEMORY
                                    : reset_fences(device, count, fences);
}

VKAPI_ATTR VkResult VKAPI_CALL vkEndCommandBuffer(VkCommandBuffer buffer) {
    static const auto end_recording = original<PFN_vkEndCommandBuffer>("vkEndCommandBuffer");
    return fail_once("record") ? VK_ERROR_OUT_OF_HOST_MEMORY : end_recording(buffer);
}

bool win32_vulkan_fault_injected() {
    return injected;
}
