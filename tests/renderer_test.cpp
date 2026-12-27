/// @file renderer_test.cpp
/// @brief Renderer regression coverage for logical-to-device scaling.

#include <algorithm>
#include <array>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <locale>
#include <nk/debug/diagnostics.h>
#include <nk/platform/platform_backend.h>
#include <nk/render/clip_stack.h>
#include <nk/render/renderer.h>
#include <nk/render/snapshot_context.h>
#include <nk/text/text_shaper.h>
#include <stdexcept>
#include <vector>

namespace {

struct Pixel {
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    uint8_t a = 0;
};

Pixel pixel_at(const nk::SoftwareRenderer& renderer, int x, int y) {
    const auto* data = renderer.pixel_data();
    const auto index = static_cast<std::size_t>((y * renderer.pixel_width() + x) * 4);
    return {
        data[index + 0],
        data[index + 1],
        data[index + 2],
        data[index + 3],
    };
}

class RecordingSurface final : public nk::NativeSurface {
public:
    void show() override {}

    void hide() override {}

    void set_title(std::string_view /*title*/) override {}

    void resize(int width, int height) override {
        size_ = {static_cast<float>(width), static_cast<float>(height)};
    }

    [[nodiscard]] nk::Size size() const override { return size_; }

    [[nodiscard]] float scale_factor() const override { return scale_factor_; }

    void present(const uint8_t* /*rgba*/,
                 int w,
                 int h,
                 std::span<const nk::Rect> damage_regions) override {
        present_width = w;
        present_height = h;
        present_regions.assign(damage_regions.begin(), damage_regions.end());
    }

    void set_fullscreen(bool /*fullscreen*/) override {}

    [[nodiscard]] bool is_fullscreen() const override { return false; }

    [[nodiscard]] nk::NativeWindowHandle native_handle() const override { return nullptr; }

    void set_cursor_shape(nk::CursorShape /*shape*/) override {}

    nk::Size size_{};
    float scale_factor_ = 1.0F;
    int present_width = 0;
    int present_height = 0;
    std::vector<nk::Rect> present_regions;
};

class RecordingTextShaper final : public nk::TextShaper {
public:
    [[nodiscard]] nk::Size measure(std::string_view /*text*/,
                                   const nk::FontDescriptor& font) const override {
        last_measured_font_size = font.size;
        return {font.size, font.size};
    }

    [[nodiscard]] nk::Size measure_wrapped(std::string_view /*text*/,
                                           const nk::FontDescriptor& font,
                                           float max_width) const override {
        last_measured_font_size = font.size;
        last_wrapped_measure_max_width = max_width;
        return {max_width, font.size * 2.0F};
    }

    [[nodiscard]] nk::ShapedText shape(std::string_view /*text*/,
                                       const nk::FontDescriptor& font,
                                       nk::Color color) const override {
        ++shape_count;
        last_shaped_font_size = font.size;
        nk::ShapedText shaped;
        shaped.set_text_size({font.size, font.size});
        shaped.set_baseline(font.size * 0.8F);
        const auto red = static_cast<uint8_t>(color.r * 255.0F);
        const auto green = static_cast<uint8_t>(color.g * 255.0F);
        const auto blue = static_cast<uint8_t>(color.b * 255.0F);
        shaped.set_bitmap({red, green, blue, 255}, 1, 1);
        return shaped;
    }

    [[nodiscard]] nk::ShapedText shape_wrapped(std::string_view /*text*/,
                                               const nk::FontDescriptor& font,
                                               nk::Color color,
                                               float max_width) const override {
        ++wrapped_shape_count;
        last_shaped_font_size = font.size;
        last_wrapped_shape_max_width = max_width;
        nk::ShapedText shaped;
        shaped.set_text_size({max_width, font.size * 2.0F});
        shaped.set_baseline(font.size * 0.8F);
        const auto red = static_cast<uint8_t>(color.r * 255.0F);
        const auto green = static_cast<uint8_t>(color.g * 255.0F);
        const auto blue = static_cast<uint8_t>(color.b * 255.0F);
        shaped.set_bitmap({red, green, blue, 255, red, green, blue, 255}, 2, 1);
        return shaped;
    }

    mutable float last_measured_font_size = 0.0F;
    mutable float last_shaped_font_size = 0.0F;
    mutable float last_wrapped_measure_max_width = 0.0F;
    mutable float last_wrapped_shape_max_width = 0.0F;
    mutable int shape_count = 0;
    mutable int wrapped_shape_count = 0;
};

} // namespace

TEST_CASE("Software affine layers retain negative coordinates, alpha and nested transforms",
          "[render][transform]") {
    for (float scale : {1.0F, 1.5F, 2.0F}) {
        INFO(scale);
        nk::SnapshotContext context;
        const auto black = nk::Color::from_rgb(0, 0, 0);
        context.push_rounded_clip({0, 0, 24, 30}, 0);
        context.push_transform({.m31 = 30, .m32 = 10});
        context.push_opacity({-20, 0, 20, 10}, 0.5F);
        context.add_color_rect({-20, 0, 20, 10}, black);
        context.pop_container();
        context.pop_transform();
        context.pop_container();
        context.push_transform({.m31 = 30, .m32 = 10});
        context.push_transform({.m11 = 0, .m12 = 1, .m21 = -1, .m22 = 0, .m31 = 40});
        context.add_color_rect({0, 0, 10, 10}, black);
        context.pop_transform();
        context.pop_transform();
        context.push_transform({.m11 = 0, .m22 = 0});
        context.add_color_rect({0, 0, 80, 60}, black);
        context.pop_transform();
        auto root = context.take_root();
        nk::SoftwareRenderer renderer;
        renderer.begin_frame({80, 60}, scale);
        renderer.render(*root);
        const auto gray =
            pixel_at(renderer, static_cast<int>(15 * scale), static_cast<int>(15 * scale));
        CHECK(gray.r >= 126);
        CHECK(gray.r <= 129);
        CHECK(gray.a == 255);
        CHECK(pixel_at(renderer, static_cast<int>(26 * scale), static_cast<int>(15 * scale)).r ==
              255);
        CHECK(pixel_at(renderer, static_cast<int>(65 * scale), static_cast<int>(15 * scale)).r ==
              0);
        CHECK(pixel_at(renderer, static_cast<int>(45 * scale), static_cast<int>(35 * scale)).r ==
              255);
    }
}

