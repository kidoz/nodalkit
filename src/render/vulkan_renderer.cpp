/// @file vulkan_renderer.cpp
/// @brief Experimental Vulkan renderer for Linux Wayland and Win32.

#include <nk/render/renderer.h>

#if defined(NK_HAVE_VULKAN) && (defined(__linux__) || defined(_WIN32))

#if defined(__linux__)
#define VK_USE_PLATFORM_WAYLAND_KHR
#elif defined(_WIN32)
#define VK_USE_PLATFORM_WIN32_KHR
#define VK_NO_PROTOTYPES
#include "win32_vulkan_dispatch.h"
#endif

#include "vulkan_image_frag_spv.h"
#include "vulkan_image_vert_spv.h"
#include "vulkan_primitive_frag_spv.h"
#include "vulkan_primitive_vert_spv.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <nk/foundation/logging.h>
#include <nk/foundation/types.h>
#include <nk/platform/platform_backend.h>
#include <nk/render/clip_stack.h>
#include <nk/render/image_node.h>
#include <nk/render/render_node.h>
#include <nk/text/shaped_text.h>
#include <nk/text/text_shaper.h>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>
#include <vulkan/vulkan.h>
#if defined(__linux__)
#include <wayland-client-core.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace nk {

namespace {

FontDescriptor renderer_font_for_shape(FontDescriptor font, float scale_factor) {
#if defined(_WIN32)
    (void)scale_factor;
    return font;
#else
    font.size *= scale_factor;
    return font;
#endif
}

constexpr std::size_t kMaxClipDepth = 4;

// Matrices map local logical coordinates to the root. Device-space matrices
// keep the linear part and scale only the translation.
Matrix3x2 compose_affine(const Matrix3x2& outer, const Matrix3x2& inner) {
    return {
        inner.m11 * outer.m11 + inner.m12 * outer.m21,
        inner.m11 * outer.m12 + inner.m12 * outer.m22,
        inner.m21 * outer.m11 + inner.m22 * outer.m21,
        inner.m21 * outer.m12 + inner.m22 * outer.m22,
        inner.m31 * outer.m11 + inner.m32 * outer.m21 + outer.m31,
        inner.m31 * outer.m12 + inner.m32 * outer.m22 + outer.m32,
    };
}

bool valid_affine(const Matrix3x2& matrix) {
    const float determinant = matrix.m11 * matrix.m22 - matrix.m12 * matrix.m21;
    return std::isfinite(matrix.m11) && std::isfinite(matrix.m12) && std::isfinite(matrix.m21) &&
           std::isfinite(matrix.m22) && std::isfinite(matrix.m31) && std::isfinite(matrix.m32) &&
           std::isfinite(determinant) && determinant != 0.0F;
}

Matrix3x2 inverse_affine(const Matrix3x2& matrix) {
    const float determinant = matrix.m11 * matrix.m22 - matrix.m12 * matrix.m21;
    return {matrix.m22 / determinant,
            -matrix.m12 / determinant,
            -matrix.m21 / determinant,
            matrix.m11 / determinant,
            (matrix.m21 * matrix.m32 - matrix.m22 * matrix.m31) / determinant,
            (matrix.m12 * matrix.m31 - matrix.m11 * matrix.m32) / determinant};
}

Rect affine_bounds(Rect rect, const Matrix3x2& matrix) {
    const float x = rect.x * matrix.m11 + rect.y * matrix.m21 + matrix.m31;
    const float y = rect.x * matrix.m12 + rect.y * matrix.m22 + matrix.m32;
    const float xx = rect.width * matrix.m11;
    const float xy = rect.width * matrix.m12;
    const float yx = rect.height * matrix.m21;
    const float yy = rect.height * matrix.m22;
    return {x + std::min(0.0F, xx) + std::min(0.0F, yx),
            y + std::min(0.0F, xy) + std::min(0.0F, yy),
            std::abs(xx) + std::abs(yx),
            std::abs(xy) + std::abs(yy)};
}

bool finite_rect(Rect rect) {
    return std::isfinite(rect.x) && std::isfinite(rect.y) && std::isfinite(rect.right()) &&
           std::isfinite(rect.bottom());
}

bool rect_contains(Rect outer, Rect inner) {
    return inner.x >= outer.x && inner.y >= outer.y && inner.right() <= outer.right() &&
           inner.bottom() <= outer.bottom();
}

struct AffineClip {
    ClipRegion region;
    Matrix3x2 transform;
};

// Flatten only clips defined in the same space. A clip outside a transform
// remains fixed in the root, while a clip inside it follows that transform.
class AffineClipStack {
public:
    bool push(ClipRegion region, const Matrix3x2& transform) {
        for (std::size_t index = 0; index < regions_.size(); ++index) {
            if (regions_[index].transform != transform) {
                continue;
            }
            merger_.clear();
            (void)merger_.push(regions_[index].region);
            (void)merger_.push(region);
            if (merger_.active().size() == 1) {
                // Intersecting crossing rectangles changes their fractional
                // corner distance. Keep both masks unless one contains the other.
                const auto& previous = regions_[index].region;
                if (previous.radius <= 0 && region.radius <= 0 &&
                    !rect_contains(previous.rect, region.rect) &&
                    !rect_contains(region.rect, previous.rect)) {
                    continue;
                }
                frames_.push_back({.slot = index, .previous = regions_[index]});
                regions_[index].region = merger_.active()[0];
                ++revision_;
                return true;
            }
        }
        if (regions_.size() == std::numeric_limits<uint32_t>::max()) {
            return false;
        }
        frames_.push_back({.slot = regions_.size(), .previous = std::nullopt});
        regions_.push_back({region, transform});
        ++revision_;
        return true;
    }

    void pop() {
        const auto& frame = frames_.back();
        if (frame.previous) {
            regions_[frame.slot] = *frame.previous;
        } else {
            regions_.pop_back();
        }
        frames_.pop_back();
        ++revision_;
    }

    std::span<const AffineClip> active() const { return regions_; }

    uint64_t revision() const { return revision_; }

    void clear() {
        regions_.clear();
        frames_.clear();
        ++revision_;
    }

private:
    struct Frame {
        std::size_t slot;
        std::optional<AffineClip> previous;
    };

    std::vector<AffineClip> regions_;
    std::vector<Frame> frames_;
    ClipStack merger_{2};
    uint64_t revision_ = 0;
};

// std140: affine rows, four inverse clip matrices and path/clip ranges.
// This leaves the Vulkan 1.0 minimum push-constant budget unchanged.
struct GpuAffine {
    std::array<float, 4> x{1, 0, 0, 0};
    std::array<float, 4> y{0, 1, 0, 0};
};

GpuAffine gpu_affine(const Matrix3x2& matrix, float scale) {
    return {{matrix.m11, matrix.m21, matrix.m31 * scale, 0},
            {matrix.m12, matrix.m22, matrix.m32 * scale, 0}};
}

struct DrawUniform {
    GpuAffine world;
    std::array<GpuAffine, kMaxClipDepth> clips;
    std::array<uint32_t, 4> ranges{}; // first/count for path segments and buffered clips
};

static_assert(sizeof(DrawUniform) == 176);
static_assert(offsetof(DrawUniform, clips) == 32);
static_assert(offsetof(DrawUniform, ranges) == 160);

// std430: shape and radius followed by an inverse affine in two vec4 rows.
struct GpuClip {
    std::array<float, 4> rect{};
    std::array<float, 4> metrics{};
    GpuAffine inverse;
};

static_assert(sizeof(GpuClip) == 64);
static_assert(offsetof(GpuClip, inverse) == 32);

struct PrimitiveCommand {
    Rect rect{};
    Color color{};
    float radius = 0.0F;
    float thickness = 0.0F;
    uint32_t kind = 0;
    std::array<float, 4> auxiliary{};
    uint32_t first_segment = 0;
    uint32_t segment_count = 0;
    std::array<ClipRegion, kMaxClipDepth> clips{};
    uint32_t clip_count = 0;
};

struct ImageCommand {
    Rect rect{};
    const uint32_t* pixel_data = nullptr;
    int src_width = 0;
    int src_height = 0;
    ScaleMode scale_mode = ScaleMode::NearestNeighbor;
    float opacity = 1.0F;
    std::optional<uint64_t> revision;
    std::array<ClipRegion, kMaxClipDepth> clips{};
    uint32_t clip_count = 0;
};

struct TextCommand {
    Rect rect{};
    std::shared_ptr<ShapedText> shaped_text;
    float opacity = 1.0F;
    std::array<ClipRegion, kMaxClipDepth> clips{};
    uint32_t clip_count = 0;
};

enum class DrawCommandKind : uint8_t {
    Primitive,
    Image,
    Text,
};

struct DrawCommand {
    DrawCommandKind kind = DrawCommandKind::Primitive;
    std::size_t command_index = 0;
    Matrix3x2 transform;
    Rect device_bounds{};
    uint32_t first_clip = 0;
    uint32_t clip_count = 0;
    std::array<Matrix3x2, kMaxClipDepth> clip_transforms{};
};

// Packed to exactly the 128-byte push-constant minimum while carrying four
// clip slots: radius/thickness travel as raw float bits, kind + clip count
// share one lane, and the viewport extent packs as two uint16s — all lossless.
// Must match the `uvec4 params` layout in the vulkan_* shaders.
struct DrawPushConstants {
    float rect[4]{};
    float color[4]{};
    float clip_rects[16]{};
    float clip_radii[4]{};
    uint32_t params[4]{};
};

static_assert(kMaxClipDepth * 4 == std::size(DrawPushConstants{}.clip_rects));
static_assert(sizeof(DrawPushConstants) == 128);

struct TextKey {
    std::string text;
    std::string family;
    float size = 0.0F;
    int weight = 0;
    int style = 0;
    float r = 0.0F;
    float g = 0.0F;
    float b = 0.0F;
    float a = 0.0F;
    float scale = 1.0F;
    float max_width = 0.0F;

    bool operator==(const TextKey& other) const {
        return text == other.text && family == other.family && size == other.size &&
               weight == other.weight && style == other.style && r == other.r && g == other.g &&
               b == other.b && a == other.a && scale == other.scale && max_width == other.max_width;
    }
};

struct TextKeyHash {
    std::size_t operator()(const TextKey& key) const {
        std::size_t hash = std::hash<std::string>{}(key.text);
        hash ^= std::hash<std::string>{}(key.family) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
        hash ^= std::hash<float>{}(key.size) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
        hash ^= std::hash<int>{}(key.weight) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
        hash ^= std::hash<int>{}(key.style) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
        hash ^= std::hash<float>{}(key.r) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
        hash ^= std::hash<float>{}(key.g) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
        hash ^= std::hash<float>{}(key.b) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
        hash ^= std::hash<float>{}(key.a) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
        hash ^= std::hash<float>{}(key.max_width) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
        hash ^= std::hash<float>{}(key.scale) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
        return hash;
    }
};

struct ImageTextureCacheKey {
    const uint32_t* pixel_data = nullptr;
    int width = 0;
    int height = 0;

    bool operator==(const ImageTextureCacheKey& other) const {
        return pixel_data == other.pixel_data && width == other.width && height == other.height;
    }
};

struct TextTextureCacheKey {
    const ShapedText* shaped_text = nullptr;
    const uint8_t* bitmap_data = nullptr;
    int width = 0;
    int height = 0;

    bool operator==(const TextTextureCacheKey& other) const {
        return shaped_text == other.shaped_text && bitmap_data == other.bitmap_data &&
               width == other.width && height == other.height;
    }
};

struct TextureCacheEntry {
    VkImage image = VK_NULL_HANDLE;
    VkDeviceMemory memory = VK_NULL_HANDLE;
    VkImageView image_view = VK_NULL_HANDLE;
    VkDescriptorSet nearest_descriptor_set = VK_NULL_HANDLE;
    VkDescriptorSet linear_descriptor_set = VK_NULL_HANDLE;
    uint64_t last_used_frame = 0;
    uint64_t upload_frame = 0;
    std::size_t content_hash = 0;
    std::optional<uint64_t> revision;
    VkDeviceSize allocated_bytes = 0;
    bool initialized = false;
    bool content_valid = false;
    // Retain the object used as the text-cache key; allocator address reuse
    // must never make a new shaped run alias an old GPU texture.
    std::shared_ptr<ShapedText> shaped_text;
};

struct TextureUpload {
    TextureCacheEntry* entry = nullptr;
    VkDeviceSize offset = 0;
    uint32_t width = 0;
    uint32_t height = 0;
};

struct ImageTextureCacheKeyHash {
    std::size_t operator()(const ImageTextureCacheKey& key) const {
        std::size_t hash = std::hash<const uint32_t*>{}(key.pixel_data);
        hash ^= std::hash<int>{}(key.width) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
        hash ^= std::hash<int>{}(key.height) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
        return hash;
    }
};

struct TextTextureCacheKeyHash {
    std::size_t operator()(const TextTextureCacheKey& key) const {
        std::size_t hash = std::hash<const ShapedText*>{}(key.shaped_text);
        hash ^=
            std::hash<const uint8_t*>{}(key.bitmap_data) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
        hash ^= std::hash<int>{}(key.width) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
        hash ^= std::hash<int>{}(key.height) + 0x9e3779b9 + (hash << 6) + (hash >> 2);
        return hash;
    }
};

constexpr uint64_t kTextureCacheMaxAgeFrames = 120;
constexpr std::size_t kImageTextureCacheMaxEntries = 128;
constexpr std::size_t kTextTextureCacheMaxEntries = 256;
constexpr VkDeviceSize kTextureCacheMaxBytes = 96ULL * 1024 * 1024;

float normalize_scale_factor(float scale_factor) {
    return std::isfinite(scale_factor) && scale_factor > 0.0F ? scale_factor : 1.0F;
}

Rect scale_rect(Rect rect, float scale_factor) {
    return {
        rect.x * scale_factor,
        rect.y * scale_factor,
        rect.width * scale_factor,
        rect.height * scale_factor,
    };
}

[[nodiscard]] bool rect_is_empty(Rect rect) {
    return rect.width <= 0.0F || rect.height <= 0.0F;
}

[[nodiscard]] bool rects_intersect(Rect lhs, Rect rhs) {
    return lhs.x < rhs.right() && lhs.right() > rhs.x && lhs.y < rhs.bottom() &&
           lhs.bottom() > rhs.y;
}

std::size_t scaled_pixel_area(Rect rect, float scale_factor) {
    if (rect.width <= 0.0F || rect.height <= 0.0F) {
        return 0;
    }
    const auto width = std::max(
        1, static_cast<int>(std::lround(rect.width * normalize_scale_factor(scale_factor))));
    const auto height = std::max(
        1, static_cast<int>(std::lround(rect.height * normalize_scale_factor(scale_factor))));
    return static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
}

float effective_corner_radius(Rect rect, float requested_radius) {
    const float max_radius = std::min(rect.width, rect.height) * 0.5F;
    // A degenerate rect (zero or negative extents) cannot host a corner
    // radius; clamping against a negative bound would invert the clamp
    // arguments (asserting under the MSVC debug STL).
    if (max_radius <= 0.0F) {
        return 0.0F;
    }
    return std::clamp(requested_radius, 0.0F, max_radius);
}

std::size_t hash_bytes(const uint8_t* data, std::size_t size) {
    std::size_t hash = 1469598103934665603ULL;
    for (std::size_t index = 0; index < size; ++index) {
        hash ^= static_cast<std::size_t>(data[index]);
        hash *= 1099511628211ULL;
    }
    return hash;
}

void populate_draw_push_constants(DrawPushConstants& push_constants,
                                  Rect rect,
                                  Color color,
                                  std::span<const ClipRegion> clips,
                                  uint32_t clip_count,
                                  float scale_factor,
                                  const VkExtent2D& viewport,
                                  float radius = 0.0F,
                                  float thickness = 0.0F,
                                  uint32_t kind = 0) {
    const Rect scaled_rect = scale_rect(rect, scale_factor);
    push_constants.rect[0] = scaled_rect.x;
    push_constants.rect[1] = scaled_rect.y;
    push_constants.rect[2] = scaled_rect.width;
    push_constants.rect[3] = scaled_rect.height;

    push_constants.color[0] = color.r;
    push_constants.color[1] = color.g;
    push_constants.color[2] = color.b;
    push_constants.color[3] = color.a;

    for (uint32_t index = 0; index < clip_count; ++index) {
        const Rect scaled_clip = scale_rect(clips[index].rect, scale_factor);
        push_constants.clip_rects[index * 4 + 0] = scaled_clip.x;
        push_constants.clip_rects[index * 4 + 1] = scaled_clip.y;
        push_constants.clip_rects[index * 4 + 2] = scaled_clip.width;
        push_constants.clip_rects[index * 4 + 3] = scaled_clip.height;
        push_constants.clip_radii[index] = clips[index].radius * scale_factor;
    }

    push_constants.params[0] = std::bit_cast<uint32_t>(radius * scale_factor);
    push_constants.params[1] = std::bit_cast<uint32_t>(thickness * scale_factor);
    push_constants.params[2] = (kind & 0xFFU) | (clip_count << 8U);
    push_constants.params[3] = (viewport.width & 0xFFFFU) | ((viewport.height & 0xFFFFU) << 16U);
}

const char* vk_result_name(VkResult result) {
    switch (result) {
    case VK_SUCCESS:
        return "VK_SUCCESS";
    case VK_NOT_READY:
        return "VK_NOT_READY";
    case VK_TIMEOUT:
        return "VK_TIMEOUT";
    case VK_EVENT_SET:
        return "VK_EVENT_SET";
    case VK_EVENT_RESET:
        return "VK_EVENT_RESET";
    case VK_INCOMPLETE:
        return "VK_INCOMPLETE";
    case VK_ERROR_OUT_OF_HOST_MEMORY:
        return "VK_ERROR_OUT_OF_HOST_MEMORY";
    case VK_ERROR_OUT_OF_DEVICE_MEMORY:
        return "VK_ERROR_OUT_OF_DEVICE_MEMORY";
    case VK_ERROR_INITIALIZATION_FAILED:
        return "VK_ERROR_INITIALIZATION_FAILED";
    case VK_ERROR_DEVICE_LOST:
        return "VK_ERROR_DEVICE_LOST";
    case VK_ERROR_MEMORY_MAP_FAILED:
        return "VK_ERROR_MEMORY_MAP_FAILED";
    case VK_ERROR_LAYER_NOT_PRESENT:
        return "VK_ERROR_LAYER_NOT_PRESENT";
    case VK_ERROR_EXTENSION_NOT_PRESENT:
        return "VK_ERROR_EXTENSION_NOT_PRESENT";
    case VK_ERROR_FEATURE_NOT_PRESENT:
        return "VK_ERROR_FEATURE_NOT_PRESENT";
    case VK_ERROR_INCOMPATIBLE_DRIVER:
        return "VK_ERROR_INCOMPATIBLE_DRIVER";
    case VK_ERROR_SURFACE_LOST_KHR:
        return "VK_ERROR_SURFACE_LOST_KHR";
    case VK_ERROR_NATIVE_WINDOW_IN_USE_KHR:
        return "VK_ERROR_NATIVE_WINDOW_IN_USE_KHR";
    case VK_ERROR_OUT_OF_DATE_KHR:
        return "VK_ERROR_OUT_OF_DATE_KHR";
    case VK_SUBOPTIMAL_KHR:
        return "VK_SUBOPTIMAL_KHR";
    default:
        return "VK_ERROR_UNKNOWN";
    }
}

bool vk_ok(VkResult result, std::string_view step) {
    if (result == VK_SUCCESS) {
        return true;
    }

    std::string message = "Vulkan step failed: ";
    message += step;
    message += " (";
    message += vk_result_name(result);
    message += ")";
    NK_LOG_WARN("VulkanRenderer", message);
    return false;
}

VkExtent2D choose_swapchain_extent(const VkSurfaceCapabilitiesKHR& capabilities,
                                   uint32_t desired_width,
                                   uint32_t desired_height) {
    if (capabilities.currentExtent.width != std::numeric_limits<uint32_t>::max()) {
        return capabilities.currentExtent;
    }

    return {
        std::clamp(
            desired_width, capabilities.minImageExtent.width, capabilities.maxImageExtent.width),
        std::clamp(
            desired_height, capabilities.minImageExtent.height, capabilities.maxImageExtent.height),
    };
}

VkSurfaceTransformFlagBitsKHR
choose_surface_transform(const VkSurfaceCapabilitiesKHR& capabilities) {
    if ((capabilities.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR) != 0) {
        return VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR;
    }
    return capabilities.currentTransform;
}

[[nodiscard]] bool has_extension(std::span<const VkExtensionProperties> extensions,
                                 const char* name) {
    return std::any_of(extensions.begin(), extensions.end(), [&](const auto& extension) {
        return std::strcmp(extension.extensionName, name) == 0;
    });
}

#if defined(_WIN32)
class VulkanRenderer final : public Renderer, private Win32VulkanDispatch {
#else
class VulkanRenderer final : public Renderer {
#endif
public:
    VulkanRenderer() : software_(std::make_unique<SoftwareRenderer>()) {}

    ~VulkanRenderer() override { destroy_context(); }

    [[nodiscard]] RendererBackend backend() const override { return RendererBackend::Vulkan; }

