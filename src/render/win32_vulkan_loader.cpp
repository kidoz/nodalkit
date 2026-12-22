#include "win32_vulkan_loader.h"

namespace nk {

PFN_vkGetInstanceProcAddr win32_vulkan_entry() {
    return system_vulkan_entry();
}

} // namespace nk