TEST_CASE("Software paths stroke closing segments and blend translucent joins once",
          "[render][path]") {
    nk::SnapshotContext context;
    context.add_path(
        {.points = {{10, 10}, {30, 10}, {30, 30}}, .closed = true}, {0, 0, 0, 0.5F}, 4);
    auto root = context.take_root();
    nk::SoftwareRenderer renderer;
    renderer.begin_frame({40, 40}, 2);
    renderer.render(*root);
    for (auto point : {nk::Point{20, 10}, nk::Point{30, 10}, nk::Point{20, 20}}) {
        CHECK(pixel_at(renderer, static_cast<int>(point.x * 2), static_cast<int>(point.y * 2)).r ==
              127);
    }
    CHECK(pixel_at(renderer, 10, 10).r == 255);
}

TEST_CASE("Diagnostics JSON uses locale-independent numbers", "[render][debug]") {
    class CommaDecimal final : public std::numpunct<char> {
    protected:
        [[nodiscard]] char do_decimal_point() const override { return ','; }

        [[nodiscard]] char do_thousands_sep() const override { return '.'; }

        [[nodiscard]] std::string do_grouping() const override { return "\3"; }
    };

    nk::FrameDiagnostics frame;
    frame.frame_id = 12345;
    frame.scale_factor = 1.5F;
    const auto original =
        std::locale::global(std::locale(std::locale::classic(), new CommaDecimal));
    const auto json = nk::format_frame_diagnostics_artifact_json({&frame, 1});
    std::locale::global(original);
    const auto parsed = nk::parse_frame_diagnostics_artifact_json(json);
    REQUIRE(parsed);
    REQUIRE(parsed->frames.size() == 1);
    CHECK(parsed->frames.front().frame_id == frame.frame_id);
    CHECK(parsed->frames.front().scale_factor == frame.scale_factor);
}

TEST_CASE("Diagnostics preserve exact unsigned integers and reject overflow", "[render][debug]") {
    nk::FrameDiagnostics frame;
    frame.frame_id = std::numeric_limits<uint64_t>::max();
    frame.widget_count = std::numeric_limits<std::size_t>::max();
    const auto json = nk::format_frame_diagnostics_artifact_json({&frame, 1});
    const auto parsed = nk::parse_frame_diagnostics_artifact_json(json);
    REQUIRE(parsed);
    REQUIRE(parsed->frames.size() == 1);
    CHECK(parsed->frames.front().frame_id == frame.frame_id);
    CHECK(parsed->frames.front().widget_count == frame.widget_count);
    const auto id = std::to_string(frame.frame_id);
    for (const auto* invalid : {"18446744073709551616", "-1", "1.5", "1e", "1+"}) {
        auto malformed = json;
        malformed.replace(malformed.find(id), id.size(), invalid);
        CHECK_FALSE(nk::parse_frame_diagnostics_artifact_json(malformed));
    }

    nk::RenderSnapshotNode node;
    node.kind = "test";
    node.source_widget_path = {std::numeric_limits<std::size_t>::max()};
    const auto snapshot = nk::parse_render_snapshot_json(nk::format_render_snapshot_json(node));
    REQUIRE(snapshot);
    CHECK(snapshot->source_widget_path == node.source_widget_path);
}

TEST_CASE("Widget diagnostics reject integers wider than their fields", "[render][debug]") {
    nk::WidgetDebugNode widget;
    widget.type_name = "Widget";
    widget.horizontal_stretch = 255;
    widget.tree_path = {std::numeric_limits<std::size_t>::max()};
    const auto json = nk::format_widget_debug_json(widget);
    const auto parsed = nk::parse_widget_debug_json(json);
    REQUIRE(parsed);
    CHECK(parsed->tree_path == widget.tree_path);
    CHECK(parsed->horizontal_stretch == 255);
    auto malformed = json;
    malformed.replace(malformed.find("255"), 3, "256");
    CHECK_FALSE(nk::parse_widget_debug_json(malformed));
    malformed = json;
    const std::string field = "\"state_flags\":";
    malformed.replace(malformed.find(field) + field.size(), 1, "4294967296");
    CHECK_FALSE(nk::parse_widget_debug_json(malformed));
}

TEST_CASE("Frame diagnostics retain Vulkan upload and residency counters", "[render][debug]") {
    nk::FrameDiagnostics frame;
    auto& counters = frame.render_hotspot_counters;
    counters.texture_allocation_count = 4;
    counters.texture_upload_byte_count = 4096;
    counters.texture_upload_batch_count = 1;
    counters.texture_cache_byte_count = 65536;
    const std::array frames{frame};
    const auto parsed = nk::parse_frame_diagnostics_artifact_json(
        nk::format_frame_diagnostics_artifact_json(frames));
    REQUIRE(parsed);
    REQUIRE(parsed->frames.size() == 1);
    CHECK(parsed->frames.front().render_hotspot_counters == counters);
}

TEST_CASE("Vulkan shapes wrapped text using the device-scaled wrapping width", "[render][vulkan]") {
    if (!nk::renderer_backend_available(nk::RendererBackend::Vulkan)) {
        SKIP("Vulkan is unavailable in this build or runtime");
    }
    RecordingTextShaper shaper;
    auto renderer = nk::create_renderer(nk::RendererBackend::Vulkan);
    renderer->set_text_shaper(&shaper);
    renderer->begin_frame({80, 60}, 2);
    nk::TextNode text({0, 0}, {20, 20}, "wrapped text", {0, 0, 0, 1}, {}, 20);
    renderer->render(text);
    CHECK(shaper.wrapped_shape_count == 1);
    CHECK(shaper.shape_count == 0);
#if defined(_WIN32)
    CHECK(shaper.last_wrapped_shape_max_width == 20);
#else
    CHECK(shaper.last_wrapped_shape_max_width == 40);
#endif
}