    bool attach_surface(NativeSurface& surface) override {
        (void)software_->attach_surface(surface);

#if defined(__linux__)
        auto* display = static_cast<wl_display*>(surface.native_display_handle());
        auto* wl_surface = static_cast<struct wl_surface*>(surface.native_handle());
        if (display == nullptr || wl_surface == nullptr) {
            NK_LOG_WARN("VulkanRenderer",
                        "Wayland display or surface handle is missing; Vulkan cannot attach");
            destroy_context();
            return false;
        }

        if (ready_ && display == display_ && wl_surface == surface_) {
            return true;
        }
#elif defined(_WIN32)
        auto* instance = static_cast<HINSTANCE>(surface.native_display_handle());
        auto* hwnd = static_cast<HWND>(surface.native_handle());
        if (instance == nullptr || hwnd == nullptr) {
            NK_LOG_WARN("VulkanRenderer",
                        "Win32 instance or window handle is missing; Vulkan cannot attach");
            destroy_context();
            return false;
        }

        if (ready_ && instance == instance_handle_ && hwnd == hwnd_) {
            return true;
        }
#endif

        destroy_context();

        constexpr const char* instance_extensions[] = {
            VK_KHR_SURFACE_EXTENSION_NAME,
#if defined(__linux__)
            VK_KHR_WAYLAND_SURFACE_EXTENSION_NAME,
#elif defined(_WIN32)
            VK_KHR_WIN32_SURFACE_EXTENSION_NAME,
#endif
        };

        const VkApplicationInfo application_info = {
            .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
            .pNext = nullptr,
            .pApplicationName = "NodalKit",
            .applicationVersion = VK_MAKE_VERSION(0, 1, 0),
            .pEngineName = "NodalKit",
            .engineVersion = VK_MAKE_VERSION(0, 1, 0),
            .apiVersion = VK_API_VERSION_1_0,
        };

        const VkInstanceCreateInfo instance_info = {
            .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .pApplicationInfo = &application_info,
            .enabledLayerCount = 0,
            .ppEnabledLayerNames = nullptr,
            .enabledExtensionCount = static_cast<uint32_t>(std::size(instance_extensions)),
            .ppEnabledExtensionNames = instance_extensions,
        };

#if defined(_WIN32)
        if (!load_global()) {
            NK_LOG_WARN("VulkanRenderer", "The system Vulkan loader is unavailable");
            return false;
        }
#endif
        if (!vk_ok(vkCreateInstance(&instance_info, nullptr, &instance_), "vkCreateInstance")) {
            destroy_context();
            return false;
        }

#if defined(__linux__)
        const VkWaylandSurfaceCreateInfoKHR wayland_surface_info = {
            .sType = VK_STRUCTURE_TYPE_WAYLAND_SURFACE_CREATE_INFO_KHR,
            .pNext = nullptr,
            .flags = 0,
            .display = display,
            .surface = wl_surface,
        };

        if (!vk_ok(
                vkCreateWaylandSurfaceKHR(instance_, &wayland_surface_info, nullptr, &vk_surface_),
                "vkCreateWaylandSurfaceKHR")) {
            destroy_context();
            return false;
        }
#elif defined(_WIN32)
        if (!load_instance(instance_)) {
            if (vkDestroyInstance) {
                vkDestroyInstance(instance_, nullptr);
            }
            instance_ = VK_NULL_HANDLE;
            return false;
        }
        const VkWin32SurfaceCreateInfoKHR win32_surface_info = {
            .sType = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR,
            .pNext = nullptr,
            .flags = 0,
            .hinstance = instance,
            .hwnd = hwnd,
        };

        if (!vk_ok(vkCreateWin32SurfaceKHR(instance_, &win32_surface_info, nullptr, &vk_surface_),
                   "vkCreateWin32SurfaceKHR")) {
            destroy_context();
            return false;
        }
#endif

        uint32_t physical_device_count = 0;
        if (!vk_ok(vkEnumeratePhysicalDevices(instance_, &physical_device_count, nullptr),
                   "vkEnumeratePhysicalDevices(count)") ||
            physical_device_count == 0) {
            NK_LOG_WARN("VulkanRenderer", "No Vulkan physical devices were reported");
            destroy_context();
            return false;
        }

        std::vector<VkPhysicalDevice> physical_devices(physical_device_count);
        if (!vk_ok(vkEnumeratePhysicalDevices(
                       instance_, &physical_device_count, physical_devices.data()),
                   "vkEnumeratePhysicalDevices(list)")) {
            destroy_context();
            return false;
        }

        for (const auto candidate : physical_devices) {
            uint32_t selected_family = std::numeric_limits<uint32_t>::max();
            uint32_t queue_family_count = 0;
            vkGetPhysicalDeviceQueueFamilyProperties(candidate, &queue_family_count, nullptr);
            if (queue_family_count == 0) {
                continue;
            }

            std::vector<VkQueueFamilyProperties> queue_families(queue_family_count);
            vkGetPhysicalDeviceQueueFamilyProperties(
                candidate, &queue_family_count, queue_families.data());

            for (uint32_t queue_family_index = 0; queue_family_index < queue_family_count;
                 ++queue_family_index) {
                if ((queue_families[queue_family_index].queueFlags & VK_QUEUE_GRAPHICS_BIT) == 0) {
                    continue;
                }

                VkBool32 supports_present = VK_FALSE;
                if (!vk_ok(vkGetPhysicalDeviceSurfaceSupportKHR(
                               candidate, queue_family_index, vk_surface_, &supports_present),
                           "vkGetPhysicalDeviceSurfaceSupportKHR")) {
                    continue;
                }
                if (supports_present == VK_FALSE) {
                    continue;
                }

                selected_family = queue_family_index;
                break;
            }
            if (selected_family == std::numeric_limits<uint32_t>::max()) {
                continue;
            }
            uint32_t extension_count = 0;
            if (vkEnumerateDeviceExtensionProperties(
                    candidate, nullptr, &extension_count, nullptr) != VK_SUCCESS) {
                continue;
            }
            std::vector<VkExtensionProperties> extensions(extension_count);
            if (vkEnumerateDeviceExtensionProperties(
                    candidate, nullptr, &extension_count, extensions.data()) != VK_SUCCESS ||
                !has_extension(extensions, VK_KHR_SWAPCHAIN_EXTENSION_NAME)) {
                continue;
            }
            VkSurfaceCapabilitiesKHR capabilities{};
            uint32_t format_count = 0, present_mode_count = 0;
            constexpr VkImageUsageFlags required_usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                                                         VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                                                         VK_IMAGE_USAGE_TRANSFER_DST_BIT;
            if (vkGetPhysicalDeviceSurfaceCapabilitiesKHR(candidate, vk_surface_, &capabilities) !=
                    VK_SUCCESS ||
                (capabilities.supportedUsageFlags & required_usage) != required_usage ||
                capabilities.supportedCompositeAlpha == 0 ||
                vkGetPhysicalDeviceSurfaceFormatsKHR(
                    candidate, vk_surface_, &format_count, nullptr) != VK_SUCCESS ||
                format_count == 0 ||
                vkGetPhysicalDeviceSurfacePresentModesKHR(
                    candidate, vk_surface_, &present_mode_count, nullptr) != VK_SUCCESS ||
                present_mode_count == 0) {
                continue;
            }
            std::vector<VkSurfaceFormatKHR> candidate_formats(format_count);
            if (vkGetPhysicalDeviceSurfaceFormatsKHR(
                    candidate, vk_surface_, &format_count, candidate_formats.data()) !=
                VK_SUCCESS) {
                continue;
            }
            if (!choose_surface_format(candidate, candidate_formats)) {
                continue;
            }
            VkFormatProperties texture_format{};
            vkGetPhysicalDeviceFormatProperties(
                candidate, VK_FORMAT_R8G8B8A8_UNORM, &texture_format);
            constexpr VkFormatFeatureFlags required_texture =
                VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
                VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT;
            if ((texture_format.optimalTilingFeatures & required_texture) != required_texture) {
                continue;
            }
            if (create_device(candidate, selected_family, extensions)) {
                break;
            }
        }

        if (physical_device_ == VK_NULL_HANDLE) {
            NK_LOG_WARN("VulkanRenderer",
                        "No Vulkan device with graphics and present support was found");
            destroy_context();
            return false;
        }

        vkGetDeviceQueue(device_, queue_family_index_, 0, &graphics_queue_);
        if (graphics_queue_ == VK_NULL_HANDLE) {
            NK_LOG_WARN("VulkanRenderer", "Failed to acquire a Vulkan graphics queue");
            destroy_context();
            return false;
        }

        if (!create_command_resources() || !create_sync_resources() ||
            !create_descriptor_resources()) {
            destroy_context();
            return false;
        }

#if defined(__linux__)
        display_ = display;
        surface_ = wl_surface;
#elif defined(_WIN32)
        instance_handle_ = instance;
        hwnd_ = hwnd;
#endif
        ready_ = true;
        NK_LOG_INFO("VulkanRenderer", "Vulkan instance/device attach succeeded");
        return true;
    }

    void set_text_shaper(TextShaper* shaper) override {
        text_shaper_ = shaper;
        software_->set_text_shaper(shaper);
    }

    void set_damage_regions(std::span<const Rect> regions) override {
        damage_regions_.clear();
        full_redraw_ = true;

        for (const auto& region : regions) {
            Rect scaled = scale_rect(region, scale_factor_);
            if (rect_is_empty(scaled)) {
                continue;
            }
            damage_regions_.push_back(scaled);
        }

        if (!damage_regions_.empty()) {
            full_redraw_ = false;
        }
        last_hotspot_counters_.damage_region_count = damage_regions_.size();
    }

    void begin_frame(Size viewport, float scale_factor) override {
        logical_viewport_ = viewport;
        scale_factor_ = normalize_scale_factor(scale_factor);
        ++frame_serial_;
        software_->begin_frame(viewport, scale_factor_);
        // Cache eviction, streaming updates and command-pool reuse must wait
        // for the previous submission before touching any GPU resources.
        if (ready_ && !wait_for_frame()) {
            destroy_context();
        }
        pending_uploads_.clear();
        texture_upload_bytes_.clear();
        trim_texture_cache(image_texture_cache_, kImageTextureCacheMaxEntries);
        trim_texture_cache(text_texture_cache_, kTextTextureCacheMaxEntries);
        draw_commands_.clear();
        primitive_commands_.clear();
        path_segments_.clear();
        buffered_clips_.clear();
        last_clip_revision_ = 0;
        image_commands_.clear();
        text_commands_.clear();
        draw_textures_.clear();
        draw_descriptor_sets_.clear();
        active_clips_.clear();
        damage_regions_.clear();
        present_regions_.clear();
        last_hotspot_counters_ = {};
        last_root_ = nullptr;
        use_gpu_path_ = false;
        software_frame_rendered_ = false;
        software_frame_finalized_ = false;
        full_redraw_ = true;
    }

    void render(const RenderNode& root) override {
        draw_commands_.clear();
        primitive_commands_.clear();
        path_segments_.clear();
        buffered_clips_.clear();
        last_clip_revision_ = 0;
        image_commands_.clear();
        text_commands_.clear();
        draw_textures_.clear();
        draw_descriptor_sets_.clear();
        active_clips_.clear();
        last_root_ = &root;

        if (collect_draw_commands(root)) {
            use_gpu_path_ = true;
            last_hotspot_counters_.gpu_viewport_pixel_count =
                static_cast<std::size_t>(desired_pixel_width()) *
                static_cast<std::size_t>(desired_pixel_height());
            last_hotspot_counters_.gpu_estimated_draw_pixel_count =
                estimate_full_redraw_draw_pixel_count();
            if (ready_ && !ensure_draw_textures_ready()) {
                use_gpu_path_ = false;
                draw_textures_.clear();
                draw_descriptor_sets_.clear();
                software_->render(root);
                software_frame_rendered_ = true;
                const auto preserved = last_hotspot_counters_;
                auto counters = software_->last_hotspot_counters();
                counters.damage_region_count = preserved.damage_region_count;
                counters.gpu_draw_call_count = preserved.gpu_draw_call_count;
                counters.gpu_replayed_command_count = preserved.gpu_replayed_command_count;
                counters.gpu_skipped_command_count = preserved.gpu_skipped_command_count;
                counters.gpu_present_region_count = preserved.gpu_present_region_count;
                counters.gpu_swapchain_copy_count = preserved.gpu_swapchain_copy_count;
                counters.gpu_viewport_pixel_count = preserved.gpu_viewport_pixel_count;
                counters.gpu_estimated_draw_pixel_count = preserved.gpu_estimated_draw_pixel_count;
                counters.gpu_present_path = preserved.gpu_present_path;
                counters.gpu_present_tradeoff = preserved.gpu_present_tradeoff;
                counters.texture_allocation_count = preserved.texture_allocation_count;
                counters.texture_upload_byte_count = preserved.texture_upload_byte_count;
                counters.texture_upload_batch_count = preserved.texture_upload_batch_count;
                counters.texture_cache_byte_count = static_cast<std::size_t>(texture_cache_bytes_);
                last_hotspot_counters_ = counters;
            } else {
                last_hotspot_counters_.gpu_draw_call_count = estimate_gpu_draw_call_count();
            }
            return;
        }

        use_gpu_path_ = false;
        software_->render(root);
        software_frame_rendered_ = true;
        auto counters = software_->last_hotspot_counters();
        counters.damage_region_count = last_hotspot_counters_.damage_region_count;
        last_hotspot_counters_ = counters;
    }

    void end_frame() override {
        if (software_frame_rendered_ && !software_frame_finalized_) {
            software_->end_frame();
            software_frame_finalized_ = true;
        }
    }

    void present(NativeSurface& surface) override {
        const auto* pending_root = last_root_;
        const bool software_rendered = software_frame_rendered_;
        const bool software_finalized = software_frame_finalized_;
        if (!attach_surface(surface)) {
            last_root_ = pending_root;
            software_frame_rendered_ = software_rendered;
            software_frame_finalized_ = software_finalized;
            present_software_direct(surface);
            return;
        }
        // Recovery can recreate the device after this frame was collected.
        // Rebuild commands/textures against the new context, retaining the
        // caller-owned render tree until presentation finishes.
        if (pending_root != nullptr && last_root_ != pending_root) {
            last_hotspot_counters_ = {};
            render(*pending_root);
        }
        if (!ensure_swapchain()) {
            present_software_direct(surface);
            return;
        }

        if (!wait_for_frame()) {
            present_software_direct(surface);
            return;
        }

        if (use_gpu_path_ && draw_textures_.size() != draw_commands_.size() &&
            !ensure_draw_textures_ready()) {
            use_gpu_path_ = false;
        }
        if (use_gpu_path_ && (!prepare_texture_uploads() || !prepare_draw_uniforms())) {
            use_gpu_path_ = false;
        }

        uint32_t image_index = 0;
        VkResult acquire = vkAcquireNextImageKHR(device_,
                                                 swapchain_,
                                                 UINT64_MAX,
                                                 image_available_semaphore_,
                                                 VK_NULL_HANDLE,
                                                 &image_index);
        if (acquire == VK_ERROR_OUT_OF_DATE_KHR) {
            recreate_swapchain_ = true;
            if (!ensure_swapchain()) {
                present_software_direct(surface);
                return;
            }
            acquire = vkAcquireNextImageKHR(device_,
                                            swapchain_,
                                            UINT64_MAX,
                                            image_available_semaphore_,
                                            VK_NULL_HANDLE,
                                            &image_index);
        }
        if (acquire != VK_SUCCESS && acquire != VK_SUBOPTIMAL_KHR) {
            vk_ok(acquire, "vkAcquireNextImageKHR");
            present_software_direct(surface);
            return;
        }

        // Both GPU strategies first access the acquired image with a transfer.
        // Waiting only at COLOR_ATTACHMENT_OUTPUT would leave the copy/clear racing WSI.
        const VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_TRANSFER_BIT;
        bool recorded = false;
        const bool full_redraw = full_redraw_ || !scene_initialized_ || damage_regions_.empty();
        const bool textures_ready =
            !use_gpu_path_ || draw_textures_.size() == draw_commands_.size();
        const auto previous_scene_layout = scene_layout_;
        if (use_gpu_path_ && scene_framebuffer_ != VK_NULL_HANDLE &&
            primitive_pipeline_ != VK_NULL_HANDLE && image_pipeline_ != VK_NULL_HANDLE &&
            descriptor_pool_ != VK_NULL_HANDLE && descriptor_set_layout_ != VK_NULL_HANDLE &&
            textures_ready &&
            vk_ok(vkResetCommandPool(device_, command_pool_, 0), "vkResetCommandPool(gpu)")) {
            recorded = record_gpu_draw_commands(image_index);
        }

        if (!recorded) {
            // A discarded recording never performed its layout transitions.
            scene_layout_ = previous_scene_layout;
            scene_initialized_ = false;
            if (!ensure_software_frame()) {
                abandon_frame(surface);
                return;
            }

            const auto* pixel_data = software_->pixel_data();
            const int pixel_width = software_->pixel_width();
            const int pixel_height = software_->pixel_height();
            if (pixel_data == nullptr || pixel_width <= 0 || pixel_height <= 0) {
                abandon_frame(surface);
                return;
            }

            if (!ensure_staging_buffer(static_cast<uint32_t>(pixel_width),
                                       static_cast<uint32_t>(pixel_height),
                                       swapchain_format_)) {
                abandon_frame(surface);
                return;
            }

            copy_pixels_to_staging(pixel_data,
                                   static_cast<uint32_t>(pixel_width),
                                   static_cast<uint32_t>(pixel_height));

            if (!vk_ok(vkResetCommandPool(device_, command_pool_, 0),
                       "vkResetCommandPool(upload)") ||
                !record_software_upload_commands(image_index,
                                                 static_cast<uint32_t>(pixel_width),
                                                 static_cast<uint32_t>(pixel_height))) {
                abandon_frame(surface);
                return;
            }
            last_hotspot_counters_.gpu_present_path = GpuPresentPath::SoftwareUpload;
            last_hotspot_counters_.gpu_present_tradeoff = GpuPresentTradeoff::None;
        }

        present_regions_.clear();
        if (incremental_present_supported_ && recorded && !full_redraw) {
            present_regions_ = build_present_regions();
        }
        last_hotspot_counters_.gpu_present_region_count = present_regions_.size();

        VkPresentRegionKHR present_region = {
            .rectangleCount = static_cast<uint32_t>(present_regions_.size()),
            .pRectangles = present_regions_.data(),
        };
        VkPresentRegionsKHR present_regions_info = {
            .sType = VK_STRUCTURE_TYPE_PRESENT_REGIONS_KHR,
            .pNext = nullptr,
            .swapchainCount = 1,
            .pRegions = &present_region,
        };
        const void* present_pnext = present_regions_.empty() ? nullptr : &present_regions_info;

        const VkSemaphore render_finished = present_semaphores_[image_index];
        const VkSubmitInfo submit_info = {
            .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
            .pNext = nullptr,
            .waitSemaphoreCount = 1,
            .pWaitSemaphores = &image_available_semaphore_,
            .pWaitDstStageMask = &wait_stage,
            .commandBufferCount = 1,
            .pCommandBuffers = &command_buffer_,
            .signalSemaphoreCount = 1,
            .pSignalSemaphores = &render_finished,
        };

        // No fallible preparation remains between resetting the fence and submit.
        if (!vk_ok(vkResetFences(device_, 1, &in_flight_fence_), "vkResetFences")) {
            abandon_frame(surface);
            return;
        }
        if (!vk_ok(vkQueueSubmit(graphics_queue_, 1, &submit_info, in_flight_fence_),
                   "vkQueueSubmit")) {
            abandon_frame(surface);
            return;
        }
        frame_pending_ = true;
        if (recorded) {
            for (auto& upload : pending_uploads_) {
                upload.entry->initialized = true;
                upload.entry->content_valid = true;
                upload.entry->upload_frame = 0;
            }
            last_hotspot_counters_.texture_upload_batch_count = pending_uploads_.empty() ? 0 : 1;
        }
        last_hotspot_counters_.texture_cache_byte_count =
            static_cast<std::size_t>(texture_cache_bytes_);

        const VkPresentInfoKHR present_info = {
            .sType = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR,
            .pNext = present_pnext,
            .waitSemaphoreCount = 1,
            .pWaitSemaphores = &render_finished,
            .swapchainCount = 1,
            .pSwapchains = &swapchain_,
            .pImageIndices = &image_index,
            .pResults = nullptr,
        };

        const VkResult present_result = vkQueuePresentKHR(graphics_queue_, &present_info);
        if (present_result == VK_ERROR_OUT_OF_DATE_KHR || present_result == VK_SUBOPTIMAL_KHR) {
            recreate_swapchain_ = true;
            return;
        }
        if (!vk_ok(present_result, "vkQueuePresentKHR")) {
            present_software_direct(surface);
        }
    }

    [[nodiscard]] RenderHotspotCounters last_hotspot_counters() const override {
        return last_hotspot_counters_;
    }

    std::optional<FramePixels> read_back_frame() override {
        const auto present_path = last_hotspot_counters_.gpu_present_path;
        const bool gpu_frame_presented = present_path != GpuPresentPath::None &&
                                         present_path != GpuPresentPath::SoftwareDirect &&
                                         present_path != GpuPresentPath::SoftwareUpload;
        if (gpu_frame_presented && scene_initialized_ && ready_ && device_ != VK_NULL_HANDLE &&
            graphics_queue_ != VK_NULL_HANDLE && scene_image_ != VK_NULL_HANDLE) {
            return read_back_scene_image();
        }
        // Frames that went through the software upload/direct paths presented
        // exactly the software renderer's pixels, so that buffer is the frame.
        if (software_frame_finalized_) {
            return software_->read_back_frame();
        }
        return std::nullopt;
    }

private:
    /// Copy the persistent scene image (the last GPU-drawn frame) into a
    /// host-visible buffer and return it as RGBA8. Leaves the scene image in
    /// the transfer-source layout, which every draw path accepts as input.
    [[nodiscard]] std::optional<FramePixels> read_back_scene_image() {
        const uint32_t width = swapchain_extent_.width;
        const uint32_t height = swapchain_extent_.height;
        if (width == 0 || height == 0) {
            return std::nullopt;
        }
        if (!vk_ok(vkQueueWaitIdle(graphics_queue_), "vkQueueWaitIdle(readback)")) {
            return std::nullopt;
        }

        const VkDeviceSize byte_count =
            static_cast<VkDeviceSize>(width) * static_cast<VkDeviceSize>(height) * 4;
        VkBuffer readback_buffer = VK_NULL_HANDLE;
        VkDeviceMemory readback_memory = VK_NULL_HANDLE;
        const auto destroy_readback = [&] {
            if (readback_buffer != VK_NULL_HANDLE) {
                vkDestroyBuffer(device_, readback_buffer, nullptr);
                readback_buffer = VK_NULL_HANDLE;
            }
            if (readback_memory != VK_NULL_HANDLE) {
                vkFreeMemory(device_, readback_memory, nullptr);
                readback_memory = VK_NULL_HANDLE;
            }
        };

        const VkBufferCreateInfo buffer_info = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .size = byte_count,
            .usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
            .queueFamilyIndexCount = 0,
            .pQueueFamilyIndices = nullptr,
        };
        if (!vk_ok(vkCreateBuffer(device_, &buffer_info, nullptr, &readback_buffer),
                   "vkCreateBuffer(readback)")) {
            return std::nullopt;
        }

