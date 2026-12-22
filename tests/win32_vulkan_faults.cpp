// Linked into test_vulkan_renderer only. Each fault runs in its own process.
#include "../src/render/win32_vulkan_loader.h"

#include <cstdlib>
#include <string_view>

namespace {

bool injected = false;
PFN_vkGetDeviceProcAddr device_lookup = nullptr;
PFN_vkQueueSubmit submit = nullptr;
PFN_vkResetFences reset_fences = nullptr;
PFN_vkEndCommandBuffer end_recording = nullptr;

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

VKAPI_ATTR VkResult VKAPI_CALL fail_create(const VkInstanceCreateInfo*,
                                           const VkAllocationCallbacks*,
                                           VkInstance*) {
    injected = true;
    return VK_ERROR_INCOMPATIBLE_DRIVER;
}

VKAPI_ATTR VkResult VKAPI_CALL test_submit(VkQueue queue,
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
    return submit(queue, count, infos, fence);
}

VKAPI_ATTR VkResult VKAPI_CALL test_reset(VkDevice device, uint32_t count, const VkFence* fences) {
    return fail_once("reset-fence") ? VK_ERROR_OUT_OF_HOST_MEMORY
                                    : reset_fences(device, count, fences);
}

VKAPI_ATTR VkResult VKAPI_CALL test_end(VkCommandBuffer buffer) {
    return fail_once("record") ? VK_ERROR_OUT_OF_HOST_MEMORY : end_recording(buffer);
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL test_device_lookup(VkDevice device, const char* name) {
    const auto next = device_lookup(device, name);
    const std::string_view command(name);
    if (command == "vkQueueSubmit") {
        if (fault() == "dispatch") {
            injected = true;
            return nullptr;
        }
        submit = std::bit_cast<PFN_vkQueueSubmit>(next);
        return std::bit_cast<PFN_vkVoidFunction>(&test_submit);
    }
    if (command == "vkResetFences") {
        reset_fences = std::bit_cast<PFN_vkResetFences>(next);
        return std::bit_cast<PFN_vkVoidFunction>(&test_reset);
    }
    if (command == "vkEndCommandBuffer") {
        end_recording = std::bit_cast<PFN_vkEndCommandBuffer>(next);
        return std::bit_cast<PFN_vkVoidFunction>(&test_end);
    }
    return next;
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL test_entry(VkInstance instance, const char* name) {
    if (fault() == "driver") {
        return std::string_view(name) == "vkCreateInstance"
                   ? std::bit_cast<PFN_vkVoidFunction>(&fail_create)
                   : nullptr;
    }
    const auto next = nk::system_vulkan_entry()(instance, name);
    if (std::string_view(name) == "vkGetDeviceProcAddr") {
        device_lookup = std::bit_cast<PFN_vkGetDeviceProcAddr>(next);
        return std::bit_cast<PFN_vkVoidFunction>(&test_device_lookup);
    }
    return next;
}

} // namespace

PFN_vkGetInstanceProcAddr nk::win32_vulkan_entry() {
    if (fault() == "loader") {
        injected = true;
        return nullptr;
    }
    if (fault() == "driver") {
        return test_entry;
    }
    const auto entry = system_vulkan_entry();
    return entry && !fault().empty() ? test_entry : entry;
}

bool win32_vulkan_fault_injected() {
    return injected;
}