TEST_CASE("SoftwareRenderer scales logical content into a HiDPI framebuffer", "[renderer]") {
    nk::SnapshotContext snapshot;
    snapshot.add_color_rect({2.0F, 3.0F, 4.0F, 5.0F}, nk::Color::from_rgb(255, 0, 0));

    auto root = snapshot.take_root();
    REQUIRE(root != nullptr);

    nk::SoftwareRenderer renderer;
    renderer.begin_frame({20.0F, 20.0F}, 2.0F);
    renderer.render(*root);
    renderer.end_frame();

    REQUIRE(renderer.pixel_width() == 40);
    REQUIRE(renderer.pixel_height() == 40);

    const auto inside = pixel_at(renderer, 8, 10);
    REQUIRE(inside.r == 255);
    REQUIRE(inside.g == 0);
    REQUIRE(inside.b == 0);
    REQUIRE(inside.a == 255);

    const auto outside = pixel_at(renderer, 20, 20);
    REQUIRE(outside.r == 255);
    REQUIRE(outside.g == 255);
    REQUIRE(outside.b == 255);
    REQUIRE(outside.a == 255);
}

TEST_CASE("SoftwareRenderer rasterizes symbolic line strokes", "[renderer]") {
    nk::SnapshotContext snapshot;
    snapshot.add_line({2.0F, 2.0F}, {18.0F, 18.0F}, nk::Color::from_rgb(20, 30, 40), 2.0F);

    nk::SoftwareRenderer renderer;
    renderer.begin_frame({20.0F, 20.0F}, 1.0F);
    renderer.render(*snapshot.take_root());
    renderer.end_frame();

    const auto center = pixel_at(renderer, 10, 10);
    CHECK(center.r < 80);
    CHECK(center.g < 80);
    CHECK(center.b < 80);
    const auto background = pixel_at(renderer, 2, 18);
    CHECK(background.r == 255);
    CHECK(background.g == 255);
    CHECK(background.b == 255);
}

TEST_CASE("NativeSurface derives framebuffer size from logical size and scale factor",
          "[renderer]") {
    RecordingSurface surface;
    surface.size_ = {123.0F, 45.0F};
    surface.scale_factor_ = 1.5F;

    const auto framebuffer = surface.framebuffer_size();
    REQUIRE(framebuffer.width == 185.0F);
    REQUIRE(framebuffer.height == 68.0F);
}

TEST_CASE("Opaque rounded spans preserve clipped antialiased edges", "[renderer][clip]") {
    const float scale = GENERATE(1.0F, 1.5F, 2.0F);
    const float radius = GENERATE(0.0F, 0.3F, 4.7F, 40.0F);
    const auto draw = [&](float opacity) {
        nk::SnapshotContext snapshot;
        snapshot.add_color_rect({0, 0, 64, 48}, nk::Color::from_rgb(255, 255, 255));
        snapshot.push_rounded_clip({2.3F, 1.7F, 58.1F, 43.2F}, radius);
        snapshot.push_rounded_clip({4.7F, 3.2F, 55.3F, 40.1F}, radius * 0.8F);
        snapshot.add_color_rect({0, 0, 64, 48}, {0.2F, 0.4F, 0.6F, opacity});
        snapshot.add_rounded_rect({6.3F, 5.7F, 51.2F, 36.4F}, {0.7F, 0.3F, 0.2F, opacity}, radius);
        snapshot.add_border({8.7F, 7.2F, 47.3F, 32.1F}, {0.1F, 0.4F, 0.8F, opacity}, 1.3F, radius);
        snapshot.add_rounded_rect({55.7F, 1.2F, 5.1F, 5.8F}, {0.8F, 0.1F, 0.3F, opacity}, radius);
        snapshot.pop_container();
        snapshot.pop_container();
        auto root = snapshot.take_root();
        nk::SoftwareRenderer renderer;
        renderer.begin_frame({64, 48}, scale);
        renderer.render(*root);
        renderer.end_frame();
        const auto bytes = renderer.pixel_width() * renderer.pixel_height() * 4;
        return std::vector<uint8_t>(renderer.pixel_data(), renderer.pixel_data() + bytes);
    };
    const auto opaque = draw(1.0F);
    // This opacity forces scalar blending. Its tiny contribution difference
    // allows comparing the complete coverage mask without duplicating the
    // renderer's rounded-distance implementation in the test.
    const auto blended = draw(0.998F);
    REQUIRE(opaque.size() == blended.size());
    int max_difference = 0;
    for (std::size_t i = 0; i < opaque.size(); ++i) {
        max_difference = std::max(
            max_difference, std::abs(static_cast<int>(opaque[i]) - static_cast<int>(blended[i])));
    }
    CHECK(max_difference <= 3);
}

TEST_CASE("Software border damage outside the inner span retains its edge pixels",
          "[renderer][clip]") {
    const auto scale = GENERATE(1.0F, 1.5F, 2.0F);
    const auto make_scene = [](nk::Color color) {
        nk::SnapshotContext snapshot;
        snapshot.add_color_rect({0, 0, 32, 24}, nk::Color::from_rgb(255, 255, 255));
        snapshot.add_border({2, 2, 20, 16}, color, 2, 5);
        return snapshot.take_root();
    };
    const auto first = make_scene(nk::Color::from_rgb(255, 0, 0));
    const auto second = make_scene(nk::Color::from_rgb(0, 0, 255));
    nk::SoftwareRenderer partial;
    partial.begin_frame({32, 24}, scale);
    partial.render(*first);
    partial.end_frame();
    partial.begin_frame({32, 24}, scale);
    const std::array<nk::Rect, 1> damage{nk::Rect{20, 9, 2, 2}};
    partial.set_damage_regions(damage);
    partial.render(*second);
    partial.end_frame();

    nk::SoftwareRenderer reference;
    reference.begin_frame({32, 24}, scale);
    reference.render(*second);
    reference.end_frame();
    for (int y = static_cast<int>(9 * scale); y < static_cast<int>(11 * scale); ++y) {
        for (int x = static_cast<int>(20 * scale); x < static_cast<int>(22 * scale); ++x) {
            const auto actual = pixel_at(partial, x, y);
            const auto expected = pixel_at(reference, x, y);
            CHECK(actual.r == expected.r);
            CHECK(actual.g == expected.g);
            CHECK(actual.b == expected.b);
        }
    }
}