        VkMemoryRequirements memory_requirements{};
        vkGetBufferMemoryRequirements(device_, readback_buffer, &memory_requirements);
        const uint32_t memory_type = find_memory_type(memory_requirements.memoryTypeBits,
                                                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                          VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        if (memory_type == std::numeric_limits<uint32_t>::max()) {
            NK_LOG_WARN("VulkanRenderer", "No host-visible memory type available for readback");
            destroy_readback();
            return std::nullopt;
        }
        const VkMemoryAllocateInfo allocate_info = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
            .pNext = nullptr,
            .allocationSize = memory_requirements.size,
            .memoryTypeIndex = memory_type,
        };
        if (!vk_ok(vkAllocateMemory(device_, &allocate_info, nullptr, &readback_memory),
                   "vkAllocateMemory(readback)") ||
            !vk_ok(vkBindBufferMemory(device_, readback_buffer, readback_memory, 0),
                   "vkBindBufferMemory(readback)")) {
            destroy_readback();
            return std::nullopt;
        }

        const VkCommandBufferBeginInfo begin_info = {
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
            .pNext = nullptr,
            .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
            .pInheritanceInfo = nullptr,
        };
        if (!vk_ok(vkResetCommandPool(device_, command_pool_, 0), "vkResetCommandPool(readback)") ||
            !vk_ok(vkBeginCommandBuffer(command_buffer_, &begin_info),
                   "vkBeginCommandBuffer(readback)")) {
            destroy_readback();
            return std::nullopt;
        }

        transition_scene_image(command_buffer_,
                               scene_layout_,
                               VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               VK_ACCESS_MEMORY_WRITE_BIT,
                               VK_ACCESS_TRANSFER_READ_BIT,
                               VK_PIPELINE_STAGE_ALL_COMMANDS_BIT,
                               VK_PIPELINE_STAGE_TRANSFER_BIT);

        const VkBufferImageCopy region = {
            .bufferOffset = 0,
            .bufferRowLength = 0,
            .bufferImageHeight = 0,
            .imageSubresource =
                {
                    .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                    .mipLevel = 0,
                    .baseArrayLayer = 0,
                    .layerCount = 1,
                },
            .imageOffset = {0, 0, 0},
            .imageExtent = {width, height, 1},
        };
        vkCmdCopyImageToBuffer(command_buffer_,
                               scene_image_,
                               VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               readback_buffer,
                               1,
                               &region);

        const VkBufferMemoryBarrier host_read_barrier = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = VK_ACCESS_HOST_READ_BIT,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .buffer = readback_buffer,
            .offset = 0,
            .size = VK_WHOLE_SIZE,
        };
        vkCmdPipelineBarrier(command_buffer_,
                             VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_HOST_BIT,
                             0,
                             0,
                             nullptr,
                             1,
                             &host_read_barrier,
                             0,
                             nullptr);

        const VkSubmitInfo submit_info = {
            .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
            .pNext = nullptr,
            .waitSemaphoreCount = 0,
            .pWaitSemaphores = nullptr,
            .pWaitDstStageMask = nullptr,
            .commandBufferCount = 1,
            .pCommandBuffers = &command_buffer_,
            .signalSemaphoreCount = 0,
            .pSignalSemaphores = nullptr,
        };
        if (!vk_ok(vkEndCommandBuffer(command_buffer_), "vkEndCommandBuffer(readback)") ||
            !vk_ok(vkQueueSubmit(graphics_queue_, 1, &submit_info, VK_NULL_HANDLE),
                   "vkQueueSubmit(readback)") ||
            !vk_ok(vkQueueWaitIdle(graphics_queue_), "vkQueueWaitIdle(readback_submit)")) {
            destroy_readback();
            return std::nullopt;
        }

        void* mapped = nullptr;
        if (!vk_ok(vkMapMemory(device_, readback_memory, 0, VK_WHOLE_SIZE, 0, &mapped),
                   "vkMapMemory(readback)") ||
            mapped == nullptr) {
            destroy_readback();
            return std::nullopt;
        }

        FramePixels frame{
            .width = static_cast<int>(width),
            .height = static_cast<int>(height),
            .rgba = std::vector<uint8_t>(static_cast<std::size_t>(byte_count)),
        };
        std::memcpy(frame.rgba.data(), mapped, static_cast<std::size_t>(byte_count));
        vkUnmapMemory(device_, readback_memory);
        destroy_readback();

        if (swapchain_format_ == VK_FORMAT_B8G8R8A8_UNORM ||
            swapchain_format_ == VK_FORMAT_B8G8R8A8_SRGB) {
            for (std::size_t offset = 0; offset + 3 < frame.rgba.size(); offset += 4) {
                std::swap(frame.rgba[offset], frame.rgba[offset + 2]);
            }
        }
        return frame;
    }

    template <typename Map> void trim_texture_cache(Map& cache, std::size_t max_entries) {
        for (auto it = cache.begin(); it != cache.end();) {
            if ((frame_serial_ - it->second.last_used_frame) > kTextureCacheMaxAgeFrames) {
                destroy_texture_entry(it->second);
                it = cache.erase(it);
            } else {
                ++it;
            }
        }

        while (cache.size() > max_entries) {
            auto oldest = cache.begin();
            for (auto it = cache.begin(); it != cache.end(); ++it) {
                if (it->second.last_used_frame < oldest->second.last_used_frame) {
                    oldest = it;
                }
            }
            destroy_texture_entry(oldest->second);
            cache.erase(oldest);
        }
    }

    template <typename Map> bool make_texture_slot(Map& cache, std::size_t limit) {
        if (cache.size() < limit) {
            return true;
        }
        auto oldest = cache.end();
        for (auto it = cache.begin(); it != cache.end(); ++it) {
            if (it->second.last_used_frame != frame_serial_ &&
                (oldest == cache.end() ||
                 it->second.last_used_frame < oldest->second.last_used_frame)) {
                oldest = it;
            }
        }
        if (oldest == cache.end()) {
            return false;
        }
        destroy_texture_entry(oldest->second);
        cache.erase(oldest);
        return true;
    }

    [[nodiscard]] bool reserve_texture_bytes(VkDeviceSize bytes) {
        if (bytes > kTextureCacheMaxBytes) {
            return false;
        }
        while (texture_cache_bytes_ > kTextureCacheMaxBytes - bytes) {
            TextureCacheEntry* oldest = nullptr;
            auto find_oldest = [&](auto& cache) {
                for (auto& [key, entry] : cache) {
                    (void)key;
                    if (entry.allocated_bytes > 0 && entry.last_used_frame != frame_serial_ &&
                        (oldest == nullptr || entry.last_used_frame < oldest->last_used_frame)) {
                        oldest = &entry;
                    }
                }
            };
            find_oldest(image_texture_cache_);
            find_oldest(text_texture_cache_);
            if (oldest == nullptr) {
                return false;
            }
            // Keep the stable key but release its allocation. A later use
            // repopulates it, after making room under the same budget.
            destroy_texture_entry(*oldest);
        }
        return true;
    }

    [[nodiscard]] Rect draw_local_bounds(const DrawCommand& draw_command) const {
        switch (draw_command.kind) {
        case DrawCommandKind::Primitive: {
            const auto& command = primitive_commands_[draw_command.command_index];
            const float padding = command.kind == 1 ? 0.5F / scale_factor_ : 0.0F;
            return {command.rect.x - padding,
                    command.rect.y - padding,
                    command.rect.width + 2 * padding,
                    command.rect.height + 2 * padding};
        }
        case DrawCommandKind::Image:
            return image_commands_[draw_command.command_index].rect;
        case DrawCommandKind::Text:
            return text_commands_[draw_command.command_index].rect;
        }
        return {};
    }

    [[nodiscard]] static Rect draw_command_bounds(const DrawCommand& draw_command) {
        return draw_command.device_bounds;
    }

    [[nodiscard]] std::size_t clipped_draw_pixel_area(Rect bounds) const {
        const uint32_t target_width =
            swapchain_extent_.width > 0 ? swapchain_extent_.width : desired_pixel_width();
        const uint32_t target_height =
            swapchain_extent_.height > 0 ? swapchain_extent_.height : desired_pixel_height();
        const Rect clipped = {
            std::max(0.0F, bounds.x),
            std::max(0.0F, bounds.y),
            std::min(bounds.right(), static_cast<float>(target_width)) - std::max(0.0F, bounds.x),
            std::min(bounds.bottom(), static_cast<float>(target_height)) - std::max(0.0F, bounds.y),
        };
        if (rect_is_empty(clipped)) {
            return 0;
        }
        return static_cast<std::size_t>(std::ceil(clipped.width)) *
               static_cast<std::size_t>(std::ceil(clipped.height));
    }

    [[nodiscard]] std::size_t estimate_full_redraw_draw_pixel_count() const {
        std::size_t pixel_count = 0;
        for (const auto& draw_command : draw_commands_) {
            pixel_count += clipped_draw_pixel_area(draw_command_bounds(draw_command));
        }
        return pixel_count;
    }

    [[nodiscard]] bool should_copy_back_full_redraw() const {
        const uint32_t target_width =
            swapchain_extent_.width > 0 ? swapchain_extent_.width : desired_pixel_width();
        const uint32_t target_height =
            swapchain_extent_.height > 0 ? swapchain_extent_.height : desired_pixel_height();
        const std::size_t viewport_pixels =
            static_cast<std::size_t>(target_width) * static_cast<std::size_t>(target_height);
        if (viewport_pixels == 0) {
            return false;
        }

        const std::size_t draw_pixels = estimate_full_redraw_draw_pixel_count();
        return draw_pixels >= viewport_pixels;
    }

    [[nodiscard]] std::size_t estimate_gpu_draw_call_count() const {
        const bool full_redraw = full_redraw_ || !scene_initialized_ || damage_regions_.empty();
        std::size_t draw_call_count = 0;
        for (const auto& draw_command : draw_commands_) {
            const Rect bounds = draw_command_bounds(draw_command);
            if (rect_is_empty(bounds)) {
                continue;
            }
            if (full_redraw) {
                ++draw_call_count;
                continue;
            }
            for (const auto& damage : damage_regions_) {
                if (rects_intersect(bounds, damage)) {
                    ++draw_call_count;
                }
            }
        }
        return draw_call_count;
    }

    [[nodiscard]] std::vector<VkRectLayerKHR> build_present_regions() const {
        std::vector<VkRectLayerKHR> regions;
        regions.reserve(damage_regions_.size());
        for (const auto& damage : damage_regions_) {
            const Rect clipped = {
                std::max(0.0F, damage.x),
                std::max(0.0F, damage.y),
                std::min(damage.right(), static_cast<float>(swapchain_extent_.width)) -
                    std::max(0.0F, damage.x),
                std::min(damage.bottom(), static_cast<float>(swapchain_extent_.height)) -
                    std::max(0.0F, damage.y),
            };
            if (rect_is_empty(clipped)) {
                continue;
            }
            regions.push_back({
                .offset = {static_cast<int32_t>(std::floor(clipped.x)),
                           static_cast<int32_t>(std::floor(clipped.y))},
                .extent = {static_cast<uint32_t>(std::ceil(clipped.width)),
                           static_cast<uint32_t>(std::ceil(clipped.height))},
                .layer = 0,
            });
        }
        return regions;
    }

    [[nodiscard]] std::size_t record_draw_commands_for_target(VkFramebuffer framebuffer,
                                                              bool full_redraw) {
        const VkClearColorValue clear_color = {.float32 = {1.0F, 1.0F, 1.0F, 1.0F}};
        const VkClearValue clear_value = {.color = clear_color};
        const VkRenderPassBeginInfo render_pass_begin_info = {
            .sType = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO,
            .pNext = nullptr,
            .renderPass = render_pass_,
            .framebuffer = framebuffer,
            .renderArea =
                {
                    .offset = {0, 0},
                    .extent = swapchain_extent_,
                },
            .clearValueCount = 1,
            .pClearValues = &clear_value,
        };

        vkCmdBeginRenderPass(command_buffer_, &render_pass_begin_info, VK_SUBPASS_CONTENTS_INLINE);

        if (!full_redraw) {
            // Transparent widgets may leave pixels uncovered by the new scene.
            // Restore the same background as a full redraw before blending any
            // commands, while preserving pixels outside the damaged regions.
            const VkClearAttachment attachment = {
                .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                .colorAttachment = 0,
                .clearValue = clear_value,
            };
            for (const auto& damage : damage_regions_) {
                const float left = std::max(0.0F, damage.x);
                const float top = std::max(0.0F, damage.y);
                const float right =
                    std::min(damage.right(), static_cast<float>(swapchain_extent_.width));
                const float bottom =
                    std::min(damage.bottom(), static_cast<float>(swapchain_extent_.height));
                if (right <= left || bottom <= top) {
                    continue;
                }
                const VkClearRect region = {
                    .rect =
                        {
                            .offset = {static_cast<int32_t>(std::floor(left)),
                                       static_cast<int32_t>(std::floor(top))},
                            .extent = {static_cast<uint32_t>(std::ceil(right - left)),
                                       static_cast<uint32_t>(std::ceil(bottom - top))},
                        },
                    .baseArrayLayer = 0,
                    .layerCount = 1,
                };
                vkCmdClearAttachments(command_buffer_, 1, &attachment, 1, &region);
            }
        }

        const VkViewport viewport = {
            .x = 0.0F,
            .y = 0.0F,
            .width = static_cast<float>(swapchain_extent_.width),
            .height = static_cast<float>(swapchain_extent_.height),
            .minDepth = 0.0F,
            .maxDepth = 1.0F,
        };
        const VkRect2D scissor = {
            .offset = {0, 0},
            .extent = swapchain_extent_,
        };
        vkCmdSetViewport(command_buffer_, 0, 1, &viewport);
        vkCmdSetScissor(command_buffer_, 0, 1, &scissor);

        DrawCommandKind active_kind = DrawCommandKind::Primitive;
        bool pipeline_bound = false;
        std::size_t gpu_draw_call_count = 0;
        if (full_redraw) {
            last_hotspot_counters_.gpu_replayed_command_count += draw_commands_.size();
        }

        for (std::size_t draw_index = 0; draw_index < draw_commands_.size(); ++draw_index) {
            const auto& draw_command = draw_commands_[draw_index];
            const Rect command_bounds = draw_command_bounds(draw_command);
            const auto uniform_offset = static_cast<uint32_t>(draw_index * draw_uniform_stride_);
            vkCmdBindDescriptorSets(command_buffer_,
                                    VK_PIPELINE_BIND_POINT_GRAPHICS,
                                    pipeline_layout_,
                                    1,
                                    1,
                                    &draw_uniform_set_,
                                    1,
                                    &uniform_offset);

            if (draw_command.kind == DrawCommandKind::Primitive) {
                if (!pipeline_bound || active_kind != DrawCommandKind::Primitive) {
                    vkCmdBindPipeline(
                        command_buffer_, VK_PIPELINE_BIND_POINT_GRAPHICS, primitive_pipeline_);
                    active_kind = DrawCommandKind::Primitive;
                    pipeline_bound = true;
                }

                const auto& command = primitive_commands_[draw_command.command_index];
                DrawPushConstants push_constants{};
                populate_draw_push_constants(
                    push_constants,
                    command.rect,
                    command.color,
                    std::span<const ClipRegion>(command.clips.data(), command.clip_count),
                    command.clip_count,
                    scale_factor_,
                    swapchain_extent_,
                    command.radius,
                    command.thickness,
                    command.kind);
                if (command.kind == 2 || command.kind == 4 || command.kind == 5) {
                    std::copy(command.auxiliary.begin(),
                              command.auxiliary.end(),
                              &push_constants.clip_rects[(kMaxClipDepth - 1) * 4]);
                }
                if (full_redraw) {
                    vkCmdSetScissor(command_buffer_, 0, 1, &scissor);
                    vkCmdPushConstants(command_buffer_,
                                       pipeline_layout_,
                                       VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                                       0,
                                       sizeof(DrawPushConstants),
                                       &push_constants);
                    vkCmdDraw(command_buffer_, 4, 1, 0, 0);
                    ++gpu_draw_call_count;
                } else {
                    bool replayed = false;
                    for (const auto& damage : damage_regions_) {
                        if (!rects_intersect(command_bounds, damage)) {
                            continue;
                        }
                        const Rect clipped = {
                            std::max(0.0F, damage.x),
                            std::max(0.0F, damage.y),
                            std::min(damage.right(), static_cast<float>(swapchain_extent_.width)) -
                                std::max(0.0F, damage.x),
                            std::min(damage.bottom(),
                                     static_cast<float>(swapchain_extent_.height)) -
                                std::max(0.0F, damage.y),
                        };
                        if (rect_is_empty(clipped)) {
                            continue;
                        }
                        const VkRect2D damage_scissor = {
                            .offset = {static_cast<int32_t>(std::floor(clipped.x)),
                                       static_cast<int32_t>(std::floor(clipped.y))},
                            .extent = {static_cast<uint32_t>(std::ceil(clipped.width)),
                                       static_cast<uint32_t>(std::ceil(clipped.height))},
                        };
                        vkCmdSetScissor(command_buffer_, 0, 1, &damage_scissor);
                        vkCmdPushConstants(command_buffer_,
                                           pipeline_layout_,
                                           VK_SHADER_STAGE_VERTEX_BIT |
                                               VK_SHADER_STAGE_FRAGMENT_BIT,
                                           0,
                                           sizeof(DrawPushConstants),
                                           &push_constants);
                        vkCmdDraw(command_buffer_, 4, 1, 0, 0);
                        ++gpu_draw_call_count;
                        ++last_hotspot_counters_.gpu_replayed_command_count;
                        replayed = true;
                    }
                    if (!replayed) {
                        ++last_hotspot_counters_.gpu_skipped_command_count;
                    }
                }
                continue;
            }

            if (!pipeline_bound || active_kind == DrawCommandKind::Primitive) {
                vkCmdBindPipeline(
                    command_buffer_, VK_PIPELINE_BIND_POINT_GRAPHICS, image_pipeline_);
                active_kind = draw_command.kind;
                pipeline_bound = true;
            }

            const auto* texture_entry = draw_textures_[draw_index];
            if (texture_entry == nullptr || texture_entry->image_view == VK_NULL_HANDLE) {
                vkCmdEndRenderPass(command_buffer_);
                return 0;
            }

            const VkDescriptorSet descriptor_set = draw_descriptor_sets_[draw_index];
            if (descriptor_set == VK_NULL_HANDLE) {
                vkCmdEndRenderPass(command_buffer_);
                return 0;
            }
            vkCmdBindDescriptorSets(command_buffer_,
                                    VK_PIPELINE_BIND_POINT_GRAPHICS,
                                    pipeline_layout_,
                                    0,
                                    1,
                                    &descriptor_set,
                                    0,
                                    nullptr);

            DrawPushConstants push_constants{};
            if (draw_command.kind == DrawCommandKind::Image) {
                const auto& command = image_commands_[draw_command.command_index];
                populate_draw_push_constants(
                    push_constants,
                    command.rect,
                    Color{1, 1, 1, command.opacity},
                    std::span<const ClipRegion>(command.clips.data(), command.clip_count),
                    command.clip_count,
                    scale_factor_,
                    swapchain_extent_);
            } else {
                const auto& command = text_commands_[draw_command.command_index];
                populate_draw_push_constants(
                    push_constants,
                    command.rect,
                    Color{1, 1, 1, command.opacity},
                    std::span<const ClipRegion>(command.clips.data(), command.clip_count),
                    command.clip_count,
                    scale_factor_,
                    swapchain_extent_);
            }

            if (full_redraw) {
                vkCmdSetScissor(command_buffer_, 0, 1, &scissor);
                vkCmdPushConstants(command_buffer_,
                                   pipeline_layout_,
                                   VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                                   0,
                                   sizeof(DrawPushConstants),
                                   &push_constants);
                vkCmdDraw(command_buffer_, 4, 1, 0, 0);
                ++gpu_draw_call_count;
            } else {
                bool replayed = false;
                for (const auto& damage : damage_regions_) {
                    if (!rects_intersect(command_bounds, damage)) {
                        continue;
                    }
                    const Rect clipped = {
                        std::max(0.0F, damage.x),
                        std::max(0.0F, damage.y),
                        std::min(damage.right(), static_cast<float>(swapchain_extent_.width)) -
                            std::max(0.0F, damage.x),
                        std::min(damage.bottom(), static_cast<float>(swapchain_extent_.height)) -
                            std::max(0.0F, damage.y),
                    };
                    if (rect_is_empty(clipped)) {
                        continue;
                    }
                    const VkRect2D damage_scissor = {
                        .offset = {static_cast<int32_t>(std::floor(clipped.x)),
                                   static_cast<int32_t>(std::floor(clipped.y))},
                        .extent = {static_cast<uint32_t>(std::ceil(clipped.width)),
                                   static_cast<uint32_t>(std::ceil(clipped.height))},
                    };
                    vkCmdSetScissor(command_buffer_, 0, 1, &damage_scissor);
                    vkCmdPushConstants(command_buffer_,
                                       pipeline_layout_,
                                       VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                                       0,
                                       sizeof(DrawPushConstants),
                                       &push_constants);
                    vkCmdDraw(command_buffer_, 4, 1, 0, 0);
                    ++gpu_draw_call_count;
                    ++last_hotspot_counters_.gpu_replayed_command_count;
                    replayed = true;
                }
                if (!replayed) {
                    ++last_hotspot_counters_.gpu_skipped_command_count;
                }
            }
        }

        vkCmdEndRenderPass(command_buffer_);
        return gpu_draw_call_count;
    }

