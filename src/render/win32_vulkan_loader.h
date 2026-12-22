#pragma once

#include <bit>
#include <memory>
#include <type_traits>
#include <vulkan/vulkan.h>
#include <windows.h>

namespace nk {

PFN_vkGetInstanceProcAddr win32_vulkan_entry();

inline PFN_vkGetInstanceProcAddr system_vulkan_entry() {
    // All windows share the system loader. Dispatch tables belong to each renderer.
    using Module = std::unique_ptr<std::remove_pointer_t<HMODULE>, decltype(&FreeLibrary)>;
    static const Module loader(
        LoadLibraryExW(L"vulkan-1.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32), FreeLibrary);
    return loader ? std::bit_cast<PFN_vkGetInstanceProcAddr>(
                        GetProcAddress(loader.get(), "vkGetInstanceProcAddr"))
                  : nullptr;
}

} // namespace nk