TEST_CASE("SoftwareRenderer preserves undamaged pixels across partial redraws", "[renderer]") {
    nk::SnapshotContext first_snapshot;
    first_snapshot.add_color_rect({0.0F, 0.0F, 10.0F, 10.0F}, nk::Color::from_rgb(255, 0, 0));
    first_snapshot.add_color_rect({10.0F, 0.0F, 10.0F, 10.0F}, nk::Color::from_rgb(0, 0, 255));
    auto first_root = first_snapshot.take_root();
    REQUIRE(first_root != nullptr);

    nk::SoftwareRenderer renderer;
    renderer.begin_frame({20.0F, 10.0F}, 1.0F);
    renderer.render(*first_root);
    renderer.end_frame();

    const auto first_left = pixel_at(renderer, 4, 5);
    const auto first_right = pixel_at(renderer, 15, 5);
    REQUIRE(first_left.r == 255);
    REQUIRE(first_left.g == 0);
    REQUIRE(first_left.b == 0);
    REQUIRE(first_right.r == 0);
    REQUIRE(first_right.g == 0);
    REQUIRE(first_right.b == 255);

    nk::SnapshotContext second_snapshot;
    second_snapshot.add_color_rect({0.0F, 0.0F, 10.0F, 10.0F}, nk::Color::from_rgb(0, 255, 0));
    auto second_root = second_snapshot.take_root();
    REQUIRE(second_root != nullptr);

    renderer.begin_frame({20.0F, 10.0F}, 1.0F);
    const std::array<nk::Rect, 1> damage_regions = {nk::Rect{0.0F, 0.0F, 10.0F, 10.0F}};
    renderer.set_damage_regions(damage_regions);
    renderer.render(*second_root);
    renderer.end_frame();

    const auto second_left = pixel_at(renderer, 4, 5);
    const auto second_right = pixel_at(renderer, 15, 5);
    REQUIRE(second_left.r == 0);
    REQUIRE(second_left.g == 255);
    REQUIRE(second_left.b == 0);
    REQUIRE(second_right.r == 0);
    REQUIRE(second_right.g == 0);
    REQUIRE(second_right.b == 255);
    REQUIRE(renderer.last_hotspot_counters().damage_region_count == 1);
}

TEST_CASE("SoftwareRenderer forwards partial present regions to native surfaces", "[renderer]") {
    nk::SnapshotContext first_snapshot;
    first_snapshot.add_color_rect({0.0F, 0.0F, 12.0F, 12.0F}, nk::Color::from_rgb(255, 0, 0));
    auto first_root = first_snapshot.take_root();
    REQUIRE(first_root != nullptr);

    nk::SoftwareRenderer renderer;
    RecordingSurface surface;
    renderer.begin_frame({24.0F, 12.0F}, 1.0F);
    renderer.render(*first_root);
    renderer.end_frame();
    renderer.present(surface);
    REQUIRE(surface.present_regions.empty());
    REQUIRE(renderer.last_hotspot_counters().gpu_present_region_count == 0);

    nk::SnapshotContext second_snapshot;
    second_snapshot.add_color_rect({0.0F, 0.0F, 6.0F, 12.0F}, nk::Color::from_rgb(0, 255, 0));
    auto second_root = second_snapshot.take_root();
    REQUIRE(second_root != nullptr);

    renderer.begin_frame({24.0F, 12.0F}, 1.0F);
    const std::array<nk::Rect, 1> damage_regions = {nk::Rect{0.0F, 0.0F, 6.0F, 12.0F}};
    renderer.set_damage_regions(damage_regions);
    renderer.render(*second_root);
    renderer.end_frame();
    renderer.present(surface);

    REQUIRE(surface.present_width == 24);
    REQUIRE(surface.present_height == 12);
    REQUIRE(surface.present_regions.size() == 1);
    REQUIRE(surface.present_regions.front() == damage_regions.front());
    REQUIRE(renderer.last_hotspot_counters().gpu_present_region_count == 1);
    REQUIRE(renderer.last_hotspot_counters().gpu_present_path ==
            nk::GpuPresentPath::SoftwareUpload);
}

TEST_CASE("SoftwareRenderer forwards logical font sizes to text shaping on Windows", "[renderer]") {
    nk::SnapshotContext snapshot;
    nk::FontDescriptor font{
        .family = "System",
        .size = 12.0F,
        .weight = nk::FontWeight::Regular,
    };
    snapshot.add_text({2.0F, 3.0F}, "Scale", nk::Color::from_rgb(0, 0, 0), font);
    auto root = snapshot.take_root();
    REQUIRE(root != nullptr);

    nk::SoftwareRenderer renderer;
    RecordingTextShaper text_shaper;
    renderer.set_text_shaper(&text_shaper);
    renderer.begin_frame({40.0F, 20.0F}, 2.0F);
    renderer.render(*root);
    renderer.end_frame();

#if defined(_WIN32)
    REQUIRE(std::fabs(text_shaper.last_shaped_font_size - 12.0F) < 0.01F);
#else
    REQUIRE(std::fabs(text_shaper.last_shaped_font_size - 24.0F) < 0.01F);
#endif
}