    std::optional<VkSurfaceFormatKHR>
    choose_surface_format(VkPhysicalDevice device,
                          std::span<const VkSurfaceFormatKHR> formats) const {
        // Upload/readback currently use four-byte RGBA/BGRA pixels and shaders
        // produce encoded colors. Do not silently choose a packed or sRGB target.
        for (auto format : formats) {
            if (format.format == VK_FORMAT_UNDEFINED) {
                format.format = VK_FORMAT_B8G8R8A8_UNORM;
            }
            if ((format.format != VK_FORMAT_B8G8R8A8_UNORM &&
                 format.format != VK_FORMAT_R8G8B8A8_UNORM) ||
                format.colorSpace != VK_COLOR_SPACE_SRGB_NONLINEAR_KHR) {
                continue;
            }
            VkFormatProperties properties{};
            vkGetPhysicalDeviceFormatProperties(device, format.format, &properties);
            if ((properties.optimalTilingFeatures & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT) != 0) {
                return format;
            }
        }
        return std::nullopt;
    }

    [[nodiscard]] bool create_device(VkPhysicalDevice candidate,
                                     uint32_t family,
                                     std::span<const VkExtensionProperties> extensions) {
        const float queue_priority = 1.0F;
        const VkDeviceQueueCreateInfo queue_info = {
            .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .queueFamilyIndex = family,
            .queueCount = 1,
            .pQueuePriorities = &queue_priority,
        };

        std::vector<const char*> enabled_device_extensions = {
            VK_KHR_SWAPCHAIN_EXTENSION_NAME,
        };
        const bool incremental =
            has_extension(extensions, VK_KHR_INCREMENTAL_PRESENT_EXTENSION_NAME);
        if (incremental) {
            enabled_device_extensions.push_back(VK_KHR_INCREMENTAL_PRESENT_EXTENSION_NAME);
        }

        const VkDeviceCreateInfo device_info = {
            .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .queueCreateInfoCount = 1,
            .pQueueCreateInfos = &queue_info,
            .enabledLayerCount = 0,
            .ppEnabledLayerNames = nullptr,
            .enabledExtensionCount = static_cast<uint32_t>(enabled_device_extensions.size()),
            .ppEnabledExtensionNames = enabled_device_extensions.data(),
            .pEnabledFeatures = nullptr,
        };

        if (!vk_ok(vkCreateDevice(candidate, &device_info, nullptr, &device_), "vkCreateDevice")) {
            return false;
        }

#if defined(_WIN32)
        if (!load_device(device_)) {
            vkDestroyDevice(device_, nullptr);
            device_ = VK_NULL_HANDLE;
            return false;
        }
#endif
        physical_device_ = candidate;
        queue_family_index_ = family;
        incremental_present_supported_ = incremental;
        vkGetPhysicalDeviceProperties(candidate, &device_properties_);
        return true;
    }

    [[nodiscard]] bool create_command_resources() {
        const VkCommandPoolCreateInfo pool_info = {
            .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
            .pNext = nullptr,
            .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT,
            .queueFamilyIndex = queue_family_index_,
        };
        if (!vk_ok(vkCreateCommandPool(device_, &pool_info, nullptr, &command_pool_),
                   "vkCreateCommandPool")) {
            return false;
        }

        const VkCommandBufferAllocateInfo command_buffer_info = {
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
            .pNext = nullptr,
            .commandPool = command_pool_,
            .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
            .commandBufferCount = 1,
        };
        return vk_ok(vkAllocateCommandBuffers(device_, &command_buffer_info, &command_buffer_),
                     "vkAllocateCommandBuffers");
    }

    [[nodiscard]] bool wait_for_frame() {
        if (!frame_pending_) {
            return true;
        }
        if (!vk_ok(vkWaitForFences(device_, 1, &in_flight_fence_, VK_TRUE, UINT64_MAX),
                   "vkWaitForFences")) {
            return false;
        }
        frame_pending_ = false;
        return true;
    }

    void abandon_frame(NativeSurface& surface) {
        // Consume the acquisition even if recording/allocation/submit failed.
        // This is an exceptional recovery path, never a normal frame stall.
        const VkPipelineStageFlags stage = VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT;
        const VkSubmitInfo drain{
            .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
            .pNext = nullptr,
            .waitSemaphoreCount = 1,
            .pWaitSemaphores = &image_available_semaphore_,
            .pWaitDstStageMask = &stage,
            .commandBufferCount = 0,
            .pCommandBuffers = nullptr,
            .signalSemaphoreCount = 0,
            .pSignalSemaphores = nullptr,
        };
        if (vkQueueSubmit(graphics_queue_, 1, &drain, VK_NULL_HANDLE) == VK_SUCCESS) {
            (void)vkQueueWaitIdle(graphics_queue_);
        }
        present_software_direct(surface);
    }

    [[nodiscard]] bool create_sync_resources() {
        const VkSemaphoreCreateInfo semaphore_info = {
            .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
        };
        if (!vk_ok(
                vkCreateSemaphore(device_, &semaphore_info, nullptr, &image_available_semaphore_),
                "vkCreateSemaphore(image_available)")) {
            return false;
        }

        const VkFenceCreateInfo fence_info = {
            .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO,
            .pNext = nullptr,
            .flags = VK_FENCE_CREATE_SIGNALED_BIT,
        };
        return vk_ok(vkCreateFence(device_, &fence_info, nullptr, &in_flight_fence_),
                     "vkCreateFence");
    }

    [[nodiscard]] bool create_descriptor_resources() {
        const VkDescriptorSetLayoutBinding sampler_binding = {
            .binding = 0,
            .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
            .descriptorCount = 1,
            .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
            .pImmutableSamplers = nullptr,
        };

        const VkDescriptorSetLayoutCreateInfo descriptor_set_layout_info = {
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .bindingCount = 1,
            .pBindings = &sampler_binding,
        };
        if (!vk_ok(vkCreateDescriptorSetLayout(
                       device_, &descriptor_set_layout_info, nullptr, &descriptor_set_layout_),
                   "vkCreateDescriptorSetLayout")) {
            return false;
        }

        const std::array<VkDescriptorSetLayoutBinding, 3> draw_bindings{{
            {.binding = 0,
             .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
             .descriptorCount = 1,
             .stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
             .pImmutableSamplers = nullptr},
            {.binding = 1,
             .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
             .descriptorCount = 1,
             .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
             .pImmutableSamplers = nullptr},
            {.binding = 2,
             .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
             .descriptorCount = 1,
             .stageFlags = VK_SHADER_STAGE_FRAGMENT_BIT,
             .pImmutableSamplers = nullptr},
        }};
        auto uniform_layout_info = descriptor_set_layout_info;
        uniform_layout_info.bindingCount = static_cast<uint32_t>(draw_bindings.size());
        uniform_layout_info.pBindings = draw_bindings.data();
        if (!vk_ok(vkCreateDescriptorSetLayout(
                       device_, &uniform_layout_info, nullptr, &draw_uniform_layout_),
                   "vkCreateDescriptorSetLayout(affine)")) {
            return false;
        }
        const std::array<VkDescriptorPoolSize, 3> pool_sizes{{
            {VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1024},
            {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1},
            {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 2},
        }};
        const VkDescriptorPoolCreateInfo descriptor_pool_info = {
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
            .pNext = nullptr,
            .flags = VK_DESCRIPTOR_POOL_CREATE_FREE_DESCRIPTOR_SET_BIT,
            .maxSets = 1025,
            .poolSizeCount = static_cast<uint32_t>(pool_sizes.size()),
            .pPoolSizes = pool_sizes.data(),
        };
        if (!vk_ok(
                vkCreateDescriptorPool(device_, &descriptor_pool_info, nullptr, &descriptor_pool_),
                "vkCreateDescriptorPool")) {
            return false;
        }
        const VkDescriptorSetAllocateInfo uniform_set_info{
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
            .pNext = nullptr,
            .descriptorPool = descriptor_pool_,
            .descriptorSetCount = 1,
            .pSetLayouts = &draw_uniform_layout_,
        };
        if (!vk_ok(vkAllocateDescriptorSets(device_, &uniform_set_info, &draw_uniform_set_),
                   "vkAllocateDescriptorSets(affine)")) {
            return false;
        }

        const VkSamplerCreateInfo nearest_sampler_info = {
            .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .magFilter = VK_FILTER_NEAREST,
            .minFilter = VK_FILTER_NEAREST,
            .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
            .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
            .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
            .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
            .mipLodBias = 0.0F,
            .anisotropyEnable = VK_FALSE,
            .maxAnisotropy = 1.0F,
            .compareEnable = VK_FALSE,
            .compareOp = VK_COMPARE_OP_ALWAYS,
            .minLod = 0.0F,
            .maxLod = 0.0F,
            .borderColor = VK_BORDER_COLOR_INT_OPAQUE_BLACK,
            .unnormalizedCoordinates = VK_FALSE,
        };
        if (!vk_ok(vkCreateSampler(device_, &nearest_sampler_info, nullptr, &nearest_sampler_),
                   "vkCreateSampler(nearest)")) {
            return false;
        }

        VkSamplerCreateInfo linear_sampler_info = nearest_sampler_info;
        linear_sampler_info.magFilter = VK_FILTER_LINEAR;
        linear_sampler_info.minFilter = VK_FILTER_LINEAR;
        linear_sampler_info.mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR;
        return vk_ok(vkCreateSampler(device_, &linear_sampler_info, nullptr, &linear_sampler_),
                     "vkCreateSampler(linear)");
    }

    [[nodiscard]] uint32_t desired_pixel_width() const {
        return std::max(1U,
                        static_cast<uint32_t>(std::lround(logical_viewport_.width *
                                                          normalize_scale_factor(scale_factor_))));
    }

    [[nodiscard]] uint32_t desired_pixel_height() const {
        return std::max(1U,
                        static_cast<uint32_t>(std::lround(logical_viewport_.height *
                                                          normalize_scale_factor(scale_factor_))));
    }

    void destroy_texture_entry(TextureCacheEntry& entry) {
        if (device_ == VK_NULL_HANDLE) {
            entry = {};
            return;
        }

        const VkDescriptorSet nearest_descriptor_set = entry.nearest_descriptor_set;
        const VkDescriptorSet linear_descriptor_set = entry.linear_descriptor_set;
        std::array<VkDescriptorSet, 2> descriptor_sets{};
        uint32_t descriptor_set_count = 0;
        if (nearest_descriptor_set != VK_NULL_HANDLE) {
            descriptor_sets[descriptor_set_count++] = nearest_descriptor_set;
        }
        if (linear_descriptor_set != VK_NULL_HANDLE &&
            linear_descriptor_set != nearest_descriptor_set) {
            descriptor_sets[descriptor_set_count++] = linear_descriptor_set;
        }
        if (descriptor_pool_ != VK_NULL_HANDLE && descriptor_set_count > 0) {
            (void)vkFreeDescriptorSets(
                device_, descriptor_pool_, descriptor_set_count, descriptor_sets.data());
        }
        entry.nearest_descriptor_set = VK_NULL_HANDLE;
        entry.linear_descriptor_set = VK_NULL_HANDLE;

        if (entry.image_view != VK_NULL_HANDLE) {
            vkDestroyImageView(device_, entry.image_view, nullptr);
            entry.image_view = VK_NULL_HANDLE;
        }
        if (entry.image != VK_NULL_HANDLE) {
            vkDestroyImage(device_, entry.image, nullptr);
            entry.image = VK_NULL_HANDLE;
        }
        if (entry.memory != VK_NULL_HANDLE) {
            texture_cache_bytes_ -= entry.allocated_bytes;
            vkFreeMemory(device_, entry.memory, nullptr);
            entry.memory = VK_NULL_HANDLE;
        }
        entry = {};
    }

    void destroy_texture_caches() {
        for (auto& [key, entry] : image_texture_cache_) {
            (void)key;
            destroy_texture_entry(entry);
        }
        image_texture_cache_.clear();

        for (auto& [key, entry] : text_texture_cache_) {
            (void)key;
            destroy_texture_entry(entry);
        }
        text_texture_cache_.clear();
        shaped_text_cache_.clear();
        pending_uploads_.clear();
        texture_upload_bytes_.clear();
        draw_textures_.clear();
        draw_descriptor_sets_.clear();
        image_upload_buffer_.clear();
    }

    void destroy_render_targets() {
        if (device_ == VK_NULL_HANDLE) {
            return;
        }

        if (scene_framebuffer_ != VK_NULL_HANDLE) {
            vkDestroyFramebuffer(device_, scene_framebuffer_, nullptr);
            scene_framebuffer_ = VK_NULL_HANDLE;
        }
        if (scene_image_view_ != VK_NULL_HANDLE) {
            vkDestroyImageView(device_, scene_image_view_, nullptr);
            scene_image_view_ = VK_NULL_HANDLE;
        }
        if (scene_image_ != VK_NULL_HANDLE) {
            vkDestroyImage(device_, scene_image_, nullptr);
            scene_image_ = VK_NULL_HANDLE;
        }
        if (scene_image_memory_ != VK_NULL_HANDLE) {
            vkFreeMemory(device_, scene_image_memory_, nullptr);
            scene_image_memory_ = VK_NULL_HANDLE;
        }
        scene_layout_ = VK_IMAGE_LAYOUT_UNDEFINED;
        scene_initialized_ = false;

        for (auto framebuffer : swapchain_framebuffers_) {
            if (framebuffer != VK_NULL_HANDLE) {
                vkDestroyFramebuffer(device_, framebuffer, nullptr);
            }
        }
        swapchain_framebuffers_.clear();

        for (auto image_view : swapchain_image_views_) {
            if (image_view != VK_NULL_HANDLE) {
                vkDestroyImageView(device_, image_view, nullptr);
            }
        }
        swapchain_image_views_.clear();

        if (image_pipeline_ != VK_NULL_HANDLE) {
            vkDestroyPipeline(device_, image_pipeline_, nullptr);
            image_pipeline_ = VK_NULL_HANDLE;
        }
        if (primitive_pipeline_ != VK_NULL_HANDLE) {
            vkDestroyPipeline(device_, primitive_pipeline_, nullptr);
            primitive_pipeline_ = VK_NULL_HANDLE;
        }
        if (pipeline_layout_ != VK_NULL_HANDLE) {
            vkDestroyPipelineLayout(device_, pipeline_layout_, nullptr);
            pipeline_layout_ = VK_NULL_HANDLE;
        }
        if (render_pass_ != VK_NULL_HANDLE) {
            vkDestroyRenderPass(device_, render_pass_, nullptr);
            render_pass_ = VK_NULL_HANDLE;
        }
    }

    void destroy_swapchain() {
        if (device_ == VK_NULL_HANDLE) {
            return;
        }

        destroy_render_targets();
        for (auto semaphore : present_semaphores_) {
            if (semaphore != VK_NULL_HANDLE) {
                vkDestroySemaphore(device_, semaphore, nullptr);
            }
        }
        present_semaphores_.clear();

        if (swapchain_ != VK_NULL_HANDLE) {
            vkDestroySwapchainKHR(device_, swapchain_, nullptr);
            swapchain_ = VK_NULL_HANDLE;
        }
        swapchain_images_.clear();
        swapchain_extent_ = {};
        swapchain_format_ = VK_FORMAT_UNDEFINED;
        recreate_swapchain_ = false;
    }

    void destroy_staging_buffer() {
        if (device_ == VK_NULL_HANDLE) {
            return;
        }

        if (staging_buffer_memory_ != VK_NULL_HANDLE) {
            if (staging_mapped_ != nullptr) {
                vkUnmapMemory(device_, staging_buffer_memory_);
                staging_mapped_ = nullptr;
            }
            vkFreeMemory(device_, staging_buffer_memory_, nullptr);
            staging_buffer_memory_ = VK_NULL_HANDLE;
        }
        if (staging_buffer_ != VK_NULL_HANDLE) {
            vkDestroyBuffer(device_, staging_buffer_, nullptr);
            staging_buffer_ = VK_NULL_HANDLE;
        }
        staging_buffer_size_ = 0;
        converted_pixels_.clear();
    }

    [[nodiscard]] bool
    create_shader_module(const uint32_t* code, std::size_t size, VkShaderModule& shader_module) {
        const VkShaderModuleCreateInfo create_info = {
            .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .codeSize = size,
            .pCode = code,
        };
        return vk_ok(vkCreateShaderModule(device_, &create_info, nullptr, &shader_module),
                     "vkCreateShaderModule");
    }

    [[nodiscard]] bool create_pipeline(const uint32_t* vertex_spv,
                                       std::size_t vertex_spv_size,
                                       const uint32_t* fragment_spv,
                                       std::size_t fragment_spv_size,
                                       VkPipeline& pipeline) {
        VkShaderModule vertex_shader = VK_NULL_HANDLE;
        VkShaderModule fragment_shader = VK_NULL_HANDLE;
        if (!create_shader_module(vertex_spv, vertex_spv_size, vertex_shader) ||
            !create_shader_module(fragment_spv, fragment_spv_size, fragment_shader)) {
            if (vertex_shader != VK_NULL_HANDLE) {
                vkDestroyShaderModule(device_, vertex_shader, nullptr);
            }
            if (fragment_shader != VK_NULL_HANDLE) {
                vkDestroyShaderModule(device_, fragment_shader, nullptr);
            }
            return false;
        }

        const VkPipelineShaderStageCreateInfo shader_stages[] = {
            {
                .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                .pNext = nullptr,
                .flags = 0,
                .stage = VK_SHADER_STAGE_VERTEX_BIT,
                .module = vertex_shader,
                .pName = "main",
                .pSpecializationInfo = nullptr,
            },
            {
                .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                .pNext = nullptr,
                .flags = 0,
                .stage = VK_SHADER_STAGE_FRAGMENT_BIT,
                .module = fragment_shader,
                .pName = "main",
                .pSpecializationInfo = nullptr,
            },
        };

        const VkPipelineVertexInputStateCreateInfo vertex_input_info = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .vertexBindingDescriptionCount = 0,
            .pVertexBindingDescriptions = nullptr,
            .vertexAttributeDescriptionCount = 0,
            .pVertexAttributeDescriptions = nullptr,
        };