#if defined(_WIN32)
TEST_CASE("DirectX shapes wrapped text with logical width in the text cache",
          "[renderer][directx][text]") {
    const auto backend = GENERATE(nk::RendererBackend::D3D11, nk::RendererBackend::D3D12);
    auto renderer = nk::create_renderer(backend);
    REQUIRE(renderer != nullptr);

    RecordingTextShaper text_shaper;
    renderer->set_text_shaper(&text_shaper);

    const nk::FontDescriptor font{
        .family = "System",
        .size = 12.0F,
        .weight = nk::FontWeight::Regular,
    };

    auto render_wrapped = [&](float max_width) {
        nk::SnapshotContext snapshot{&text_shaper};
        snapshot.add_wrapped_text({2.0F, 3.0F},
                                  "This sentence should wrap in the D3D11 renderer.",
                                  nk::Color::from_rgb(0, 0, 0),
                                  font,
                                  max_width);
        auto root = snapshot.take_root();
        REQUIRE(root != nullptr);

        renderer->begin_frame({240.0F, 120.0F}, 2.0F);
        renderer->render(*root);
        renderer->end_frame();
    };

    render_wrapped(140.0F);
    REQUIRE(text_shaper.wrapped_shape_count == 1);
    REQUIRE(text_shaper.shape_count == 0);
    REQUIRE(std::fabs(text_shaper.last_shaped_font_size - 12.0F) < 0.01F);
    REQUIRE(std::fabs(text_shaper.last_wrapped_shape_max_width - 140.0F) < 0.01F);
    REQUIRE(renderer->last_hotspot_counters().text_shape_count == 1);

    render_wrapped(140.0F);
    REQUIRE(text_shaper.wrapped_shape_count == 1);
    REQUIRE(renderer->last_hotspot_counters().text_shape_cache_hit_count == 1);

    render_wrapped(90.0F);
    REQUIRE(text_shaper.wrapped_shape_count == 2);
    REQUIRE(std::fabs(text_shaper.last_wrapped_shape_max_width - 90.0F) < 0.01F);
    REQUIRE(renderer->last_hotspot_counters().text_shape_count == 1);
}
#endif

namespace {

const nk::RenderNode* find_text_node(const nk::RenderNode& node) {
    if (node.kind() == nk::RenderNodeKind::Text) {
        return &node;
    }
    for (const auto& child : node.children()) {
        if (const auto* found = find_text_node(*child)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

TEST_CASE("ShadowNode renders a blurred outset shadow in software", "[renderer][shadow]") {
    nk::SnapshotContext snapshot;
    // Black shadow with 4px blur, no offset, behind a 10×10 rect centered at (10,10).
    snapshot.add_shadow(
        {10.0F, 10.0F, 10.0F, 10.0F}, nk::Color{0.0F, 0.0F, 0.0F, 1.0F}, 0.0F, 0.0F, 4.0F);
    auto root = snapshot.take_root();
    REQUIRE(root != nullptr);

    nk::SoftwareRenderer renderer;
    renderer.begin_frame({30.0F, 30.0F}, 1.0F);
    renderer.render(*root);
    renderer.end_frame();

    // Inside the shadow rect core: should be dark (blended black onto white).
    const auto inside = pixel_at(renderer, 14, 14);
    REQUIRE(inside.r < 30);
    REQUIRE(inside.g < 30);
    REQUIRE(inside.b < 30);

    // At the blur edge (4px outside the shadow rect): should be partially faded.
    const auto edge = pixel_at(renderer, 7, 14);
    REQUIRE(edge.r > 100);
    REQUIRE(edge.r < 255);

    // Far outside: untouched white background.
    const auto outside = pixel_at(renderer, 2, 2);
    REQUIRE(outside.r == 255);
    REQUIRE(outside.g == 255);
    REQUIRE(outside.b == 255);
}

TEST_CASE("LinearGradientNode renders a vertical color ramp in software", "[renderer][gradient]") {
    nk::SnapshotContext snapshot;
    // Red at top → blue at bottom, 20×20 rect.
    snapshot.add_linear_gradient({0.0F, 0.0F, 20.0F, 20.0F},
                                 nk::Color{1.0F, 0.0F, 0.0F, 1.0F},
                                 nk::Color{0.0F, 0.0F, 1.0F, 1.0F},
                                 nk::Orientation::Vertical);
    auto root = snapshot.take_root();
    REQUIRE(root != nullptr);

    nk::SoftwareRenderer renderer;
    renderer.begin_frame({20.0F, 20.0F}, 1.0F);
    renderer.render(*root);
    renderer.end_frame();

    // Top row: mostly red.
    const auto top = pixel_at(renderer, 10, 1);
    REQUIRE(top.r > 200);
    REQUIRE(top.b < 55);

    // Bottom row: mostly blue.
    const auto bottom = pixel_at(renderer, 10, 18);
    REQUIRE(bottom.r < 55);
    REQUIRE(bottom.b > 200);

    // Middle: roughly equal red and blue (~127 each).
    const auto mid = pixel_at(renderer, 10, 10);
    REQUIRE(mid.r >= 100);
    REQUIRE(mid.r <= 155);
    REQUIRE(mid.b >= 100);
    REQUIRE(mid.b <= 155);
}

TEST_CASE("SnapshotContext::add_text measures text bounds when a shaper is provided",
          "[renderer][text-bounds]") {
    RecordingTextShaper shaper;
    nk::SnapshotContext snapshot{&shaper};
    nk::FontDescriptor font{
        .family = "System",
        .size = 18.0F,
        .weight = nk::FontWeight::Regular,
    };

    snapshot.add_text({5.0F, 7.0F}, "Hello", nk::Color::from_rgb(0, 0, 0), font);

    auto root = snapshot.take_root();
    REQUIRE(root != nullptr);
    const auto* text_node = find_text_node(*root);
    REQUIRE(text_node != nullptr);

    // RecordingTextShaper::measure returns {font.size, font.size}, so with
    // a 18pt font we expect bounds {5, 7, 18, 18}.
    const auto& bounds = text_node->bounds();
    REQUIRE(bounds.x == 5.0F);
    REQUIRE(bounds.y == 7.0F);
    REQUIRE(bounds.width == 18.0F);
    REQUIRE(bounds.height == 18.0F);
}

TEST_CASE("OpacityNode multiplies child alpha in software rendering", "[renderer][opacity]") {
    nk::SnapshotContext snapshot;
    snapshot.push_opacity({0.0F, 0.0F, 20.0F, 20.0F}, 0.5F);
    snapshot.add_color_rect({2.0F, 2.0F, 4.0F, 4.0F}, nk::Color{1.0F, 0.0F, 0.0F, 1.0F});
    snapshot.pop_container();

    auto root = snapshot.take_root();
    REQUIRE(root != nullptr);

    nk::SoftwareRenderer renderer;
    renderer.begin_frame({20.0F, 20.0F}, 1.0F);
    renderer.render(*root);
    renderer.end_frame();

    // The red rect at (2,2)-(6,6) should be blended at 50% opacity onto
    // the white background. Expected: R = 255*0.5 + 255*0.5 = 255,
    // G = 0*0.5 + 255*0.5 = 127, B = same as G. Actually with premultiplied
    // alpha blending: dst = src*alpha + dst*(1-alpha).
    // src = (1,0,0,0.5), dst = (1,1,1,1) → result = (1, 0.5, 0.5, 1)
    // → (255, 127, 127, 255)
    const auto inside = pixel_at(renderer, 3, 3);
    REQUIRE(inside.r == 255);
    REQUIRE(inside.g >= 126);
    REQUIRE(inside.g <= 128);
    REQUIRE(inside.b >= 126);
    REQUIRE(inside.b <= 128);
    REQUIRE(inside.a == 255);

    // Outside the opacity rect, the background is untouched.
    const auto outside = pixel_at(renderer, 10, 10);
    REQUIRE(outside.r == 255);
    REQUIRE(outside.g == 255);
    REQUIRE(outside.b == 255);
}

TEST_CASE("SnapshotContext::add_text falls back to zero-size bounds without a shaper",
          "[renderer][text-bounds]") {
    nk::SnapshotContext snapshot; // no shaper
    nk::FontDescriptor font{
        .family = "System",
        .size = 14.0F,
        .weight = nk::FontWeight::Regular,
    };

    snapshot.add_text({2.0F, 3.0F}, "Unmeasured", nk::Color::from_rgb(0, 0, 0), font);

    auto root = snapshot.take_root();
    REQUIRE(root != nullptr);
    const auto* text_node = find_text_node(*root);
    REQUIRE(text_node != nullptr);

    // Without a shaper, bounds preserve the origin but have zero size —
    // the documented fallback behavior. Callers that rely on text bounds
    // for hit testing or clipping must provide a shaper.
    const auto& bounds = text_node->bounds();
    REQUIRE(bounds.x == 2.0F);
    REQUIRE(bounds.y == 3.0F);
    REQUIRE(bounds.width == 0.0F);
    REQUIRE(bounds.height == 0.0F);
}

// --- Damage tracking edge case tests ---

TEST_CASE("SoftwareRenderer handles multiple disjoint damage regions", "[renderer]") {
    nk::SnapshotContext first_snap;
    first_snap.add_color_rect({0.0F, 0.0F, 10.0F, 10.0F}, nk::Color::from_rgb(255, 0, 0));
    first_snap.add_color_rect({10.0F, 0.0F, 10.0F, 10.0F}, nk::Color::from_rgb(0, 255, 0));
    first_snap.add_color_rect({20.0F, 0.0F, 10.0F, 10.0F}, nk::Color::from_rgb(0, 0, 255));
    auto first = first_snap.take_root();

    nk::SoftwareRenderer renderer;
    renderer.begin_frame({30.0F, 10.0F}, 1.0F);
    renderer.render(*first);
    renderer.end_frame();

    // Frame 2: damage left and right bands, change colors.
    nk::SnapshotContext second_snap;
    second_snap.add_color_rect({0.0F, 0.0F, 10.0F, 10.0F}, nk::Color::from_rgb(255, 255, 0));
    second_snap.add_color_rect({10.0F, 0.0F, 10.0F, 10.0F}, nk::Color::from_rgb(0, 255, 0));
    second_snap.add_color_rect({20.0F, 0.0F, 10.0F, 10.0F}, nk::Color::from_rgb(0, 255, 255));
    auto second = second_snap.take_root();

    renderer.begin_frame({30.0F, 10.0F}, 1.0F);
    const std::array<nk::Rect, 2> damage = {
        nk::Rect{0.0F, 0.0F, 10.0F, 10.0F},
        nk::Rect{20.0F, 0.0F, 10.0F, 10.0F},
    };
    renderer.set_damage_regions(damage);
    renderer.render(*second);
    renderer.end_frame();

    const auto left = pixel_at(renderer, 5, 5);
    const auto mid = pixel_at(renderer, 15, 5);
    const auto right = pixel_at(renderer, 25, 5);
    REQUIRE(left.r == 255);
    REQUIRE(left.g == 255);
    REQUIRE(left.b == 0);
    REQUIRE(mid.r == 0);
    REQUIRE(mid.g == 255);
    REQUIRE(mid.b == 0);
    REQUIRE(right.r == 0);
    REQUIRE(right.g == 255);
    REQUIRE(right.b == 255);
    REQUIRE(renderer.last_hotspot_counters().damage_region_count == 2);
}

TEST_CASE("SoftwareRenderer merges overlapping damage regions", "[renderer]") {
    nk::SoftwareRenderer renderer;
    renderer.begin_frame({30.0F, 10.0F}, 1.0F);
    const std::array<nk::Rect, 2> damage = {
        nk::Rect{0.0F, 0.0F, 15.0F, 10.0F},
        nk::Rect{10.0F, 0.0F, 15.0F, 10.0F},
    };
    renderer.set_damage_regions(damage);
    REQUIRE(renderer.last_hotspot_counters().damage_region_count == 1);
}

TEST_CASE("SoftwareRenderer treats zero-size damage as full redraw", "[renderer]") {
    nk::SnapshotContext snap;
    snap.add_color_rect({0.0F, 0.0F, 20.0F, 10.0F}, nk::Color::from_rgb(255, 0, 0));
    auto root = snap.take_root();

    nk::SoftwareRenderer renderer;
    renderer.begin_frame({20.0F, 10.0F}, 1.0F);
    renderer.render(*root);
    renderer.end_frame();

    renderer.begin_frame({20.0F, 10.0F}, 1.0F);
    const std::array<nk::Rect, 1> damage = {nk::Rect{5.0F, 5.0F, 0.0F, 0.0F}};
    renderer.set_damage_regions(damage);
    REQUIRE(renderer.last_hotspot_counters().damage_region_count == 0);
}

TEST_CASE("SoftwareRenderer falls back to full redraw with empty damage list", "[renderer]") {
    nk::SnapshotContext snap;
    snap.add_color_rect({0.0F, 0.0F, 20.0F, 10.0F}, nk::Color::from_rgb(128, 0, 0));
    auto root = snap.take_root();

    nk::SoftwareRenderer renderer;
    renderer.begin_frame({20.0F, 10.0F}, 1.0F);
    renderer.render(*root);
    renderer.end_frame();

    // Frame 2: empty damage = full redraw.
    nk::SnapshotContext snap2;
    snap2.add_color_rect({0.0F, 0.0F, 20.0F, 10.0F}, nk::Color::from_rgb(0, 128, 0));
    auto root2 = snap2.take_root();

    renderer.begin_frame({20.0F, 10.0F}, 1.0F);
    renderer.set_damage_regions({});
    renderer.render(*root2);
    renderer.end_frame();

    REQUIRE(renderer.last_hotspot_counters().damage_region_count == 0);
    const auto px = pixel_at(renderer, 10, 5);
    REQUIRE(px.r == 0);
    REQUIRE(px.g == 128);
}

TEST_CASE("SoftwareRenderer forces full redraw on viewport resize", "[renderer]") {
    nk::SnapshotContext snap;
    snap.add_color_rect({0.0F, 0.0F, 20.0F, 10.0F}, nk::Color::from_rgb(200, 0, 0));
    auto root = snap.take_root();

    nk::SoftwareRenderer renderer;
    renderer.begin_frame({20.0F, 10.0F}, 1.0F);
    renderer.render(*root);
    renderer.end_frame();
    REQUIRE(renderer.pixel_width() == 20);

    // Frame 2: resize viewport. Even with damage hint, full redraw should happen.
    nk::SnapshotContext snap2;
    snap2.add_color_rect({0.0F, 0.0F, 30.0F, 10.0F}, nk::Color::from_rgb(0, 200, 0));
    auto root2 = snap2.take_root();

    renderer.begin_frame({30.0F, 10.0F}, 1.0F);
    const std::array<nk::Rect, 1> damage = {nk::Rect{0.0F, 0.0F, 10.0F, 10.0F}};
    renderer.set_damage_regions(damage);
    renderer.render(*root2);
    renderer.end_frame();

    REQUIRE(renderer.pixel_width() == 30);
    // Pixel at x=25 should be green (full redraw happened despite small damage hint).
    const auto px = pixel_at(renderer, 25, 5);
    REQUIRE(px.g == 200);
}

TEST_CASE("SoftwareRenderer clamps damage region to viewport bounds", "[renderer]") {
    nk::SnapshotContext snap;
    snap.add_color_rect({0.0F, 0.0F, 20.0F, 10.0F}, nk::Color::from_rgb(100, 100, 100));
    auto root = snap.take_root();

    nk::SoftwareRenderer renderer;
    renderer.begin_frame({20.0F, 10.0F}, 1.0F);
    renderer.render(*root);
    renderer.end_frame();

    // Frame 2: damage extends well beyond viewport.
    nk::SnapshotContext snap2;
    snap2.add_color_rect({0.0F, 0.0F, 20.0F, 10.0F}, nk::Color::from_rgb(50, 50, 50));
    auto root2 = snap2.take_root();

    renderer.begin_frame({20.0F, 10.0F}, 1.0F);
    const std::array<nk::Rect, 1> damage = {nk::Rect{-5.0F, -5.0F, 30.0F, 20.0F}};
    renderer.set_damage_regions(damage);
    renderer.render(*root2);
    renderer.end_frame();

    // Should not crash and should still render correctly.
    REQUIRE(renderer.last_hotspot_counters().damage_region_count == 1);
    const auto px = pixel_at(renderer, 10, 5);
    REQUIRE(px.r == 50);
}

TEST_CASE("SoftwareRenderer preserves undamaged quadrants across consecutive partial redraws",
          "[renderer]") {
    // Frame 1: 4 quadrants with distinct colors.
    nk::SnapshotContext snap1;
    snap1.add_color_rect({0.0F, 0.0F, 10.0F, 10.0F}, nk::Color::from_rgb(255, 0, 0));  // TL red
    snap1.add_color_rect({10.0F, 0.0F, 10.0F, 10.0F}, nk::Color::from_rgb(0, 255, 0)); // TR green
    snap1.add_color_rect({0.0F, 10.0F, 10.0F, 10.0F}, nk::Color::from_rgb(0, 0, 255)); // BL blue
    snap1.add_color_rect({10.0F, 10.0F, 10.0F, 10.0F},
                         nk::Color::from_rgb(255, 255, 255)); // BR white
    auto root1 = snap1.take_root();

    nk::SoftwareRenderer renderer;
    renderer.begin_frame({20.0F, 20.0F}, 1.0F);
    renderer.render(*root1);
    renderer.end_frame();

    // Verify initial state.
    REQUIRE(pixel_at(renderer, 5, 5).r == 255);   // TL red
    REQUIRE(pixel_at(renderer, 15, 5).g == 255);  // TR green
    REQUIRE(pixel_at(renderer, 5, 15).b == 255);  // BL blue
    REQUIRE(pixel_at(renderer, 15, 15).r == 255); // BR white

    // Frame 2: damage only TL quadrant, change to yellow.
    nk::SnapshotContext snap2;
    snap2.add_color_rect({0.0F, 0.0F, 10.0F, 10.0F}, nk::Color::from_rgb(255, 255, 0));
    auto root2 = snap2.take_root();

    renderer.begin_frame({20.0F, 20.0F}, 1.0F);
    const std::array<nk::Rect, 1> damage2 = {nk::Rect{0.0F, 0.0F, 10.0F, 10.0F}};
    renderer.set_damage_regions(damage2);
    renderer.render(*root2);
    renderer.end_frame();

    REQUIRE(pixel_at(renderer, 5, 5).r == 255); // TL now yellow
    REQUIRE(pixel_at(renderer, 5, 5).g == 255);
    REQUIRE(pixel_at(renderer, 5, 5).b == 0);
    REQUIRE(pixel_at(renderer, 15, 5).g == 255);  // TR still green
    REQUIRE(pixel_at(renderer, 5, 15).b == 255);  // BL still blue
    REQUIRE(pixel_at(renderer, 15, 15).r == 255); // BR still white

    // Frame 3: damage only BR quadrant, change to cyan.
    nk::SnapshotContext snap3;
    snap3.add_color_rect({10.0F, 10.0F, 10.0F, 10.0F}, nk::Color::from_rgb(0, 255, 255));
    auto root3 = snap3.take_root();

    renderer.begin_frame({20.0F, 20.0F}, 1.0F);
    const std::array<nk::Rect, 1> damage3 = {nk::Rect{10.0F, 10.0F, 10.0F, 10.0F}};
    renderer.set_damage_regions(damage3);
    renderer.render(*root3);
    renderer.end_frame();

    REQUIRE(pixel_at(renderer, 5, 5).r == 255); // TL still yellow (from frame 2)
    REQUIRE(pixel_at(renderer, 5, 5).g == 255);
    REQUIRE(pixel_at(renderer, 15, 5).g == 255); // TR still green (never touched)
    REQUIRE(pixel_at(renderer, 5, 15).b == 255); // BL still blue (never touched)
    REQUIRE(pixel_at(renderer, 15, 15).r == 0);  // BR now cyan
    REQUIRE(pixel_at(renderer, 15, 15).g == 255);
    REQUIRE(pixel_at(renderer, 15, 15).b == 255);
    REQUIRE(renderer.last_hotspot_counters().damage_region_count == 1);
}

TEST_CASE("ClipStack flattens nested clips into bounded GPU slots", "[render][clip]") {
    // Four slots mirror the Vulkan draw-command clip capacity.
    nk::ClipStack stack(4);

    SECTION("plain pushes and pops are LIFO") {
        REQUIRE(stack.push({.rect = {0, 0, 100, 100}, .radius = 8.0F}));
        REQUIRE(stack.push({.rect = {10, 10, 50, 50}, .radius = 4.0F}));
        REQUIRE(stack.active().size() == 2);
        stack.pop();
        REQUIRE(stack.active().size() == 1);
        stack.pop();
        REQUIRE(stack.active().empty());
    }

    SECTION("rectangular clips share one slot via intersection") {
        REQUIRE(stack.push({.rect = {0, 0, 100, 100}, .radius = 0.0F}));
        REQUIRE(stack.push({.rect = {40, 40, 100, 100}, .radius = 0.0F}));
        REQUIRE(stack.active().size() == 1);
        const auto merged = stack.active()[0];
        REQUIRE(merged.rect.x == 40.0F);
        REQUIRE(merged.rect.y == 40.0F);
        REQUIRE(merged.rect.width == 60.0F);
        REQUIRE(merged.rect.height == 60.0F);

        // Popping the merged clip restores the original slot.
        stack.pop();
        REQUIRE(stack.active().size() == 1);
        REQUIRE(stack.active()[0].rect.width == 100.0F);
    }

    SECTION("a clip that already contains an active clip consumes no slot") {
        REQUIRE(stack.push({.rect = {20, 20, 40, 40}, .radius = 6.0F}));
        REQUIRE(stack.push({.rect = {0, 0, 200, 200}, .radius = 0.0F}));
        REQUIRE(stack.active().size() == 1);
        stack.pop();
        REQUIRE(stack.active().size() == 1);
        stack.pop();
        REQUIRE(stack.active().empty());
    }

    SECTION("overflow fails without corrupting the stack") {
        for (int i = 0; i < 4; ++i) {
            REQUIRE(stack.push({.rect = {static_cast<float>(i), 0, 100, 100}, .radius = 2.0F + i}));
        }
        REQUIRE_FALSE(stack.push({.rect = {50, 50, 10, 10}, .radius = 5.0F}));
        REQUIRE(stack.active().size() == 4);
        for (int i = 0; i < 4; ++i) {
            stack.pop();
        }
        REQUIRE(stack.active().empty());
    }

    SECTION("the showcase nesting pattern fits") {
        // Scroll-area viewport, inset stage, table body: rounded clips.
        REQUIRE(stack.push({.rect = {0, 0, 900, 600}, .radius = 12.0F}));
        REQUIRE(stack.push({.rect = {20, 20, 860, 400}, .radius = 10.0F}));
        REQUIRE(stack.push({.rect = {30, 30, 840, 380}, .radius = 12.0F}));
        // Table header and rows: rectangular sections, sharing the same slot.
        REQUIRE(stack.push({.rect = {31, 31, 838, 28}, .radius = 0.0F}));
        REQUIRE(stack.active().size() == 4);
        stack.pop();
        REQUIRE(stack.push({.rect = {31, 60, 838, 349}, .radius = 0.0F}));
        REQUIRE(stack.active().size() == 4);
        stack.pop();
        REQUIRE(stack.active().size() == 3);
    }
}

TEST_CASE("ShapedText rejects bitmap data that does not match its dimensions", "[renderer]") {
    nk::ShapedText shaped;
    REQUIRE_THROWS_AS(shaped.set_bitmap({0, 0, 0, 255}, 2, 2), std::invalid_argument);
    REQUIRE_THROWS_AS(shaped.set_bitmap({}, -1, 1), std::invalid_argument);
    REQUIRE(shaped.bitmap_data() == nullptr);
    REQUIRE(shaped.bitmap_width() == 0);
    REQUIRE(shaped.bitmap_height() == 0);
    REQUIRE_NOTHROW(shaped.set_bitmap({}, 0, 0));
}

TEST_CASE("SoftwareRenderer rejects oversized and non-finite frame dimensions", "[renderer]") {
    nk::SoftwareRenderer renderer;
    renderer.begin_frame({16384.0F, 16384.0F}, 1.0F);
    REQUIRE(renderer.pixel_width() == 0);
    REQUIRE(renderer.pixel_height() == 0);

    renderer.begin_frame({std::nanf(""), 20.0F}, 1.0F);
    REQUIRE(renderer.pixel_width() == 0);
    renderer.begin_frame({HUGE_VALF, 20.0F}, 1.0F);
    REQUIRE(renderer.pixel_width() == 0);

    renderer.begin_frame({20.0F, 20.0F}, 1.0F);
    REQUIRE(renderer.pixel_width() == 20);
    REQUIRE(renderer.pixel_height() == 20);
}