        const VkPipelineInputAssemblyStateCreateInfo input_assembly = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP,
            .primitiveRestartEnable = VK_FALSE,
        };

        const VkPipelineViewportStateCreateInfo viewport_state = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .viewportCount = 1,
            .pViewports = nullptr,
            .scissorCount = 1,
            .pScissors = nullptr,
        };

        const VkPipelineRasterizationStateCreateInfo rasterization_state = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .depthClampEnable = VK_FALSE,
            .rasterizerDiscardEnable = VK_FALSE,
            .polygonMode = VK_POLYGON_MODE_FILL,
            .cullMode = VK_CULL_MODE_NONE,
            .frontFace = VK_FRONT_FACE_COUNTER_CLOCKWISE,
            .depthBiasEnable = VK_FALSE,
            .depthBiasConstantFactor = 0.0F,
            .depthBiasClamp = 0.0F,
            .depthBiasSlopeFactor = 0.0F,
            .lineWidth = 1.0F,
        };

        const VkPipelineMultisampleStateCreateInfo multisample_state = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT,
            .sampleShadingEnable = VK_FALSE,
            .minSampleShading = 1.0F,
            .pSampleMask = nullptr,
            .alphaToCoverageEnable = VK_FALSE,
            .alphaToOneEnable = VK_FALSE,
        };

        const VkPipelineColorBlendAttachmentState color_blend_attachment = {
            .blendEnable = VK_TRUE,
            .srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA,
            .dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
            .colorBlendOp = VK_BLEND_OP_ADD,
            .srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE,
            .dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA,
            .alphaBlendOp = VK_BLEND_OP_ADD,
            .colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                              VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT,
        };

        const VkPipelineColorBlendStateCreateInfo color_blend_state = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .logicOpEnable = VK_FALSE,
            .logicOp = VK_LOGIC_OP_COPY,
            .attachmentCount = 1,
            .pAttachments = &color_blend_attachment,
            .blendConstants = {0.0F, 0.0F, 0.0F, 0.0F},
        };

        constexpr VkDynamicState dynamic_states[] = {
            VK_DYNAMIC_STATE_VIEWPORT,
            VK_DYNAMIC_STATE_SCISSOR,
        };
        const VkPipelineDynamicStateCreateInfo dynamic_state = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .dynamicStateCount = static_cast<uint32_t>(std::size(dynamic_states)),
            .pDynamicStates = dynamic_states,
        };

        const VkGraphicsPipelineCreateInfo pipeline_info = {
            .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .stageCount = static_cast<uint32_t>(std::size(shader_stages)),
            .pStages = shader_stages,
            .pVertexInputState = &vertex_input_info,
            .pInputAssemblyState = &input_assembly,
            .pTessellationState = nullptr,
            .pViewportState = &viewport_state,
            .pRasterizationState = &rasterization_state,
            .pMultisampleState = &multisample_state,
            .pDepthStencilState = nullptr,
            .pColorBlendState = &color_blend_state,
            .pDynamicState = &dynamic_state,
            .layout = pipeline_layout_,
            .renderPass = render_pass_,
            .subpass = 0,
            .basePipelineHandle = VK_NULL_HANDLE,
            .basePipelineIndex = -1,
        };

        const bool pipeline_ok =
            vk_ok(vkCreateGraphicsPipelines(
                      device_, VK_NULL_HANDLE, 1, &pipeline_info, nullptr, &pipeline),
                  "vkCreateGraphicsPipelines");
        vkDestroyShaderModule(device_, fragment_shader, nullptr);
        vkDestroyShaderModule(device_, vertex_shader, nullptr);
        return pipeline_ok;
    }

    [[nodiscard]] bool create_render_targets() {
        destroy_render_targets();

        const VkAttachmentDescription color_attachment = {
            .flags = 0,
            .format = swapchain_format_,
            .samples = VK_SAMPLE_COUNT_1_BIT,
            .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD,
            .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
            .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE,
            .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE,
            .initialLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
            .finalLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        };

        const VkAttachmentReference color_attachment_reference = {
            .attachment = 0,
            .layout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
        };

        const VkSubpassDescription subpass = {
            .flags = 0,
            .pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS,
            .inputAttachmentCount = 0,
            .pInputAttachments = nullptr,
            .colorAttachmentCount = 1,
            .pColorAttachments = &color_attachment_reference,
            .pResolveAttachments = nullptr,
            .pDepthStencilAttachment = nullptr,
            .preserveAttachmentCount = 0,
            .pPreserveAttachments = nullptr,
        };

        const VkSubpassDependency dependency = {
            .srcSubpass = VK_SUBPASS_EXTERNAL,
            .dstSubpass = 0,
            .srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            .dstStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
            .srcAccessMask = 0,
            .dstAccessMask =
                (VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT),
            .dependencyFlags = 0,
        };

        const VkRenderPassCreateInfo render_pass_info = {
            .sType = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .attachmentCount = 1,
            .pAttachments = &color_attachment,
            .subpassCount = 1,
            .pSubpasses = &subpass,
            .dependencyCount = 1,
            .pDependencies = &dependency,
        };
        if (!vk_ok(vkCreateRenderPass(device_, &render_pass_info, nullptr, &render_pass_),
                   "vkCreateRenderPass")) {
            destroy_render_targets();
            return false;
        }

        const VkPushConstantRange push_constant_range = {
            .stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
            .offset = 0,
            .size = sizeof(DrawPushConstants),
        };
        const std::array<VkDescriptorSetLayout, 2> layouts{descriptor_set_layout_,
                                                           draw_uniform_layout_};
        const VkPipelineLayoutCreateInfo pipeline_layout_info = {
            .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .setLayoutCount = static_cast<uint32_t>(layouts.size()),
            .pSetLayouts = layouts.data(),
            .pushConstantRangeCount = 1,
            .pPushConstantRanges = &push_constant_range,
        };
        if (!vk_ok(
                vkCreatePipelineLayout(device_, &pipeline_layout_info, nullptr, &pipeline_layout_),
                "vkCreatePipelineLayout")) {
            destroy_render_targets();
            return false;
        }

        if (!create_pipeline(nk_vulkan_primitive_vert_spv,
                             sizeof(nk_vulkan_primitive_vert_spv),
                             nk_vulkan_primitive_frag_spv,
                             sizeof(nk_vulkan_primitive_frag_spv),
                             primitive_pipeline_) ||
            !create_pipeline(nk_vulkan_image_vert_spv,
                             sizeof(nk_vulkan_image_vert_spv),
                             nk_vulkan_image_frag_spv,
                             sizeof(nk_vulkan_image_frag_spv),
                             image_pipeline_)) {
            destroy_render_targets();
            return false;
        }

        swapchain_image_views_.reserve(swapchain_images_.size());
        swapchain_framebuffers_.reserve(swapchain_images_.size());
        for (auto image : swapchain_images_) {
            VkImageView image_view = VK_NULL_HANDLE;
            const VkImageViewCreateInfo image_view_info = {
                .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
                .pNext = nullptr,
                .flags = 0,
                .image = image,
                .viewType = VK_IMAGE_VIEW_TYPE_2D,
                .format = swapchain_format_,
                .components =
                    {
                        .r = VK_COMPONENT_SWIZZLE_IDENTITY,
                        .g = VK_COMPONENT_SWIZZLE_IDENTITY,
                        .b = VK_COMPONENT_SWIZZLE_IDENTITY,
                        .a = VK_COMPONENT_SWIZZLE_IDENTITY,
                    },
                .subresourceRange =
                    {
                        .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                        .baseMipLevel = 0,
                        .levelCount = 1,
                        .baseArrayLayer = 0,
                        .layerCount = 1,
                    },
            };
            if (!vk_ok(vkCreateImageView(device_, &image_view_info, nullptr, &image_view),
                       "vkCreateImageView(swapchain)")) {
                destroy_render_targets();
                return false;
            }
            swapchain_image_views_.push_back(image_view);

            VkFramebuffer framebuffer = VK_NULL_HANDLE;
            const VkFramebufferCreateInfo framebuffer_info = {
                .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
                .pNext = nullptr,
                .flags = 0,
                .renderPass = render_pass_,
                .attachmentCount = 1,
                .pAttachments = &swapchain_image_views_.back(),
                .width = swapchain_extent_.width,
                .height = swapchain_extent_.height,
                .layers = 1,
            };
            if (!vk_ok(vkCreateFramebuffer(device_, &framebuffer_info, nullptr, &framebuffer),
                       "vkCreateFramebuffer(swapchain)")) {
                destroy_render_targets();
                return false;
            }
            swapchain_framebuffers_.push_back(framebuffer);
        }

        const VkImageCreateInfo scene_image_info = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .imageType = VK_IMAGE_TYPE_2D,
            .format = swapchain_format_,
            .extent = {swapchain_extent_.width, swapchain_extent_.height, 1},
            .mipLevels = 1,
            .arrayLayers = 1,
            .samples = VK_SAMPLE_COUNT_1_BIT,
            .tiling = VK_IMAGE_TILING_OPTIMAL,
            .usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
                     VK_IMAGE_USAGE_TRANSFER_DST_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
            .queueFamilyIndexCount = 0,
            .pQueueFamilyIndices = nullptr,
            .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        };
        if (!vk_ok(vkCreateImage(device_, &scene_image_info, nullptr, &scene_image_),
                   "vkCreateImage(scene)")) {
            destroy_render_targets();
            return false;
        }

        VkMemoryRequirements scene_memory_requirements{};
        vkGetImageMemoryRequirements(device_, scene_image_, &scene_memory_requirements);
        const uint32_t scene_memory_type = find_memory_type(
            scene_memory_requirements.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (scene_memory_type == std::numeric_limits<uint32_t>::max()) {
            NK_LOG_WARN("VulkanRenderer", "No device-local memory type available for scene image");
            destroy_render_targets();
            return false;
        }

        const VkMemoryAllocateInfo scene_allocate_info = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
            .pNext = nullptr,
            .allocationSize = scene_memory_requirements.size,
            .memoryTypeIndex = scene_memory_type,
        };
        if (!vk_ok(vkAllocateMemory(device_, &scene_allocate_info, nullptr, &scene_image_memory_),
                   "vkAllocateMemory(scene)")) {
            destroy_render_targets();
            return false;
        }
        if (!vk_ok(vkBindImageMemory(device_, scene_image_, scene_image_memory_, 0),
                   "vkBindImageMemory(scene)")) {
            destroy_render_targets();
            return false;
        }

        const VkImageViewCreateInfo scene_image_view_info = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .image = scene_image_,
            .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = swapchain_format_,
            .components =
                {
                    .r = VK_COMPONENT_SWIZZLE_IDENTITY,
                    .g = VK_COMPONENT_SWIZZLE_IDENTITY,
                    .b = VK_COMPONENT_SWIZZLE_IDENTITY,
                    .a = VK_COMPONENT_SWIZZLE_IDENTITY,
                },
            .subresourceRange =
                {
                    .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                    .baseMipLevel = 0,
                    .levelCount = 1,
                    .baseArrayLayer = 0,
                    .layerCount = 1,
                },
        };
        if (!vk_ok(vkCreateImageView(device_, &scene_image_view_info, nullptr, &scene_image_view_),
                   "vkCreateImageView(scene)")) {
            destroy_render_targets();
            return false;
        }

        const VkFramebufferCreateInfo framebuffer_info = {
            .sType = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .renderPass = render_pass_,
            .attachmentCount = 1,
            .pAttachments = &scene_image_view_,
            .width = swapchain_extent_.width,
            .height = swapchain_extent_.height,
            .layers = 1,
        };
        if (!vk_ok(vkCreateFramebuffer(device_, &framebuffer_info, nullptr, &scene_framebuffer_),
                   "vkCreateFramebuffer(scene)")) {
            destroy_render_targets();
            return false;
        }

        return true;
    }

    [[nodiscard]] bool ensure_swapchain() {
        if (!ready_ || device_ == VK_NULL_HANDLE || vk_surface_ == VK_NULL_HANDLE) {
            return false;
        }

        const uint32_t desired_width = desired_pixel_width();
        const uint32_t desired_height = desired_pixel_height();
        if (!recreate_swapchain_ && swapchain_ != VK_NULL_HANDLE &&
            swapchain_extent_.width == desired_width &&
            swapchain_extent_.height == desired_height) {
            return true;
        }

        if (!vk_ok(vkDeviceWaitIdle(device_), "vkDeviceWaitIdle(recreate_swapchain)")) {
            return false;
        }

        VkSurfaceCapabilitiesKHR capabilities{};
        if (!vk_ok(vkGetPhysicalDeviceSurfaceCapabilitiesKHR(
                       physical_device_, vk_surface_, &capabilities),
                   "vkGetPhysicalDeviceSurfaceCapabilitiesKHR")) {
            return false;
        }

        uint32_t format_count = 0;
        if (!vk_ok(vkGetPhysicalDeviceSurfaceFormatsKHR(
                       physical_device_, vk_surface_, &format_count, nullptr),
                   "vkGetPhysicalDeviceSurfaceFormatsKHR(count)") ||
            format_count == 0) {
            NK_LOG_WARN("VulkanRenderer", "Native surface reported no Vulkan swapchain formats");
            return false;
        }

        std::vector<VkSurfaceFormatKHR> formats(format_count);
        if (!vk_ok(vkGetPhysicalDeviceSurfaceFormatsKHR(
                       physical_device_, vk_surface_, &format_count, formats.data()),
                   "vkGetPhysicalDeviceSurfaceFormatsKHR(list)")) {
            return false;
        }

        uint32_t present_mode_count = 0;
        if (!vk_ok(vkGetPhysicalDeviceSurfacePresentModesKHR(
                       physical_device_, vk_surface_, &present_mode_count, nullptr),
                   "vkGetPhysicalDeviceSurfacePresentModesKHR(count)") ||
            present_mode_count == 0) {
            NK_LOG_WARN("VulkanRenderer", "Native surface reported no Vulkan present modes");
            return false;
        }

        std::vector<VkPresentModeKHR> present_modes(present_mode_count);
        if (!vk_ok(vkGetPhysicalDeviceSurfacePresentModesKHR(
                       physical_device_, vk_surface_, &present_mode_count, present_modes.data()),
                   "vkGetPhysicalDeviceSurfacePresentModesKHR(list)")) {
            return false;
        }

        const auto supported_format = choose_surface_format(physical_device_, formats);
        if (!supported_format) {
            return false;
        }
        const auto chosen_format = *supported_format;
        VkPresentModeKHR chosen_present_mode = VK_PRESENT_MODE_FIFO_KHR;
        if (std::find(present_modes.begin(), present_modes.end(), VK_PRESENT_MODE_MAILBOX_KHR) !=
            present_modes.end()) {
            chosen_present_mode = VK_PRESENT_MODE_MAILBOX_KHR;
        }
        const auto chosen_extent =
            choose_swapchain_extent(capabilities, desired_width, desired_height);
        const auto chosen_transform = choose_surface_transform(capabilities);
        constexpr VkImageUsageFlags required_usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT |
                                                     VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                                                     VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
        if (chosen_extent.width == 0 || chosen_extent.height == 0 || chosen_extent.width > 65535 ||
            chosen_extent.height > 65535 ||
            (capabilities.supportedUsageFlags & required_usage) != required_usage ||
            capabilities.supportedCompositeAlpha == 0) {
            return false;
        }
        VkCompositeAlphaFlagBitsKHR composite_alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
        for (const auto candidate : {VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR,
                                     VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR,
                                     VK_COMPOSITE_ALPHA_POST_MULTIPLIED_BIT_KHR,
                                     VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR}) {
            if ((capabilities.supportedCompositeAlpha & candidate) != 0) {
                composite_alpha = candidate;
                break;
            }
        }

        uint32_t image_count = capabilities.minImageCount + 1;
        if (capabilities.maxImageCount > 0) {
            image_count = std::min(image_count, capabilities.maxImageCount);
        }

        destroy_swapchain();

        const VkSwapchainCreateInfoKHR create_info = {
            .sType = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR,
            .pNext = nullptr,
            .flags = 0,
            .surface = vk_surface_,
            .minImageCount = image_count,
            .imageFormat = chosen_format.format,
            .imageColorSpace = chosen_format.colorSpace,
            .imageExtent = chosen_extent,
            .imageArrayLayers = 1,
            .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                          VK_IMAGE_USAGE_TRANSFER_SRC_BIT,
            .imageSharingMode = VK_SHARING_MODE_EXCLUSIVE,
            .queueFamilyIndexCount = 0,
            .pQueueFamilyIndices = nullptr,
            .preTransform = chosen_transform,
            .compositeAlpha = composite_alpha,
            .presentMode = chosen_present_mode,
            .clipped = VK_TRUE,
            .oldSwapchain = VK_NULL_HANDLE,
        };

        if (!vk_ok(vkCreateSwapchainKHR(device_, &create_info, nullptr, &swapchain_),
                   "vkCreateSwapchainKHR")) {
            return false;
        }

        uint32_t swapchain_image_count = 0;
        if (!vk_ok(vkGetSwapchainImagesKHR(device_, swapchain_, &swapchain_image_count, nullptr),
                   "vkGetSwapchainImagesKHR(count)") ||
            swapchain_image_count == 0) {
            destroy_swapchain();
            return false;
        }

        swapchain_images_.resize(swapchain_image_count);
        if (!vk_ok(vkGetSwapchainImagesKHR(
                       device_, swapchain_, &swapchain_image_count, swapchain_images_.data()),
                   "vkGetSwapchainImagesKHR(list)")) {
            destroy_swapchain();
            return false;
        }

        present_semaphores_.resize(swapchain_images_.size(), VK_NULL_HANDLE);
        const VkSemaphoreCreateInfo semaphore_info{
            .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
        };
        for (auto& semaphore : present_semaphores_) {
            if (!vk_ok(vkCreateSemaphore(device_, &semaphore_info, nullptr, &semaphore),
                       "vkCreateSemaphore(present_image)")) {
                destroy_swapchain();
                return false;
            }
        }

        swapchain_format_ = chosen_format.format;
        swapchain_extent_ = chosen_extent;
        recreate_swapchain_ = false;
        if (!create_render_targets()) {
            destroy_swapchain();
            return false;
        }
        return true;
    }

    [[nodiscard]] uint32_t find_memory_type(uint32_t type_filter,
                                            VkMemoryPropertyFlags properties) const {
        VkPhysicalDeviceMemoryProperties memory_properties{};
        vkGetPhysicalDeviceMemoryProperties(physical_device_, &memory_properties);
        for (uint32_t index = 0; index < memory_properties.memoryTypeCount; ++index) {
            const bool type_matches = (type_filter & (1U << index)) != 0;
            const bool property_matches =
                (memory_properties.memoryTypes[index].propertyFlags & properties) == properties;
            if (type_matches && property_matches) {
                return index;
            }
        }
        return std::numeric_limits<uint32_t>::max();
    }

    [[nodiscard]] bool ensure_staging_buffer(uint32_t width, uint32_t height, VkFormat format) {
        const VkDeviceSize required_size =
            static_cast<VkDeviceSize>(width) * static_cast<VkDeviceSize>(height) * 4;
        const bool need_recreate = staging_buffer_ == VK_NULL_HANDLE ||
                                   staging_buffer_size_ != required_size ||
                                   staging_format_ != format;
        if (!need_recreate) {
            return true;
        }

        destroy_staging_buffer();

        const VkBufferCreateInfo buffer_info = {
            .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .size = required_size,
            .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
            .queueFamilyIndexCount = 0,
            .pQueueFamilyIndices = nullptr,
        };

        if (!vk_ok(vkCreateBuffer(device_, &buffer_info, nullptr, &staging_buffer_),
                   "vkCreateBuffer(staging)")) {
            return false;
        }

        VkMemoryRequirements memory_requirements{};
        vkGetBufferMemoryRequirements(device_, staging_buffer_, &memory_requirements);

        const uint32_t memory_type = find_memory_type(memory_requirements.memoryTypeBits,
                                                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                          VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
        if (memory_type == std::numeric_limits<uint32_t>::max()) {
            NK_LOG_WARN("VulkanRenderer", "No suitable Vulkan memory type was found for staging");
            destroy_staging_buffer();
            return false;
        }

        const VkMemoryAllocateInfo allocate_info = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
            .pNext = nullptr,
            .allocationSize = memory_requirements.size,
            .memoryTypeIndex = memory_type,
        };

        if (!vk_ok(vkAllocateMemory(device_, &allocate_info, nullptr, &staging_buffer_memory_),
                   "vkAllocateMemory(staging)")) {
            destroy_staging_buffer();
            return false;
        }

        if (!vk_ok(vkBindBufferMemory(device_, staging_buffer_, staging_buffer_memory_, 0),
                   "vkBindBufferMemory(staging)")) {
            destroy_staging_buffer();
            return false;
        }

        if (!vk_ok(vkMapMemory(device_,
                               staging_buffer_memory_,
                               0,
                               required_size,
                               0,
                               reinterpret_cast<void**>(&staging_mapped_)),
                   "vkMapMemory(staging)")) {
            destroy_staging_buffer();
            return false;
        }

        staging_buffer_size_ = required_size;
        staging_format_ = format;
        return true;
    }

    void copy_pixels_to_staging(const uint8_t* rgba, uint32_t width, uint32_t height) {
        const std::size_t pixel_bytes =
            static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4;
        if (staging_format_ == VK_FORMAT_B8G8R8A8_UNORM) {
            converted_pixels_.resize(pixel_bytes);
            for (std::size_t offset = 0; offset < pixel_bytes; offset += 4) {
                converted_pixels_[offset + 0] = rgba[offset + 2];
                converted_pixels_[offset + 1] = rgba[offset + 1];
                converted_pixels_[offset + 2] = rgba[offset + 0];
                converted_pixels_[offset + 3] = rgba[offset + 3];
            }
            std::memcpy(staging_mapped_, converted_pixels_.data(), pixel_bytes);
            return;
        }

        std::memcpy(staging_mapped_, rgba, pixel_bytes);
    }

    void destroy_texture_upload_buffer() {
        if (texture_upload_mapped_ != nullptr) {
            vkUnmapMemory(device_, texture_upload_memory_);
        }
        if (texture_upload_buffer_ != VK_NULL_HANDLE) {
            vkDestroyBuffer(device_, texture_upload_buffer_, nullptr);
        }
        if (texture_upload_memory_ != VK_NULL_HANDLE) {
            vkFreeMemory(device_, texture_upload_memory_, nullptr);
        }
        texture_upload_mapped_ = nullptr;
        texture_upload_buffer_ = VK_NULL_HANDLE;
        texture_upload_memory_ = VK_NULL_HANDLE;
        texture_upload_capacity_ = 0;
    }

    [[nodiscard]] bool prepare_texture_uploads() {
        const auto bytes = static_cast<VkDeviceSize>(texture_upload_bytes_.size());
        if (bytes == 0) {
            return true;
        }
        if (bytes > texture_upload_capacity_) {
            destroy_texture_upload_buffer();
            const VkDeviceSize capacity = std::max<VkDeviceSize>(65536, std::bit_ceil(bytes));
            const VkBufferCreateInfo buffer_info{
                .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                .pNext = nullptr,
                .flags = 0,
                .size = capacity,
                .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
                .queueFamilyIndexCount = 0,
                .pQueueFamilyIndices = nullptr,
            };
            if (!vk_ok(vkCreateBuffer(device_, &buffer_info, nullptr, &texture_upload_buffer_),
                       "vkCreateBuffer(texture_batch)")) {
                return false;
            }
            VkMemoryRequirements requirements{};
            vkGetBufferMemoryRequirements(device_, texture_upload_buffer_, &requirements);
            const auto memory_type = find_memory_type(requirements.memoryTypeBits,
                                                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                          VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
            if (memory_type == std::numeric_limits<uint32_t>::max()) {
                destroy_texture_upload_buffer();
                return false;
            }
            const VkMemoryAllocateInfo memory_info{
                .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                .pNext = nullptr,
                .allocationSize = requirements.size,
                .memoryTypeIndex = memory_type,
            };
            if (!vk_ok(vkAllocateMemory(device_, &memory_info, nullptr, &texture_upload_memory_),
                       "vkAllocateMemory(texture_batch)") ||
                !vk_ok(
                    vkBindBufferMemory(device_, texture_upload_buffer_, texture_upload_memory_, 0),
                    "vkBindBufferMemory(texture_batch)")) {
                destroy_texture_upload_buffer();
                return false;
            }
            void* mapped = nullptr;
            if (!vk_ok(vkMapMemory(device_, texture_upload_memory_, 0, capacity, 0, &mapped),
                       "vkMapMemory(texture_batch)")) {
                destroy_texture_upload_buffer();
                return false;
            }
            texture_upload_mapped_ = static_cast<uint8_t*>(mapped);
            texture_upload_capacity_ = capacity;
        }
        std::memcpy(
            texture_upload_mapped_, texture_upload_bytes_.data(), texture_upload_bytes_.size());
        return true;
    }

    void destroy_draw_uniform_buffer() {
        if (draw_uniform_mapped_ != nullptr) {
            vkUnmapMemory(device_, draw_uniform_memory_);
        }
        if (draw_uniform_buffer_ != VK_NULL_HANDLE) {
            vkDestroyBuffer(device_, draw_uniform_buffer_, nullptr);
        }
        if (draw_uniform_memory_ != VK_NULL_HANDLE) {
            vkFreeMemory(device_, draw_uniform_memory_, nullptr);
        }
        draw_uniform_mapped_ = nullptr;
        draw_uniform_buffer_ = VK_NULL_HANDLE;
        draw_uniform_memory_ = VK_NULL_HANDLE;
        draw_uniform_capacity_ = 0;
        path_descriptor_offset_ = 0;
        path_descriptor_range_ = 0;
        clip_descriptor_offset_ = 0;
        clip_descriptor_range_ = 0;
    }

    [[nodiscard]] bool prepare_draw_uniforms() {
        const VkDeviceSize alignment =
            std::max<VkDeviceSize>(1, device_properties_.limits.minUniformBufferOffsetAlignment);
        draw_uniform_stride_ = ((sizeof(DrawUniform) + alignment - 1) / alignment) * alignment;
        if (draw_commands_.size() > std::numeric_limits<uint32_t>::max() / draw_uniform_stride_) {
            return false;
        }
        const VkDeviceSize uniform_bytes = draw_commands_.size() * draw_uniform_stride_;
        if (uniform_bytes == 0) {
            return true;
        }
        if (path_segments_.size() >
                device_properties_.limits.maxStorageBufferRange / sizeof(path_segments_[0]) ||
            buffered_clips_.size() >
                device_properties_.limits.maxStorageBufferRange / sizeof(GpuClip)) {
            return false;
        }
        const VkDeviceSize path_alignment =
            std::max<VkDeviceSize>(16, device_properties_.limits.minStorageBufferOffsetAlignment);
        const VkDeviceSize path_offset =
            ((uniform_bytes + path_alignment - 1) / path_alignment) * path_alignment;
        // A valid dummy range is needed even when no path is drawn: the
        // primitive shader statically uses the storage-buffer binding.
        const VkDeviceSize path_bytes =
            std::max<VkDeviceSize>(16, path_segments_.size() * sizeof(path_segments_[0]));
        const VkDeviceSize clip_offset =
            ((path_offset + path_bytes + path_alignment - 1) / path_alignment) * path_alignment;
        const VkDeviceSize clip_bytes =
            std::max<VkDeviceSize>(sizeof(GpuClip), buffered_clips_.size() * sizeof(GpuClip));
        const VkDeviceSize bytes = clip_offset + clip_bytes;
        const bool recreate_buffer = bytes > draw_uniform_capacity_;
        if (recreate_buffer) {
            destroy_draw_uniform_buffer();
            const VkDeviceSize capacity = std::max<VkDeviceSize>(65536, std::bit_ceil(bytes));
            const VkBufferCreateInfo buffer_info{
                .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
                .pNext = nullptr,
                .flags = 0,
                .size = capacity,
                .usage = VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
                .queueFamilyIndexCount = 0,
                .pQueueFamilyIndices = nullptr,
            };
            if (!vk_ok(vkCreateBuffer(device_, &buffer_info, nullptr, &draw_uniform_buffer_),
                       "vkCreateBuffer(draw_uniform)")) {
                return false;
            }
            VkMemoryRequirements requirements{};
            vkGetBufferMemoryRequirements(device_, draw_uniform_buffer_, &requirements);
            const auto memory_type = find_memory_type(requirements.memoryTypeBits,
                                                      VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT |
                                                          VK_MEMORY_PROPERTY_HOST_COHERENT_BIT);
            if (memory_type == std::numeric_limits<uint32_t>::max()) {
                destroy_draw_uniform_buffer();
                return false;
            }
            const VkMemoryAllocateInfo memory_info{
                .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
                .pNext = nullptr,
                .allocationSize = requirements.size,
                .memoryTypeIndex = memory_type,
            };
            if (!vk_ok(vkAllocateMemory(device_, &memory_info, nullptr, &draw_uniform_memory_),
                       "vkAllocateMemory(draw_uniform)") ||
                !vk_ok(vkBindBufferMemory(device_, draw_uniform_buffer_, draw_uniform_memory_, 0),
                       "vkBindBufferMemory(draw_uniform)")) {
                destroy_draw_uniform_buffer();
                return false;
            }
            void* mapped = nullptr;
            if (!vk_ok(vkMapMemory(device_, draw_uniform_memory_, 0, capacity, 0, &mapped),
                       "vkMapMemory(draw_uniform)")) {
                destroy_draw_uniform_buffer();
                return false;
            }
            draw_uniform_mapped_ = static_cast<uint8_t*>(mapped);
            draw_uniform_capacity_ = capacity;
        }
        if (recreate_buffer || path_descriptor_offset_ != path_offset ||
            path_descriptor_range_ != path_bytes || clip_descriptor_offset_ != clip_offset ||
            clip_descriptor_range_ != clip_bytes) {
            const std::array<VkDescriptorBufferInfo, 3> descriptors{{
                {draw_uniform_buffer_, 0, sizeof(DrawUniform)},
                {draw_uniform_buffer_, path_offset, path_bytes},
                {draw_uniform_buffer_, clip_offset, clip_bytes},
            }};
            const std::array<VkWriteDescriptorSet, 3> writes{{
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .pNext = nullptr,
                 .dstSet = draw_uniform_set_,
                 .dstBinding = 0,
                 .dstArrayElement = 0,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC,
                 .pImageInfo = nullptr,
                 .pBufferInfo = &descriptors[0],
                 .pTexelBufferView = nullptr},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .pNext = nullptr,
                 .dstSet = draw_uniform_set_,
                 .dstBinding = 1,
                 .dstArrayElement = 0,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                 .pImageInfo = nullptr,
                 .pBufferInfo = &descriptors[1],
                 .pTexelBufferView = nullptr},
                {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
                 .pNext = nullptr,
                 .dstSet = draw_uniform_set_,
                 .dstBinding = 2,
                 .dstArrayElement = 0,
                 .descriptorCount = 1,
                 .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
                 .pImageInfo = nullptr,
                 .pBufferInfo = &descriptors[2],
                 .pTexelBufferView = nullptr},
            }};
            vkUpdateDescriptorSets(
                device_, static_cast<uint32_t>(writes.size()), writes.data(), 0, nullptr);
            path_descriptor_offset_ = path_offset;
            path_descriptor_range_ = path_bytes;
            clip_descriptor_offset_ = clip_offset;
            clip_descriptor_range_ = clip_bytes;
        }
        if (path_segments_.empty()) {
            std::memset(
                draw_uniform_mapped_ + path_offset, 0, static_cast<std::size_t>(path_bytes));
        } else {
            std::memcpy(draw_uniform_mapped_ + path_offset,
                        path_segments_.data(),
                        static_cast<std::size_t>(path_bytes));
        }
        if (buffered_clips_.empty()) {
            std::memset(
                draw_uniform_mapped_ + clip_offset, 0, static_cast<std::size_t>(clip_bytes));
        } else {
            std::memcpy(draw_uniform_mapped_ + clip_offset,
                        buffered_clips_.data(),
                        static_cast<std::size_t>(clip_bytes));
        }
        for (std::size_t index = 0; index < draw_commands_.size(); ++index) {
            const auto& command = draw_commands_[index];
            DrawUniform uniform{.world = gpu_affine(command.transform, scale_factor_), .clips = {}};
            if (command.kind == DrawCommandKind::Primitive) {
                const auto& primitive = primitive_commands_[command.command_index];
                uniform.ranges[0] = primitive.first_segment;
                uniform.ranges[1] = primitive.segment_count;
            }
            uniform.ranges[2] = command.first_clip;
            uniform.ranges[3] = command.clip_count;
            for (std::size_t clip = 0; clip < kMaxClipDepth; ++clip) {
                const auto inverse = inverse_affine(command.clip_transforms[clip]);
                if (!valid_affine(inverse) || !std::isfinite(inverse.m31 * scale_factor_) ||
                    !std::isfinite(inverse.m32 * scale_factor_)) {
                    return false;
                }
                uniform.clips[clip] = gpu_affine(inverse, scale_factor_);
            }
            std::memcpy(
                draw_uniform_mapped_ + index * draw_uniform_stride_, &uniform, sizeof(uniform));
        }
        return true;
    }

    [[nodiscard]] bool
    allocate_texture_image(uint32_t width, uint32_t height, TextureCacheEntry& entry) {
        if (width > device_properties_.limits.maxImageDimension2D ||
            height > device_properties_.limits.maxImageDimension2D) {
            return false;
        }
        const VkImageCreateInfo image_info = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .imageType = VK_IMAGE_TYPE_2D,
            .format = VK_FORMAT_R8G8B8A8_UNORM,
            .extent = {width, height, 1},
            .mipLevels = 1,
            .arrayLayers = 1,
            .samples = VK_SAMPLE_COUNT_1_BIT,
            .tiling = VK_IMAGE_TILING_OPTIMAL,
            .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT,
            .sharingMode = VK_SHARING_MODE_EXCLUSIVE,
            .queueFamilyIndexCount = 0,
            .pQueueFamilyIndices = nullptr,
            .initialLayout = VK_IMAGE_LAYOUT_UNDEFINED,
        };
        if (!vk_ok(vkCreateImage(device_, &image_info, nullptr, &entry.image), "vkCreateImage")) {
            return false;
        }

        VkMemoryRequirements memory_requirements{};
        vkGetImageMemoryRequirements(device_, entry.image, &memory_requirements);
        const uint32_t memory_type = find_memory_type(memory_requirements.memoryTypeBits,
                                                      VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (memory_type == std::numeric_limits<uint32_t>::max()) {
            NK_LOG_WARN("VulkanRenderer",
                        "No device-local memory type available for texture image");
            destroy_texture_entry(entry);
            return false;
        }

        if (!reserve_texture_bytes(memory_requirements.size)) {
            destroy_texture_entry(entry);
            return false;
        }
        const VkMemoryAllocateInfo allocate_info = {
            .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
            .pNext = nullptr,
            .allocationSize = memory_requirements.size,
            .memoryTypeIndex = memory_type,
        };
        if (!vk_ok(vkAllocateMemory(device_, &allocate_info, nullptr, &entry.memory),
                   "vkAllocateMemory(texture_image)")) {
            destroy_texture_entry(entry);
            return false;
        }

        entry.allocated_bytes = memory_requirements.size;
        texture_cache_bytes_ += entry.allocated_bytes;
        ++last_hotspot_counters_.texture_allocation_count;

        if (!vk_ok(vkBindImageMemory(device_, entry.image, entry.memory, 0), "vkBindImageMemory")) {
            destroy_texture_entry(entry);
            return false;
        }

        const VkImageViewCreateInfo image_view_info = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO,
            .pNext = nullptr,
            .flags = 0,
            .image = entry.image,
            .viewType = VK_IMAGE_VIEW_TYPE_2D,
            .format = VK_FORMAT_R8G8B8A8_UNORM,
            .components =
                {
                    .r = VK_COMPONENT_SWIZZLE_IDENTITY,
                    .g = VK_COMPONENT_SWIZZLE_IDENTITY,
                    .b = VK_COMPONENT_SWIZZLE_IDENTITY,
                    .a = VK_COMPONENT_SWIZZLE_IDENTITY,
                },
            .subresourceRange =
                {
                    .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                    .baseMipLevel = 0,
                    .levelCount = 1,
                    .baseArrayLayer = 0,
                    .layerCount = 1,
                },
        };
        if (!vk_ok(vkCreateImageView(device_, &image_view_info, nullptr, &entry.image_view),
                   "vkCreateImageView(texture)")) {
            destroy_texture_entry(entry);
            return false;
        }

        return true;
    }

    [[nodiscard]] bool upload_texture_rgba(const uint8_t* rgba,
                                           uint32_t width,
                                           uint32_t height,
                                           TextureCacheEntry& entry) {
        // Validate dimensions before allocation and overflow-prone multiplication.
        if (width == 0 || height == 0 || width > kTextureCacheMaxBytes / 4 ||
            height > kTextureCacheMaxBytes / (static_cast<VkDeviceSize>(width) * 4)) {
            return false;
        }
        const auto bytes = static_cast<std::size_t>(width) * height * 4;
        if (texture_upload_bytes_.size() > kTextureCacheMaxBytes - bytes) {
            return false;
        }
        if (entry.image == VK_NULL_HANDLE && !allocate_texture_image(width, height, entry)) {
            return false;
        }
        const auto offset = texture_upload_bytes_.size();
        texture_upload_bytes_.insert(texture_upload_bytes_.end(), rgba, rgba + bytes);
        pending_uploads_.push_back({&entry, static_cast<VkDeviceSize>(offset), width, height});
        entry.upload_frame = frame_serial_;
        entry.content_valid = false;
        last_hotspot_counters_.texture_upload_byte_count += bytes;
        return true;
    }

    void record_texture_uploads() {
        for (const auto& upload : pending_uploads_) {
            const auto& entry = *upload.entry;
            VkImageMemoryBarrier barrier{
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask =
                    entry.initialized ? VkAccessFlags{VK_ACCESS_SHADER_READ_BIT} : VkAccessFlags{0},
                .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                .oldLayout = entry.initialized ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL
                                               : VK_IMAGE_LAYOUT_UNDEFINED,
                .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = entry.image,
                .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1},
            };
            vkCmdPipelineBarrier(command_buffer_,
                                 entry.initialized ? VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT
                                                   : VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                 VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 0,
                                 0,
                                 nullptr,
                                 0,
                                 nullptr,
                                 1,
                                 &barrier);
            const VkBufferImageCopy region{
                .bufferOffset = upload.offset,
                .bufferRowLength = 0,
                .bufferImageHeight = 0,
                .imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                .imageOffset = {0, 0, 0},
                .imageExtent = {upload.width, upload.height, 1},
            };
            vkCmdCopyBufferToImage(command_buffer_,
                                   texture_upload_buffer_,
                                   entry.image,
                                   VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                   1,
                                   &region);
            barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
            barrier.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
            barrier.oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
            barrier.newLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
            vkCmdPipelineBarrier(command_buffer_,
                                 VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                                 0,
                                 0,
                                 nullptr,
                                 0,
                                 nullptr,
                                 1,
                                 &barrier);
        }
    }

    [[nodiscard]] TextureCacheEntry* upload_image_texture(const ImageCommand& command) {
        if (device_ == VK_NULL_HANDLE || command.pixel_data == nullptr || command.src_width <= 0 ||
            command.src_height <= 0) {
            return nullptr;
        }
        const auto width = static_cast<std::size_t>(command.src_width);
        const auto height = static_cast<std::size_t>(command.src_height);
        if (width > kTextureCacheMaxBytes / 4 || height > kTextureCacheMaxBytes / (width * 4)) {
            return nullptr;
        }
        const std::size_t bytes = width * height * 4;
        const auto content_hash =
            command.revision
                ? 0
                : hash_bytes(reinterpret_cast<const uint8_t*>(command.pixel_data), bytes);
        const ImageTextureCacheKey key{command.pixel_data, command.src_width, command.src_height};
        if (!image_texture_cache_.contains(key) &&
            !make_texture_slot(image_texture_cache_, kImageTextureCacheMaxEntries)) {
            return nullptr;
        }
        auto [it, inserted] = image_texture_cache_.try_emplace(key);
        auto& entry = it->second;
        entry.last_used_frame = frame_serial_;
        if (!inserted && entry.image != VK_NULL_HANDLE && entry.content_hash == content_hash &&
            entry.revision == command.revision &&
            ((entry.content_valid && entry.upload_frame == 0) ||
             entry.upload_frame == frame_serial_)) {
            ++last_hotspot_counters_.image_texture_cache_hit_count;
            return &entry;
        }
        image_upload_buffer_.resize(bytes);
        for (std::size_t index = 0; index < width * height; ++index) {
            const uint32_t pixel = command.pixel_data[index];
            image_upload_buffer_[index * 4] = static_cast<uint8_t>(pixel >> 16);
            image_upload_buffer_[index * 4 + 1] = static_cast<uint8_t>(pixel >> 8);
            image_upload_buffer_[index * 4 + 2] = static_cast<uint8_t>(pixel);
            image_upload_buffer_[index * 4 + 3] = static_cast<uint8_t>(pixel >> 24);
        }
        if (!upload_texture_rgba(image_upload_buffer_.data(),
                                 static_cast<uint32_t>(width),
                                 static_cast<uint32_t>(height),
                                 entry) ||
            !ensure_texture_descriptor_sets(entry, true)) {
            return nullptr;
        }
        entry.content_hash = content_hash;
        entry.revision = command.revision;
        ++last_hotspot_counters_.image_texture_upload_count;
        return &entry;
    }

    [[nodiscard]] TextureCacheEntry* upload_text_texture(const TextCommand& command) {
        if (device_ == VK_NULL_HANDLE || command.shaped_text == nullptr ||
            command.shaped_text->bitmap_data() == nullptr ||
            command.shaped_text->bitmap_width() <= 0 || command.shaped_text->bitmap_height() <= 0) {
            return nullptr;
        }
        const auto& shaped = command.shaped_text;
        const TextTextureCacheKey key{
            shaped.get(), shaped->bitmap_data(), shaped->bitmap_width(), shaped->bitmap_height()};
        if (!text_texture_cache_.contains(key) &&
            !make_texture_slot(text_texture_cache_, kTextTextureCacheMaxEntries)) {
            return nullptr;
        }
        auto [it, inserted] = text_texture_cache_.try_emplace(key);
        auto& entry = it->second;
        entry.last_used_frame = frame_serial_;
        if (!inserted && entry.image != VK_NULL_HANDLE &&
            ((entry.content_valid && entry.upload_frame == 0) ||
             entry.upload_frame == frame_serial_)) {
            ++last_hotspot_counters_.text_texture_cache_hit_count;
            return &entry;
        }
        entry.shaped_text = shaped;
        if (!upload_texture_rgba(shaped->bitmap_data(),
                                 static_cast<uint32_t>(shaped->bitmap_width()),
                                 static_cast<uint32_t>(shaped->bitmap_height()),
                                 entry) ||
            !ensure_texture_descriptor_sets(entry, false)) {
            return nullptr;
        }
        ++last_hotspot_counters_.text_texture_upload_count;
        return &entry;
    }

    std::shared_ptr<ShapedText> shape_text_node(const TextNode& text_node) {
        if (text_shaper_ == nullptr || text_node.text().empty()) {
            return nullptr;
        }

        auto font = renderer_font_for_shape(text_node.font(), scale_factor_);
        const auto color = text_node.text_color();
#if defined(_WIN32)
        const float max_width = text_node.max_width();
#else
        const float max_width = text_node.max_width() * scale_factor_;
#endif
        TextKey key{
            .text = text_node.text(),
            .family = font.family,
            .size = font.size,
            .weight = static_cast<int>(font.weight),
            .style = static_cast<int>(font.style),
            .r = color.r,
            .g = color.g,
            .b = color.b,
            .a = color.a,
            .scale = scale_factor_,
            .max_width = max_width,
        };

        if (auto it = shaped_text_cache_.find(key); it != shaped_text_cache_.end()) {
            ++last_hotspot_counters_.text_shape_cache_hit_count;
            return it->second;
        }

        if (shaped_text_cache_.size() >= 1024) {
            shaped_text_cache_.clear();
        }

        auto shaped = std::make_shared<ShapedText>(
            max_width > 0.0F ? text_shaper_->shape_wrapped(text_node.text(), font, color, max_width)
                             : text_shaper_->shape(text_node.text(), font, color));
        shaped_text_cache_[key] = shaped;
        ++last_hotspot_counters_.text_shape_count;
        return shaped;
    }

    [[nodiscard]] bool ensure_draw_textures_ready() {
        // Rendering a replacement scene in the same frame discards an
        // unsubmitted batch. Only entries in the new batch may be cache hits
        // by upload_frame; initialized contents are tracked separately.
        for (auto& upload : pending_uploads_) {
            upload.entry->upload_frame = 0;
        }
        pending_uploads_.clear();
        texture_upload_bytes_.clear();
        draw_textures_.clear();
        draw_descriptor_sets_.clear();
        draw_textures_.reserve(draw_commands_.size());
        draw_descriptor_sets_.reserve(draw_commands_.size());

        for (const auto& draw_command : draw_commands_) {
            switch (draw_command.kind) {
            case DrawCommandKind::Primitive:
                draw_textures_.push_back(nullptr);
                draw_descriptor_sets_.push_back(VK_NULL_HANDLE);
                break;
            case DrawCommandKind::Image: {
                auto* texture = upload_image_texture(image_commands_[draw_command.command_index]);
                if (texture == nullptr) {
                    return false;
                }
                draw_textures_.push_back(texture);
                draw_descriptor_sets_.push_back(
                    image_commands_[draw_command.command_index].scale_mode == ScaleMode::Bilinear
                        ? texture->linear_descriptor_set
                        : texture->nearest_descriptor_set);
                break;
            }
            case DrawCommandKind::Text: {
                auto* texture = upload_text_texture(text_commands_[draw_command.command_index]);
                if (texture == nullptr) {
                    return false;
                }
                draw_textures_.push_back(texture);
                draw_descriptor_sets_.push_back(texture->nearest_descriptor_set);
                break;
            }
            }
        }
        return true;
    }

    [[nodiscard]] bool create_texture_descriptor_set(VkDescriptorSet& descriptor_set,
                                                     VkImageView image_view,
                                                     VkSampler sampler) {
        const VkDescriptorSetAllocateInfo allocate_info = {
            .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
            .pNext = nullptr,
            .descriptorPool = descriptor_pool_,
            .descriptorSetCount = 1,
            .pSetLayouts = &descriptor_set_layout_,
        };
        if (!vk_ok(vkAllocateDescriptorSets(device_, &allocate_info, &descriptor_set),
                   "vkAllocateDescriptorSets")) {
            return false;
        }

        const VkDescriptorImageInfo image_info = {
            .sampler = sampler,
            .imageView = image_view,
            .imageLayout = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL,
        };
        const VkWriteDescriptorSet descriptor_write = {
            .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
            .pNext = nullptr,
            .dstSet = descriptor_set,
            .dstBinding = 0,
            .dstArrayElement = 0,
            .descriptorCount = 1,
            .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER,
            .pImageInfo = &image_info,
            .pBufferInfo = nullptr,
            .pTexelBufferView = nullptr,
        };
        vkUpdateDescriptorSets(device_, 1, &descriptor_write, 0, nullptr);
        return true;
    }

    void transition_scene_image(VkCommandBuffer command_buffer,
                                VkImageLayout old_layout,
                                VkImageLayout new_layout,
                                VkAccessFlags src_access,
                                VkAccessFlags dst_access,
                                VkPipelineStageFlags src_stage,
                                VkPipelineStageFlags dst_stage) {
        const VkImageMemoryBarrier barrier = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = src_access,
            .dstAccessMask = dst_access,
            .oldLayout = old_layout,
            .newLayout = new_layout,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = scene_image_,
            .subresourceRange =
                {
                    .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                    .baseMipLevel = 0,
                    .levelCount = 1,
                    .baseArrayLayer = 0,
                    .layerCount = 1,
                },
        };
        vkCmdPipelineBarrier(
            command_buffer, src_stage, dst_stage, 0, 0, nullptr, 0, nullptr, 1, &barrier);
        scene_layout_ = new_layout;
    }

    [[nodiscard]] bool ensure_texture_descriptor_sets(TextureCacheEntry& entry, bool allow_linear) {
        if (entry.image_view == VK_NULL_HANDLE) {
            return false;
        }

        if (entry.nearest_descriptor_set == VK_NULL_HANDLE &&
            !create_texture_descriptor_set(
                entry.nearest_descriptor_set, entry.image_view, nearest_sampler_)) {
            return false;
        }

        if (allow_linear && entry.linear_descriptor_set == VK_NULL_HANDLE &&
            !create_texture_descriptor_set(
                entry.linear_descriptor_set, entry.image_view, linear_sampler_)) {
            return false;
        }

        return true;
    }

    [[nodiscard]] bool
    record_software_upload_commands(uint32_t image_index, uint32_t width, uint32_t height) {
        const VkCommandBufferBeginInfo begin_info = {
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
            .pNext = nullptr,
            .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
            .pInheritanceInfo = nullptr,
        };
        if (!vk_ok(vkBeginCommandBuffer(command_buffer_, &begin_info), "vkBeginCommandBuffer")) {
            return false;
        }

        const VkImageMemoryBarrier to_transfer = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = 0,
            .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
            .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = swapchain_images_[image_index],
            .subresourceRange =
                {
                    .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                    .baseMipLevel = 0,
                    .levelCount = 1,
                    .baseArrayLayer = 0,
                    .layerCount = 1,
                },
        };
        vkCmdPipelineBarrier(command_buffer_,
                             VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_TRANSFER_BIT,
                             0,
                             0,
                             nullptr,
                             0,
                             nullptr,
                             1,
                             &to_transfer);

        const VkBufferImageCopy region = {
            .bufferOffset = 0,
            .bufferRowLength = 0,
            .bufferImageHeight = 0,
            .imageSubresource =
                {
                    .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                    .mipLevel = 0,
                    .baseArrayLayer = 0,
                    .layerCount = 1,
                },
            .imageOffset = {0, 0, 0},
            .imageExtent = {width, height, 1},
        };
        vkCmdCopyBufferToImage(command_buffer_,
                               staging_buffer_,
                               swapchain_images_[image_index],
                               VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                               1,
                               &region);

        const VkImageMemoryBarrier to_present = {
            .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
            .pNext = nullptr,
            .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
            .dstAccessMask = 0,
            .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
            .newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
            .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
            .image = swapchain_images_[image_index],
            .subresourceRange =
                {
                    .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                    .baseMipLevel = 0,
                    .levelCount = 1,
                    .baseArrayLayer = 0,
                    .layerCount = 1,
                },
        };
        vkCmdPipelineBarrier(command_buffer_,
                             VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                             0,
                             0,
                             nullptr,
                             0,
                             nullptr,
                             1,
                             &to_present);

        return vk_ok(vkEndCommandBuffer(command_buffer_), "vkEndCommandBuffer");
    }

    [[nodiscard]] bool record_gpu_draw_commands(uint32_t image_index) {
        if (image_index >= swapchain_images_.size() ||
            image_index >= swapchain_framebuffers_.size()) {
            return false;
        }
        if (scene_framebuffer_ == VK_NULL_HANDLE || scene_image_ == VK_NULL_HANDLE) {
            return false;
        }

        const VkCommandBufferBeginInfo begin_info = {
            .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
            .pNext = nullptr,
            .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT,
            .pInheritanceInfo = nullptr,
        };
        if (!vk_ok(vkBeginCommandBuffer(command_buffer_, &begin_info), "vkBeginCommandBuffer")) {
            return false;
        }

        record_texture_uploads();

        const bool full_redraw = full_redraw_ || !scene_initialized_ || damage_regions_.empty();
        const VkClearColorValue clear_color = {.float32 = {1.0F, 1.0F, 1.0F, 1.0F}};
        const VkImageSubresourceRange scene_range = {
            .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
            .baseMipLevel = 0,
            .levelCount = 1,
            .baseArrayLayer = 0,
            .layerCount = 1,
        };

        const bool copy_back_full_redraw = full_redraw && should_copy_back_full_redraw();
        std::size_t gpu_draw_call_count = 0;
        last_hotspot_counters_.gpu_replayed_command_count = 0;
        last_hotspot_counters_.gpu_skipped_command_count = 0;
        if (full_redraw && !copy_back_full_redraw) {
            last_hotspot_counters_.gpu_swapchain_copy_count = 0;
            last_hotspot_counters_.gpu_present_path = GpuPresentPath::FullRedrawDirect;
            last_hotspot_counters_.gpu_present_tradeoff = GpuPresentTradeoff::BandwidthFavored;
            if (scene_layout_ == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL) {
                transition_scene_image(
                    command_buffer_,
                    scene_layout_,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    (VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT),
                    VK_ACCESS_TRANSFER_WRITE_BIT,
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT);
            } else if (scene_layout_ == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL) {
                transition_scene_image(command_buffer_,
                                       scene_layout_,
                                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                       VK_ACCESS_TRANSFER_READ_BIT,
                                       VK_ACCESS_TRANSFER_WRITE_BIT,
                                       VK_PIPELINE_STAGE_TRANSFER_BIT,
                                       VK_PIPELINE_STAGE_TRANSFER_BIT);
            } else if (scene_layout_ != VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL) {
                transition_scene_image(command_buffer_,
                                       scene_layout_,
                                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                       0,
                                       VK_ACCESS_TRANSFER_WRITE_BIT,
                                       VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                       VK_PIPELINE_STAGE_TRANSFER_BIT);
            }

            vkCmdClearColorImage(command_buffer_,
                                 scene_image_,
                                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                 &clear_color,
                                 1,
                                 &scene_range);
            transition_scene_image(
                command_buffer_,
                scene_layout_,
                VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                VK_ACCESS_TRANSFER_WRITE_BIT,
                (VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT),
                VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
            gpu_draw_call_count += record_draw_commands_for_target(scene_framebuffer_, true);
            scene_initialized_ = true;

            const VkImageMemoryBarrier swapchain_to_transfer = {
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = 0,
                .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = swapchain_images_[image_index],
                .subresourceRange =
                    {
                        .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                        .baseMipLevel = 0,
                        .levelCount = 1,
                        .baseArrayLayer = 0,
                        .layerCount = 1,
                    },
            };
            vkCmdPipelineBarrier(command_buffer_,
                                 VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 0,
                                 0,
                                 nullptr,
                                 0,
                                 nullptr,
                                 1,
                                 &swapchain_to_transfer);
            vkCmdClearColorImage(command_buffer_,
                                 swapchain_images_[image_index],
                                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                 &clear_color,
                                 1,
                                 &scene_range);

            const VkImageMemoryBarrier swapchain_to_attachment = {
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                .dstAccessMask =
                    (VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT),
                .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = swapchain_images_[image_index],
                .subresourceRange =
                    {
                        .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                        .baseMipLevel = 0,
                        .levelCount = 1,
                        .baseArrayLayer = 0,
                        .layerCount = 1,
                    },
            };
            vkCmdPipelineBarrier(command_buffer_,
                                 VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                 0,
                                 0,
                                 nullptr,
                                 0,
                                 nullptr,
                                 1,
                                 &swapchain_to_attachment);

            gpu_draw_call_count +=
                record_draw_commands_for_target(swapchain_framebuffers_[image_index], true);
            const VkImageMemoryBarrier swapchain_to_present = {
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask =
                    (VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT),
                .dstAccessMask = 0,
                .oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                .newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = swapchain_images_[image_index],
                .subresourceRange =
                    {
                        .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                        .baseMipLevel = 0,
                        .levelCount = 1,
                        .baseArrayLayer = 0,
                        .layerCount = 1,
                    },
            };
            vkCmdPipelineBarrier(command_buffer_,
                                 VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                 VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                                 0,
                                 0,
                                 nullptr,
                                 0,
                                 nullptr,
                                 1,
                                 &swapchain_to_present);
        } else if (full_redraw) {
            last_hotspot_counters_.gpu_swapchain_copy_count = 1;
            last_hotspot_counters_.gpu_present_path = GpuPresentPath::FullRedrawCopyBack;
            last_hotspot_counters_.gpu_present_tradeoff = GpuPresentTradeoff::DrawFavored;

            const VkImageMemoryBarrier swapchain_to_transfer = {
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = 0,
                .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = swapchain_images_[image_index],
                .subresourceRange =
                    {
                        .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                        .baseMipLevel = 0,
                        .levelCount = 1,
                        .baseArrayLayer = 0,
                        .layerCount = 1,
                    },
            };
            vkCmdPipelineBarrier(command_buffer_,
                                 VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 0,
                                 0,
                                 nullptr,
                                 0,
                                 nullptr,
                                 1,
                                 &swapchain_to_transfer);
            vkCmdClearColorImage(command_buffer_,
                                 swapchain_images_[image_index],
                                 VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                 &clear_color,
                                 1,
                                 &scene_range);

            const VkImageMemoryBarrier swapchain_to_attachment = {
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                .dstAccessMask =
                    (VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT),
                .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                .newLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = swapchain_images_[image_index],
                .subresourceRange =
                    {
                        .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                        .baseMipLevel = 0,
                        .levelCount = 1,
                        .baseArrayLayer = 0,
                        .layerCount = 1,
                    },
            };
            vkCmdPipelineBarrier(command_buffer_,
                                 VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                 0,
                                 0,
                                 nullptr,
                                 0,
                                 nullptr,
                                 1,
                                 &swapchain_to_attachment);
            gpu_draw_call_count =
                record_draw_commands_for_target(swapchain_framebuffers_[image_index], true);

            const VkImageMemoryBarrier swapchain_to_source = {
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask =
                    (VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT),
                .dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                .newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = swapchain_images_[image_index],
                .subresourceRange =
                    {
                        .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                        .baseMipLevel = 0,
                        .levelCount = 1,
                        .baseArrayLayer = 0,
                        .layerCount = 1,
                    },
            };
            vkCmdPipelineBarrier(command_buffer_,
                                 VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                                 VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 0,
                                 0,
                                 nullptr,
                                 0,
                                 nullptr,
                                 1,
                                 &swapchain_to_source);

            if (scene_layout_ == VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL) {
                transition_scene_image(
                    command_buffer_,
                    scene_layout_,
                    VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                    (VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT),
                    VK_ACCESS_TRANSFER_WRITE_BIT,
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                    VK_PIPELINE_STAGE_TRANSFER_BIT);
            } else if (scene_layout_ == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL) {
                transition_scene_image(command_buffer_,
                                       scene_layout_,
                                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                       VK_ACCESS_TRANSFER_READ_BIT,
                                       VK_ACCESS_TRANSFER_WRITE_BIT,
                                       VK_PIPELINE_STAGE_TRANSFER_BIT,
                                       VK_PIPELINE_STAGE_TRANSFER_BIT);
            } else if (scene_layout_ != VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL) {
                transition_scene_image(command_buffer_,
                                       scene_layout_,
                                       VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                                       0,
                                       VK_ACCESS_TRANSFER_WRITE_BIT,
                                       VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                                       VK_PIPELINE_STAGE_TRANSFER_BIT);
            }

            const VkImageCopy copy_region = {
                .srcSubresource =
                    {
                        .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                        .mipLevel = 0,
                        .baseArrayLayer = 0,
                        .layerCount = 1,
                    },
                .srcOffset = {0, 0, 0},
                .dstSubresource =
                    {
                        .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                        .mipLevel = 0,
                        .baseArrayLayer = 0,
                        .layerCount = 1,
                    },
                .dstOffset = {0, 0, 0},
                .extent = {swapchain_extent_.width, swapchain_extent_.height, 1},
            };
            vkCmdCopyImage(command_buffer_,
                           swapchain_images_[image_index],
                           VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           scene_image_,
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                           1,
                           &copy_region);
            scene_initialized_ = true;

            const VkImageMemoryBarrier swapchain_to_present = {
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT,
                .dstAccessMask = 0,
                .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                .newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = swapchain_images_[image_index],
                .subresourceRange =
                    {
                        .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                        .baseMipLevel = 0,
                        .levelCount = 1,
                        .baseArrayLayer = 0,
                        .layerCount = 1,
                    },
            };
            vkCmdPipelineBarrier(command_buffer_,
                                 VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                                 0,
                                 0,
                                 nullptr,
                                 0,
                                 nullptr,
                                 1,
                                 &swapchain_to_present);
        } else {
            last_hotspot_counters_.gpu_swapchain_copy_count = 1;
            last_hotspot_counters_.gpu_present_path = GpuPresentPath::PartialRedrawCopy;
            last_hotspot_counters_.gpu_present_tradeoff = GpuPresentTradeoff::DrawFavored;
            if (scene_layout_ == VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL) {
                transition_scene_image(
                    command_buffer_,
                    scene_layout_,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_ACCESS_TRANSFER_READ_BIT,
                    (VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT),
                    VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
            } else if (scene_layout_ == VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL) {
                transition_scene_image(
                    command_buffer_,
                    scene_layout_,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    VK_ACCESS_TRANSFER_WRITE_BIT,
                    (VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT),
                    VK_PIPELINE_STAGE_TRANSFER_BIT,
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
            } else if (scene_layout_ != VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL) {
                transition_scene_image(
                    command_buffer_,
                    scene_layout_,
                    VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL,
                    0,
                    (VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT),
                    VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT,
                    VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT);
            }
            gpu_draw_call_count = record_draw_commands_for_target(scene_framebuffer_, false);
            scene_initialized_ = true;

            transition_scene_image(
                command_buffer_,
                scene_layout_,
                VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                (VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT),
                VK_ACCESS_TRANSFER_READ_BIT,
                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_PIPELINE_STAGE_TRANSFER_BIT);

            const VkImageMemoryBarrier swapchain_to_transfer = {
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = 0,
                .dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED,
                .newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = swapchain_images_[image_index],
                .subresourceRange =
                    {
                        .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                        .baseMipLevel = 0,
                        .levelCount = 1,
                        .baseArrayLayer = 0,
                        .layerCount = 1,
                    },
            };
            vkCmdPipelineBarrier(command_buffer_,
                                 VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 0,
                                 0,
                                 nullptr,
                                 0,
                                 nullptr,
                                 1,
                                 &swapchain_to_transfer);

            const VkImageCopy copy_region = {
                .srcSubresource =
                    {
                        .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                        .mipLevel = 0,
                        .baseArrayLayer = 0,
                        .layerCount = 1,
                    },
                .srcOffset = {0, 0, 0},
                .dstSubresource =
                    {
                        .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                        .mipLevel = 0,
                        .baseArrayLayer = 0,
                        .layerCount = 1,
                    },
                .dstOffset = {0, 0, 0},
                .extent = {swapchain_extent_.width, swapchain_extent_.height, 1},
            };
            vkCmdCopyImage(command_buffer_,
                           scene_image_,
                           VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                           swapchain_images_[image_index],
                           VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                           1,
                           &copy_region);

            const VkImageMemoryBarrier swapchain_to_present = {
                .sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER,
                .pNext = nullptr,
                .srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT,
                .dstAccessMask = 0,
                .oldLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                .newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR,
                .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                .image = swapchain_images_[image_index],
                .subresourceRange =
                    {
                        .aspectMask = VK_IMAGE_ASPECT_COLOR_BIT,
                        .baseMipLevel = 0,
                        .levelCount = 1,
                        .baseArrayLayer = 0,
                        .layerCount = 1,
                    },
            };
            vkCmdPipelineBarrier(command_buffer_,
                                 VK_PIPELINE_STAGE_TRANSFER_BIT,
                                 VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                                 0,
                                 0,
                                 nullptr,
                                 0,
                                 nullptr,
                                 1,
                                 &swapchain_to_present);
        }

        last_hotspot_counters_.gpu_draw_call_count = gpu_draw_call_count;

        return vk_ok(vkEndCommandBuffer(command_buffer_), "vkEndCommandBuffer");
    }

    [[nodiscard]] bool ensure_software_frame() {
        if (!software_frame_rendered_) {
            if (last_root_ == nullptr) {
                return false;
            }
            software_->render(*last_root_);
            software_frame_rendered_ = true;
            const auto preserved = last_hotspot_counters_;
            auto counters = software_->last_hotspot_counters();
            counters.damage_region_count = preserved.damage_region_count;
            counters.gpu_draw_call_count = preserved.gpu_draw_call_count;
            counters.gpu_replayed_command_count = preserved.gpu_replayed_command_count;
            counters.gpu_skipped_command_count = preserved.gpu_skipped_command_count;
            counters.gpu_present_region_count = preserved.gpu_present_region_count;
            counters.gpu_swapchain_copy_count = preserved.gpu_swapchain_copy_count;
            counters.gpu_viewport_pixel_count = preserved.gpu_viewport_pixel_count;
            counters.gpu_estimated_draw_pixel_count = preserved.gpu_estimated_draw_pixel_count;
            counters.gpu_present_path = preserved.gpu_present_path;
            counters.gpu_present_tradeoff = preserved.gpu_present_tradeoff;
            counters.texture_allocation_count = preserved.texture_allocation_count;
            counters.texture_upload_byte_count = preserved.texture_upload_byte_count;
            counters.texture_upload_batch_count = preserved.texture_upload_batch_count;
            counters.texture_cache_byte_count = static_cast<std::size_t>(texture_cache_bytes_);
            last_hotspot_counters_ = counters;
        }

        if (!software_frame_finalized_) {
            software_->end_frame();
            software_frame_finalized_ = true;
        }

        return true;
    }

    void present_software_direct(NativeSurface& surface) {
        if (!ensure_software_frame()) {
            return;
        }
        // Tear down WSI before committing a wl_shm buffer. In particular,
        // NVIDIA's Wayland WSI may own explicit-sync objects on this surface
        // that cannot be used for software buffers.
        if (device_ != VK_NULL_HANDLE) {
            destroy_context();
            software_frame_rendered_ = true;
            software_frame_finalized_ = true;
        }
        last_hotspot_counters_.texture_cache_byte_count = 0;
        last_hotspot_counters_.gpu_present_path = GpuPresentPath::SoftwareDirect;
        last_hotspot_counters_.gpu_present_tradeoff = GpuPresentTradeoff::None;
        software_->present(surface);
    }

    bool append_draw(DrawCommandKind kind,
                     std::size_t index,
                     const Matrix3x2& transform,
                     std::size_t inline_capacity = kMaxClipDepth) {
        DrawCommand draw{.kind = kind, .command_index = index, .transform = transform};
        const auto local_bounds = draw_local_bounds(draw);
        draw.device_bounds = scale_rect(affine_bounds(local_bounds, transform), scale_factor_);
        if (!finite_rect(draw.device_bounds) ||
            !finite_rect(scale_rect(local_bounds, scale_factor_))) {
            return false;
        }
        const auto clips = active_clips_.active();
        if (clips.size() <= inline_capacity) {
            for (std::size_t clip = 0; clip < clips.size(); ++clip) {
                draw.clip_transforms[clip] = clips[clip].transform;
            }
        } else {
            if (last_clip_revision_ != active_clips_.revision()) {
                constexpr auto max_clips = std::numeric_limits<uint32_t>::max() / sizeof(GpuClip);
                if (clips.size() > max_clips || buffered_clips_.size() > max_clips - clips.size()) {
                    return false;
                }
                last_clip_first_ = static_cast<uint32_t>(buffered_clips_.size());
                last_clip_count_ = static_cast<uint32_t>(clips.size());
                for (const auto& clip : clips) {
                    const auto inverse = inverse_affine(clip.transform);
                    const auto rect = scale_rect(clip.region.rect, scale_factor_);
                    const float radius = clip.region.radius * scale_factor_;
                    if (!valid_affine(inverse) || !finite_rect(rect) || !std::isfinite(radius) ||
                        !std::isfinite(inverse.m31 * scale_factor_) ||
                        !std::isfinite(inverse.m32 * scale_factor_)) {
                        return false;
                    }
                    buffered_clips_.push_back({.rect = {rect.x, rect.y, rect.width, rect.height},
                                               .metrics = {radius, 0, 0, 0},
                                               .inverse = gpu_affine(inverse, scale_factor_)});
                }
                last_clip_revision_ = active_clips_.revision();
            }
            draw.first_clip = last_clip_first_;
            draw.clip_count = last_clip_count_;
        }
        draw_commands_.push_back(draw);
        return true;
    }

    template <typename Command>
    void capture_inline_clips(Command& command, std::size_t capacity = kMaxClipDepth) const {
        const auto clips = active_clips_.active();
        command.clip_count = clips.size() <= capacity ? static_cast<uint32_t>(clips.size()) : 0;
        for (std::size_t clip = 0; clip < command.clip_count; ++clip) {
            command.clips[clip] = clips[clip].region;
        }
    }

    bool append_primitive(PrimitiveCommand command, float opacity, const Matrix3x2& transform) {
        command.color.a *= opacity;
        const std::size_t capacity = command.kind == 2 || command.kind == 4 || command.kind == 5
                                         ? kMaxClipDepth - 1
                                         : kMaxClipDepth;
        capture_inline_clips(command, capacity);
        primitive_commands_.push_back(command);
        return append_draw(
            DrawCommandKind::Primitive, primitive_commands_.size() - 1, transform, capacity);
    }

    bool
    collect_draw_commands(const RenderNode& node, float opacity = 1.0F, Matrix3x2 transform = {}) {
        switch (node.kind()) {
        case RenderNodeKind::Line: {
            const auto& line = static_cast<const LineNode&>(node);
            const float radius = std::max(0.5F / scale_factor_, line.thickness() * 0.5F);
            const float padding = radius + 0.5F / scale_factor_;
            const auto start = line.start();
            const auto end = line.end();
            PrimitiveCommand command{
                .rect = {std::min(start.x, end.x) - padding,
                         std::min(start.y, end.y) - padding,
                         std::abs(end.x - start.x) + 2 * padding,
                         std::abs(end.y - start.y) + 2 * padding},
                .color = line.color(),
                .radius = radius,
                .kind = 2,
                .auxiliary = {start.x * scale_factor_,
                              start.y * scale_factor_,
                              end.x * scale_factor_,
                              end.y * scale_factor_},
            };
            return append_primitive(command, opacity, transform);
        }
        case RenderNodeKind::Path: {
            const auto& path = static_cast<const PathNode&>(node);
            const auto& points = path.path().points;
            if (points.empty()) {
                return true;
            }
            const std::size_t count =
                points.size() == 1 ? 1 : points.size() - 1 + (path.path().closed ? 1 : 0);
            // Byte offsets and shader indices must stay representable. The
            // actual device storage range is checked before allocating/uploading.
            constexpr auto max_segments =
                std::numeric_limits<uint32_t>::max() / sizeof(std::array<float, 4>);
            if (count > max_segments || path_segments_.size() > max_segments - count) {
                return false;
            }
            const float radius = std::max(0.5F / scale_factor_, path.thickness() * 0.5F);
            const float padding = radius + 0.5F / scale_factor_;
            float left = points[0].x, top = points[0].y;
            float right = left, bottom = top;
            const auto first = static_cast<uint32_t>(path_segments_.size());
            for (std::size_t index = 0; index < count; ++index) {
                const auto start = points[index % points.size()];
                const auto end = points[(index + 1) % points.size()];
                const float dx = (end.x - start.x) * scale_factor_;
                const float dy = (end.y - start.y) * scale_factor_;
                if (!std::isfinite(start.x * scale_factor_) ||
                    !std::isfinite(start.y * scale_factor_) ||
                    !std::isfinite(end.x * scale_factor_) ||
                    !std::isfinite(end.y * scale_factor_) || !std::isfinite(dx * dx + dy * dy)) {
                    return false;
                }
                left = std::min({left, start.x, end.x});
                top = std::min({top, start.y, end.y});
                right = std::max({right, start.x, end.x});
                bottom = std::max({bottom, start.y, end.y});
                path_segments_.push_back({start.x * scale_factor_,
                                          start.y * scale_factor_,
                                          end.x * scale_factor_,
                                          end.y * scale_factor_});
            }
            Rect stroke_bounds{left - padding,
                               top - padding,
                               right - left + 2 * padding,
                               bottom - top + 2 * padding};
            // Software traversal crops nonempty node bounds to whole device
            // pixels. Keep the same extent, including for minimum-width strokes.
            const Rect bounds = scale_rect(path.bounds(), scale_factor_);
            if (!rect_is_empty(bounds)) {
                if (!finite_rect(bounds)) {
                    return false;
                }
                const float x0 = std::max(stroke_bounds.x, std::floor(bounds.x) / scale_factor_);
                const float y0 = std::max(stroke_bounds.y, std::floor(bounds.y) / scale_factor_);
                const float x1 =
                    std::min(stroke_bounds.right(), std::ceil(bounds.right()) / scale_factor_);
                const float y1 =
                    std::min(stroke_bounds.bottom(), std::ceil(bounds.bottom()) / scale_factor_);
                stroke_bounds = {x0, y0, std::max(0.0F, x1 - x0), std::max(0.0F, y1 - y0)};
            }
            PrimitiveCommand command{
                .rect = stroke_bounds,
                .color = path.stroke_color(),
                .radius = radius,
                .kind = 6,
                .first_segment = first,
                .segment_count = static_cast<uint32_t>(count),
            };
            // One union coverage calculation per pixel preserves translucent
            // joins and self-intersections without blending segments repeatedly.
            return append_primitive(command, opacity, transform);
        }
        case RenderNodeKind::Transform: {
            const auto& local = static_cast<const TransformNode&>(node).transform();
            if (!valid_affine(local)) {
                return true;
            }
            const auto combined = compose_affine(transform, local);
            if (!valid_affine(combined) || !std::isfinite(combined.m31 * scale_factor_) ||
                !std::isfinite(combined.m32 * scale_factor_)) {
                return false;
            }
            for (const auto& child : node.children()) {
                if (child != nullptr && !collect_draw_commands(*child, opacity, combined)) {
                    return false;
                }
            }
            return true;
        }
        case RenderNodeKind::Container:
            for (const auto& child : node.children()) {
                if (child != nullptr && !collect_draw_commands(*child, opacity, transform)) {
                    return false;
                }
            }
            return true;
        case RenderNodeKind::ColorRect: {
            const auto& color_node = static_cast<const ColorRectNode&>(node);
            PrimitiveCommand command{
                .rect = color_node.bounds(),
                .color = color_node.color(),
                .radius = 0.0F,
                .thickness = 0.0F,
                .kind = 0,
            };
            return append_primitive(command, opacity, transform);
        }
        case RenderNodeKind::RoundedRect: {
            const auto& rounded_node = static_cast<const RoundedRectNode&>(node);
            PrimitiveCommand command{
                .rect = rounded_node.bounds(),
                .color = rounded_node.color(),
                .radius =
                    effective_corner_radius(rounded_node.bounds(), rounded_node.corner_radius()),
                .thickness = 0.0F,
                .kind = 0,
            };
            return append_primitive(command, opacity, transform);
        }
        case RenderNodeKind::Border: {
            const auto& border_node = static_cast<const BorderNode&>(node);
            PrimitiveCommand command{
                .rect = border_node.bounds(),
                .color = border_node.color(),
                .radius =
                    effective_corner_radius(border_node.bounds(), border_node.corner_radius()),
                .thickness = std::max(0.0F, border_node.thickness()),
                .kind = 1,
            };
            return append_primitive(command, opacity, transform);
        }
        case RenderNodeKind::RoundedClip: {
            const auto& clip_node = static_cast<const RoundedClipNode&>(node);
            const bool pushed = active_clips_.push(
                {
                    .rect = clip_node.bounds(),
                    .radius =
                        effective_corner_radius(clip_node.bounds(), clip_node.corner_radius()),
                },
                transform);
            if (!pushed) {
                return false;
            }
            for (const auto& child : node.children()) {
                if (child != nullptr && !collect_draw_commands(*child, opacity, transform)) {
                    active_clips_.pop();
                    return false;
                }
            }
            active_clips_.pop();
            return true;
        }
        case RenderNodeKind::Image: {
            const auto& image_node = static_cast<const ImageNode&>(node);
            if (image_node.pixel_data() == nullptr || image_node.src_width() <= 0 ||
                image_node.src_height() <= 0) {
                return true;
            }

            ++last_hotspot_counters_.image_node_count;
            last_hotspot_counters_.image_source_pixel_count +=
                static_cast<std::size_t>(image_node.src_width()) *
                static_cast<std::size_t>(image_node.src_height());
            last_hotspot_counters_.image_dest_pixel_count +=
                scaled_pixel_area(image_node.bounds(), scale_factor_);

            ImageCommand command{
                .rect = image_node.bounds(),
                .pixel_data = image_node.pixel_data(),
                .src_width = image_node.src_width(),
                .src_height = image_node.src_height(),
                .scale_mode = image_node.scale_mode(),
                .opacity = opacity,
                .revision = image_node.content_revision(),
            };
            capture_inline_clips(command);
            image_commands_.push_back(command);
            return append_draw(DrawCommandKind::Image, image_commands_.size() - 1, transform);
        }
        case RenderNodeKind::Text: {
            const auto& text_node = static_cast<const TextNode&>(node);
            ++last_hotspot_counters_.text_node_count;
            auto shaped_text = shape_text_node(text_node);
            if (shaped_text == nullptr || shaped_text->bitmap_data() == nullptr ||
                shaped_text->bitmap_width() <= 0 || shaped_text->bitmap_height() <= 0) {
                return true;
            }

            last_hotspot_counters_.text_bitmap_pixel_count +=
                static_cast<std::size_t>(shaped_text->bitmap_width()) *
                static_cast<std::size_t>(shaped_text->bitmap_height());

            TextCommand command{
                .rect = {text_node.bounds().x,
                         text_node.bounds().y,
                         shaped_text->bitmap_width() / scale_factor_,
                         shaped_text->bitmap_height() / scale_factor_},
                .shaped_text = std::move(shaped_text),
                .opacity = opacity,
            };
            capture_inline_clips(command);
            text_commands_.push_back(std::move(command));
            return append_draw(DrawCommandKind::Text, text_commands_.size() - 1, transform);
        }
        case RenderNodeKind::Opacity:
            opacity *= static_cast<const OpacityNode&>(node).opacity();
            for (const auto& child : node.children()) {
                if (child != nullptr && !collect_draw_commands(*child, opacity, transform)) {
                    return false;
                }
            }
            return true;
        case RenderNodeKind::LinearGradient: {
            const auto& gradient = static_cast<const LinearGradientNode&>(node);
            auto end = gradient.end_color();
            end.a *= opacity;
            PrimitiveCommand command{
                .rect = gradient.bounds(),
                .color = gradient.start_color(),
                .kind = gradient.direction() == Orientation::Vertical ? 4U : 5U,
                .auxiliary = {end.r, end.g, end.b, end.a},
            };
            return append_primitive(command, opacity, transform);
        }
        case RenderNodeKind::Shadow: {
            const auto& shadow = static_cast<const ShadowNode&>(node);
            PrimitiveCommand command{
                .rect = shadow.bounds(),
                .color = shadow.color(),
                .radius = shadow.corner_radius(),
                .thickness = std::max(0.0F, shadow.blur_radius()),
                .kind = 3,
            };
            return append_primitive(command, opacity, transform);
        }
        }
        return false;
    }

    void destroy_context() {
        ready_ = false;
        frame_pending_ = false;
        recreate_swapchain_ = false;
        graphics_queue_ = VK_NULL_HANDLE;
        queue_family_index_ = std::numeric_limits<uint32_t>::max();
#if defined(__linux__)
        surface_ = nullptr;
        display_ = nullptr;
#elif defined(_WIN32)
        hwnd_ = nullptr;
        instance_handle_ = nullptr;
#endif
        last_root_ = nullptr;
        draw_commands_.clear();
        primitive_commands_.clear();
        path_segments_.clear();
        buffered_clips_.clear();
        last_clip_revision_ = 0;
        image_commands_.clear();
        text_commands_.clear();
        active_clips_.clear();
        draw_textures_.clear();
        draw_descriptor_sets_.clear();
        damage_regions_.clear();
        present_regions_.clear();
        use_gpu_path_ = false;
        software_frame_rendered_ = false;
        software_frame_finalized_ = false;
        incremental_present_supported_ = false;

        if (device_ != VK_NULL_HANDLE) {
            (void)vkDeviceWaitIdle(device_);
        }

        destroy_texture_caches();
        destroy_texture_upload_buffer();
        destroy_draw_uniform_buffer();
        destroy_staging_buffer();
        destroy_swapchain();

        if (linear_sampler_ != VK_NULL_HANDLE) {
            vkDestroySampler(device_, linear_sampler_, nullptr);
            linear_sampler_ = VK_NULL_HANDLE;
        }
        if (nearest_sampler_ != VK_NULL_HANDLE) {
            vkDestroySampler(device_, nearest_sampler_, nullptr);
            nearest_sampler_ = VK_NULL_HANDLE;
        }
        if (descriptor_pool_ != VK_NULL_HANDLE) {
            vkDestroyDescriptorPool(device_, descriptor_pool_, nullptr);
            descriptor_pool_ = VK_NULL_HANDLE;
        }
        draw_uniform_set_ = VK_NULL_HANDLE;
        if (draw_uniform_layout_ != VK_NULL_HANDLE) {
            vkDestroyDescriptorSetLayout(device_, draw_uniform_layout_, nullptr);
            draw_uniform_layout_ = VK_NULL_HANDLE;
        }
        if (descriptor_set_layout_ != VK_NULL_HANDLE) {
            vkDestroyDescriptorSetLayout(device_, descriptor_set_layout_, nullptr);
            descriptor_set_layout_ = VK_NULL_HANDLE;
        }
        if (in_flight_fence_ != VK_NULL_HANDLE) {
            vkDestroyFence(device_, in_flight_fence_, nullptr);
            in_flight_fence_ = VK_NULL_HANDLE;
        }
        if (image_available_semaphore_ != VK_NULL_HANDLE) {
            vkDestroySemaphore(device_, image_available_semaphore_, nullptr);
            image_available_semaphore_ = VK_NULL_HANDLE;
        }
        if (command_pool_ != VK_NULL_HANDLE) {
            vkDestroyCommandPool(device_, command_pool_, nullptr);
            command_pool_ = VK_NULL_HANDLE;
            command_buffer_ = VK_NULL_HANDLE;
        }

        if (device_ != VK_NULL_HANDLE) {
            vkDestroyDevice(device_, nullptr);
            device_ = VK_NULL_HANDLE;
        }
        if (vk_surface_ != VK_NULL_HANDLE && instance_ != VK_NULL_HANDLE) {
            vkDestroySurfaceKHR(instance_, vk_surface_, nullptr);
            vk_surface_ = VK_NULL_HANDLE;
        }
        if (instance_ != VK_NULL_HANDLE) {
            vkDestroyInstance(instance_, nullptr);
            instance_ = VK_NULL_HANDLE;
        }
        physical_device_ = VK_NULL_HANDLE;
        device_properties_ = {};
    }

    std::unique_ptr<SoftwareRenderer> software_;
    TextShaper* text_shaper_ = nullptr;
    std::unordered_map<TextKey, std::shared_ptr<ShapedText>, TextKeyHash> shaped_text_cache_;
    std::unordered_map<ImageTextureCacheKey, TextureCacheEntry, ImageTextureCacheKeyHash>
        image_texture_cache_;
    std::unordered_map<TextTextureCacheKey, TextureCacheEntry, TextTextureCacheKeyHash>
        text_texture_cache_;
    VkInstance instance_ = VK_NULL_HANDLE;
    VkSurfaceKHR vk_surface_ = VK_NULL_HANDLE;
    VkPhysicalDevice physical_device_ = VK_NULL_HANDLE;
    VkPhysicalDeviceProperties device_properties_{};
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue graphics_queue_ = VK_NULL_HANDLE;
    VkSwapchainKHR swapchain_ = VK_NULL_HANDLE;
    std::vector<VkImage> swapchain_images_;
    std::vector<VkImageView> swapchain_image_views_;
    std::vector<VkFramebuffer> swapchain_framebuffers_;
    VkImage scene_image_ = VK_NULL_HANDLE;
    VkDeviceMemory scene_image_memory_ = VK_NULL_HANDLE;
    VkImageView scene_image_view_ = VK_NULL_HANDLE;
    VkFramebuffer scene_framebuffer_ = VK_NULL_HANDLE;
    VkImageLayout scene_layout_ = VK_IMAGE_LAYOUT_UNDEFINED;
    VkRenderPass render_pass_ = VK_NULL_HANDLE;
    VkDescriptorSetLayout descriptor_set_layout_ = VK_NULL_HANDLE;
    VkDescriptorPool descriptor_pool_ = VK_NULL_HANDLE;
    VkPipelineLayout pipeline_layout_ = VK_NULL_HANDLE;
    VkPipeline primitive_pipeline_ = VK_NULL_HANDLE;
    VkPipeline image_pipeline_ = VK_NULL_HANDLE;
    VkSampler nearest_sampler_ = VK_NULL_HANDLE;
    VkSampler linear_sampler_ = VK_NULL_HANDLE;
    VkFormat swapchain_format_ = VK_FORMAT_UNDEFINED;
    VkExtent2D swapchain_extent_{};
    VkCommandPool command_pool_ = VK_NULL_HANDLE;
    VkCommandBuffer command_buffer_ = VK_NULL_HANDLE;
    VkSemaphore image_available_semaphore_ = VK_NULL_HANDLE;
    std::vector<VkSemaphore> present_semaphores_;
    bool frame_pending_ = false;
    VkFence in_flight_fence_ = VK_NULL_HANDLE;
    VkBuffer staging_buffer_ = VK_NULL_HANDLE;
    VkDeviceMemory staging_buffer_memory_ = VK_NULL_HANDLE;
    VkDeviceSize staging_buffer_size_ = 0;
    VkFormat staging_format_ = VK_FORMAT_UNDEFINED;
    uint8_t* staging_mapped_ = nullptr;
    std::vector<uint8_t> converted_pixels_;
    std::vector<uint8_t> image_upload_buffer_;
    VkDeviceSize texture_cache_bytes_ = 0;
    VkBuffer texture_upload_buffer_ = VK_NULL_HANDLE;
    VkDeviceMemory texture_upload_memory_ = VK_NULL_HANDLE;
    VkDeviceSize texture_upload_capacity_ = 0;
    uint8_t* texture_upload_mapped_ = nullptr;
    std::vector<uint8_t> texture_upload_bytes_;
    std::vector<TextureUpload> pending_uploads_;
    std::vector<DrawCommand> draw_commands_;
    std::vector<PrimitiveCommand> primitive_commands_;
    std::vector<ImageCommand> image_commands_;
    std::vector<TextCommand> text_commands_;
    std::vector<TextureCacheEntry*> draw_textures_;
    std::vector<VkDescriptorSet> draw_descriptor_sets_;
    AffineClipStack active_clips_;
    VkDescriptorSetLayout draw_uniform_layout_ = VK_NULL_HANDLE;
    VkDescriptorSet draw_uniform_set_ = VK_NULL_HANDLE;
    VkBuffer draw_uniform_buffer_ = VK_NULL_HANDLE;
    VkDeviceMemory draw_uniform_memory_ = VK_NULL_HANDLE;
    VkDeviceSize draw_uniform_capacity_ = 0;
    VkDeviceSize draw_uniform_stride_ = 0;
    VkDeviceSize path_descriptor_offset_ = 0;
    VkDeviceSize path_descriptor_range_ = 0;
    std::vector<std::array<float, 4>> path_segments_;
    uint8_t* draw_uniform_mapped_ = nullptr;
    VkDeviceSize clip_descriptor_offset_ = 0;
    VkDeviceSize clip_descriptor_range_ = 0;
    std::vector<GpuClip> buffered_clips_;
    uint64_t last_clip_revision_ = 0;
    uint32_t last_clip_first_ = 0;
    uint32_t last_clip_count_ = 0;
    std::vector<Rect> damage_regions_;
    std::vector<VkRectLayerKHR> present_regions_;
    uint32_t queue_family_index_ = std::numeric_limits<uint32_t>::max();
#if defined(__linux__)
    wl_display* display_ = nullptr;
    wl_surface* surface_ = nullptr;
#elif defined(_WIN32)
    HINSTANCE instance_handle_ = nullptr;
    HWND hwnd_ = nullptr;
#endif
    Size logical_viewport_{};
    float scale_factor_ = 1.0F;
    uint64_t frame_serial_ = 0;
    const RenderNode* last_root_ = nullptr;
    RenderHotspotCounters last_hotspot_counters_{};
    bool recreate_swapchain_ = false;
    bool ready_ = false;
    bool scene_initialized_ = false;
    bool use_gpu_path_ = false;
    bool full_redraw_ = true;
    bool incremental_present_supported_ = false;
    bool software_frame_rendered_ = false;
    bool software_frame_finalized_ = false;
};

} // namespace

#if defined(_WIN32)
bool win32_vulkan_available() {
    // A loader may be installed without any driver. Avoid creating a throwaway
    // instance on every window selection. Attachment still checks the actual surface.
    static const bool available = [] {
        const auto entry = win32_vulkan_entry();
        if (!entry) {
            return false;
        }
        const auto enumerate = std::bit_cast<PFN_vkEnumerateInstanceExtensionProperties>(
            entry(VK_NULL_HANDLE, "vkEnumerateInstanceExtensionProperties"));
        uint32_t count = 0;
        if (!enumerate || enumerate(nullptr, &count, nullptr) != VK_SUCCESS || count == 0) {
            return false;
        }
        std::vector<VkExtensionProperties> extensions(count);
        return enumerate(nullptr, &count, extensions.data()) == VK_SUCCESS &&
               has_extension(extensions, VK_KHR_SURFACE_EXTENSION_NAME) &&
               has_extension(extensions, VK_KHR_WIN32_SURFACE_EXTENSION_NAME);
    }();
    return available;
}
#endif

std::unique_ptr<Renderer> create_vulkan_renderer() {
    return std::make_unique<VulkanRenderer>();
}

} // namespace nk

#endif
