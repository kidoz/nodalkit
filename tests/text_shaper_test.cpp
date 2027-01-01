/// @file text_shaper_test.cpp
/// @brief Regression tests for platform text shaping output.

#include "../src/text/text_boundaries.h"

#include <algorithm>
#include <array>
#include <catch2/catch_approx.hpp>
#include <catch2/catch_test_macros.hpp>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <nk/text/font.h>
#include <nk/text/text_shaper.h>
#include <optional>
#include <string>

namespace {

std::size_t alpha_sum_for_rows(const nk::ShapedText& shaped, int row_begin, int row_end) {
    const auto* bitmap = shaped.bitmap_data();
    const int width = shaped.bitmap_width();
    const int height = shaped.bitmap_height();
    if (bitmap == nullptr || width <= 0 || height <= 0) {
        return 0;
    }

    row_begin = std::clamp(row_begin, 0, height);
    row_end = std::clamp(row_end, 0, height);

    std::size_t alpha_sum = 0;
    for (int y = row_begin; y < row_end; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto idx = static_cast<std::size_t>((y * width + x) * 4 + 3);
            alpha_sum += bitmap[idx];
        }
    }
    return alpha_sum;
}

std::optional<std::size_t> first_covered_pixel_index(const nk::ShapedText& shaped) {
    const auto* bitmap = shaped.bitmap_data();
    const int width = shaped.bitmap_width();
    const int height = shaped.bitmap_height();
    if (bitmap == nullptr || width <= 0 || height <= 0) {
        return std::nullopt;
    }

    const auto pixel_count = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
    for (std::size_t pixel_index = 0; pixel_index < pixel_count; ++pixel_index) {
        if (bitmap[pixel_index * 4 + 3] != 0) {
            return pixel_index * 4;
        }
    }

    return std::nullopt;
}

bool channel_matches_tint(uint8_t actual, float component) {
    const auto expected = static_cast<int>(component * 255.0F);
    return std::abs(static_cast<int>(actual) - expected) <= 1;
}

[[maybe_unused]] std::optional<int> first_covered_row(const nk::ShapedText& shaped) {
    const auto* bitmap = shaped.bitmap_data();
    const int width = shaped.bitmap_width();
    const int height = shaped.bitmap_height();
    if (bitmap == nullptr || width <= 0 || height <= 0) {
        return std::nullopt;
    }

    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const auto idx = static_cast<std::size_t>((y * width + x) * 4 + 3);
            if (bitmap[idx] != 0) {
                return y;
            }
        }
    }

    return std::nullopt;
}

} // namespace

TEST_CASE("Text shaper hit testing returns editing boundaries", "[text][pointer]") {
    auto shaper = nk::TextShaper::create();
    REQUIRE(shaper);
    const nk::FontDescriptor font{.family = "monospace", .size = 18};
    CHECK(shaper->hit_test({}, font, 20) == 0);
    CHECK(shaper->hit_test("abcd", font, -100) == 0);
    CHECK(shaper->hit_test("abcd", font, 10000) == 4);
    for (const std::string text :
         {"e\u0301x", "a\U0001F469\u200D\U0001F4BBz", "ffi", "\u05D0\u05D1\u05D2"}) {
        const auto boundaries = nk::detail::grapheme_boundaries(text);
        for (int x = -2; x < 160; ++x) {
            const auto offset = shaper->hit_test(text, font, static_cast<float>(x));
            CHECK(std::find(boundaries.begin(), boundaries.end(), offset) != boundaries.end());
        }
    }
}

#if defined(__linux__)
TEST_CASE("Linux text hit testing follows run direction and font size", "[text][pointer]") {
    auto shaper = nk::TextShaper::create();
    REQUIRE(shaper);
    nk::FontDescriptor font{.family = "monospace", .size = 16};
    const std::string rtl = "\u05D0\u05D1\u05D2";
    CHECK(shaper->hit_test(rtl, font, -100) == rtl.size());
    CHECK(shaper->hit_test(rtl, font, 10000) == 0);
    const auto offset = shaper->hit_test("abcdefgh", font, 30);
    font.size *= 2;
    CHECK(shaper->hit_test("abcdefgh", font, 60) == offset);
    CHECK(shaper->hit_test("x", font, 10000) == 1);
}
#endif

TEST_CASE("Shaped text bitmaps keep more ink in the upper half for top-heavy glyphs", "[text]") {
    auto shaper = nk::TextShaper::create();
    REQUIRE(shaper != nullptr);

    nk::FontDescriptor font{
        .family = "System",
        .size = 36.0F,
        .weight = nk::FontWeight::Bold,
    };

    auto shaped = shaper->shape("P", font, nk::Color{0.0F, 0.0F, 0.0F, 1.0F});
    REQUIRE(shaped.bitmap_data() != nullptr);
    REQUIRE(shaped.bitmap_width() > 0);
    REQUIRE(shaped.bitmap_height() > 0);

    const int height = shaped.bitmap_height();
    const int top_band = std::max(1, height / 2);
    const int bottom_band = std::max(1, height / 4);

    const auto top_alpha = alpha_sum_for_rows(shaped, 0, top_band);
    const auto bottom_alpha = alpha_sum_for_rows(shaped, height - bottom_band, height);

    // An upright "P" should carry visibly more ink in the upper half than in
    // the bottom quarter. This still catches vertically inverted text
    // bitmaps, while being less sensitive to stem weight differences across
    // platform fonts.
    REQUIRE(top_alpha > bottom_alpha);
}

TEST_CASE("Shaped text baseline stays within the rasterized bitmap", "[text]") {
    auto shaper = nk::TextShaper::create();
    REQUIRE(shaper != nullptr);

    nk::FontDescriptor font{
        .family = "System",
        .size = 24.0F,
        .weight = nk::FontWeight::Regular,
    };

    auto shaped = shaper->shape("Baseline", font, nk::Color{0.0F, 0.0F, 0.0F, 1.0F});
    REQUIRE(shaped.bitmap_data() != nullptr);
    REQUIRE(shaped.bitmap_width() > 0);
    REQUIRE(shaped.bitmap_height() > 0);
    REQUIRE(shaped.baseline() >= 0.0F);
    REQUIRE(shaped.baseline() <= static_cast<float>(shaped.bitmap_height()));
}

TEST_CASE("Shaper measurement is stable under repeated identical calls", "[text]") {
    auto shaper = nk::TextShaper::create();
    REQUIRE(shaper != nullptr);

    nk::FontDescriptor font{
        .family = "System",
        .size = 18.0F,
        .weight = nk::FontWeight::Regular,
    };

    const auto first = shaper->measure("Stable", font);
    const auto second = shaper->measure("Stable", font);
    const auto third = shaper->measure("Stable", font);

    REQUIRE(first.width > 0.0F);
    REQUIRE(first.height > 0.0F);
    REQUIRE(first.width == Catch::Approx(second.width));
    REQUIRE(first.height == Catch::Approx(second.height));
    REQUIRE(first.width == Catch::Approx(third.width));
}

#ifdef __APPLE__
TEST_CASE("CoreText cached metrics distinguish text fonts and wrapping", "[text][macos][cache]") {
    auto shaper = nk::TextShaper::create();
    const std::array<nk::FontDescriptor, 5> fonts{{
        {.family = "Helvetica", .size = 18.0F},
        {.family = "Menlo", .size = 18.0F},
        {.family = "Helvetica", .size = 27.0F},
        {.family = "Helvetica", .size = 18.0F, .weight = nk::FontWeight::Bold},
        {.family = "Helvetica", .size = 18.0F, .style = nk::FontStyle::Italic},
    }};
    const std::array<std::string, 8> texts{{
        "iiii",
        "WWWW",
        "",
        "Wrapping text with several words and punctuation.",
        "Привет 世界 مرحبا 👩‍💻 é",
        std::string("Left\0Right", 10),
        "Text after the embedded NUL case",
        std::string("Invalid UTF-8: \xFF"),
    }};
    for (int pass = 0; pass < 2; ++pass) {
        for (const auto& font : fonts) {
            for (const auto& text : texts) {
                INFO("pass=" << pass << " family=" << font.family << " size=" << font.size);
                auto fresh = nk::TextShaper::create();
                const auto expected = fresh->measure(text, font);
                const auto actual = shaper->measure(text, font);
                REQUIRE(actual.width == expected.width);
                REQUIRE(actual.height == expected.height);
                for (const auto width : {70.0F, 180.0F, 70.25F}) {
                    const auto expected_wrapped = fresh->measure_wrapped(text, font, width);
                    const auto actual_wrapped = shaper->measure_wrapped(text, font, width);
                    REQUIRE(actual_wrapped.width == expected_wrapped.width);
                    REQUIRE(actual_wrapped.height == expected_wrapped.height);
                }
            }
            auto fresh = nk::TextShaper::create();
            const auto expected = fresh->shape("Italic fj WWW", font, {0.2F, 0.4F, 0.6F, 1.0F});
            const auto actual = shaper->shape("Italic fj WWW", font, {0.2F, 0.4F, 0.6F, 1.0F});
            REQUIRE(actual.bitmap_width() == expected.bitmap_width());
            REQUIRE(actual.bitmap_height() == expected.bitmap_height());
            REQUIRE(actual.baseline() == expected.baseline());
            const auto bytes = static_cast<std::size_t>(actual.bitmap_width()) *
                               static_cast<std::size_t>(actual.bitmap_height()) * 4;
            REQUIRE(std::equal(
                actual.bitmap_data(), actual.bitmap_data() + bytes, expected.bitmap_data()));
        }
    }
}

TEST_CASE("CoreText metric caches remain correct after eviction and scale changes",
          "[text][macos][cache]") {
    auto shaper = nk::TextShaper::create();
    const nk::FontDescriptor font{.family = "Helvetica", .size = 15.0F};
    const std::string text = "Revisit stable text after many unique measurements.";
    const auto original = shaper->measure(text, font);
    (void)shaper->measure_wrapped(text, font, 100.0F);
    for (int row = 0; row < 3000; ++row) {
        (void)shaper->measure("Unique row " + std::to_string(row), font);
    }
    for (int row = 0; row < 180; ++row) {
        (void)shaper->measure(std::string(4000, 'x') + std::to_string(row), font);
    }
    for (int size = 10; size < 50; ++size) {
        (void)shaper->measure("Font eviction",
                              {.family = "Menlo", .size = static_cast<float>(size)});
    }
    const auto check = [&](float scale = 1.0F) {
        auto fresh = nk::TextShaper::create();
        fresh->set_scale_factor(scale);
        const auto expected = fresh->measure(text, font);
        const auto wrapped = fresh->measure_wrapped(text, font, 100.0F);
        REQUIRE(shaper->measure(text, font).width == expected.width);
        REQUIRE(shaper->measure(text, font).height == expected.height);
        const auto actual_wrapped = shaper->measure_wrapped(text, font, 100.0F);
        REQUIRE(actual_wrapped.width == wrapped.width);
        REQUIRE(actual_wrapped.height == wrapped.height);
    };
    check();
    for (const auto scale : {2.0F, 2.0F, 1.0F}) {
        shaper->set_scale_factor(scale);
        check(scale);
    }
    shaper->set_system_default_family("Helvetica");
    check();
    shaper->set_system_default_family("Menlo", true);
    check();
    shaper->set_system_document_family("Times");
    check();
    const auto larger = shaper->measure(text, {.family = "Helvetica", .size = 30.0F});
    REQUIRE(larger.width > original.width);
    REQUIRE(larger.height > original.height);
    const std::string large_text(6000, 'M');
    const auto uncached = nk::TextShaper::create()->measure(large_text, font);
    REQUIRE(shaper->measure(large_text, font).width == uncached.width);
    REQUIRE(shaper->measure(large_text, font).height == uncached.height);
}

TEST_CASE("CoreText layout and hit testing follow the renderer's pixel font",
          "[text][macos][scale]") {
    auto shaper = nk::TextShaper::create();
    const nk::FontDescriptor font{.family = {}, .size = 13.5F};
    constexpr std::string_view text = "/Users/example/Projects/local/document";
    constexpr std::string_view paragraph = "Revisit stable text after many unique measurements.";
    for (const float scale : {1.0F, 2.0F, 1.5F, 1.0F}) {
        CAPTURE(scale);
        shaper->set_scale_factor(scale);
        auto pixels = font;
        pixels.size *= scale;
        for (const auto& face : {font, nk::FontDescriptor{.family = "Helvetica", .size = 15.0F}}) {
            CAPTURE(face.family);
            auto pixel_face = face;
            pixel_face.size *= scale;
            const auto run = shaper->shape(text, pixel_face, {0, 0, 0, 1});
            const float end = static_cast<float>(run.bitmap_width()) / scale;
            const auto measured = shaper->measure(text, face);
            REQUIRE(measured.width == end);
            REQUIRE(measured.height == static_cast<float>(run.bitmap_height()) / scale);
            REQUIRE(shaper->hit_test(text, face, end) == text.size());
        }
        for (const float width : {100.0F, 150.25F, 310.0F}) {
            CAPTURE(width);
            const auto bitmap =
                shaper->shape_wrapped(paragraph, pixels, {0, 0, 0, 1}, width * scale);
            const auto measured = shaper->measure_wrapped(paragraph, font, width);
            REQUIRE(measured.width == static_cast<float>(bitmap.bitmap_width()) / scale);
            REQUIRE(measured.height == static_cast<float>(bitmap.bitmap_height()) / scale);
        }
    }
}
#endif

TEST_CASE("Shaping an empty string returns an empty but valid bitmap", "[text]") {
    auto shaper = nk::TextShaper::create();
    REQUIRE(shaper != nullptr);

    nk::FontDescriptor font{
        .family = "System",
        .size = 20.0F,
        .weight = nk::FontWeight::Regular,
    };

    const auto measured = shaper->measure("", font);
    REQUIRE(measured.width >= 0.0F);
    REQUIRE(measured.height >= 0.0F);

    // shape() must not crash on an empty input. Either it returns no bitmap,
    // or a zero-area sized one — both are valid. What matters is that the
    // object is returned in a well-formed state and the caller can still
    // query its metadata.
    auto shaped = shaper->shape("", font, nk::Color{0.0F, 0.0F, 0.0F, 1.0F});
    REQUIRE(shaped.bitmap_width() >= 0);
    REQUIRE(shaped.bitmap_height() >= 0);
    if (shaped.bitmap_data() != nullptr) {
        REQUIRE(alpha_sum_for_rows(shaped, 0, shaped.bitmap_height()) == 0U);
    }
}

TEST_CASE("Shaped text preserves the requested tint for covered pixels", "[text]") {
    auto shaper = nk::TextShaper::create();
    REQUIRE(shaper != nullptr);

    nk::FontDescriptor font{
        .family = "System",
        .size = 28.0F,
        .weight = nk::FontWeight::SemiBold,
    };

    nk::Color color{0.25F, 0.5F, 0.75F, 1.0F};
    auto shaped = shaper->shape("Tint", font, color);
    REQUIRE(shaped.bitmap_data() != nullptr);

    auto pixel_index = first_covered_pixel_index(shaped);
    REQUIRE(pixel_index.has_value());

    const auto* bitmap = shaped.bitmap_data();
    REQUIRE(channel_matches_tint(bitmap[*pixel_index + 0], color.r));
    REQUIRE(channel_matches_tint(bitmap[*pixel_index + 1], color.g));
    REQUIRE(channel_matches_tint(bitmap[*pixel_index + 2], color.b));
    REQUIRE(bitmap[*pixel_index + 3] > 0);
}

#if defined(_WIN32)
TEST_CASE("Windows text shaper renders Unicode fallback glyphs", "[text][windows]") {
    auto shaper = nk::TextShaper::create();
    REQUIRE(shaper != nullptr);

    nk::FontDescriptor font{
        .family = "System",
        .size = 28.0F,
        .weight = nk::FontWeight::Regular,
    };

    auto shaped =
        shaper->shape("\xE6\xBC\xA2\xE5\xAD\x97", font, nk::Color{0.0F, 0.0F, 0.0F, 1.0F});
    REQUIRE(shaped.bitmap_data() != nullptr);
    REQUIRE(shaped.bitmap_width() > 0);
    REQUIRE(shaped.bitmap_height() > 0);
    REQUIRE(alpha_sum_for_rows(shaped, 0, shaped.bitmap_height()) > 0);
}

TEST_CASE("Windows text shaper renders emoji through system font fallback", "[text][windows]") {
    auto shaper = nk::TextShaper::create();
    REQUIRE(shaper != nullptr);

    nk::FontDescriptor font{
        .family = "System",
        .size = 28.0F,
        .weight = nk::FontWeight::Regular,
    };

    // U+1F600 GRINNING FACE — a 4-byte UTF-8 sequence that the base "Segoe UI"
    // family cannot cover, so DirectWrite must fall back to Segoe UI Emoji.
    const std::string emoji = "\xF0\x9F\x98\x80";
    const auto measured = shaper->measure(emoji, font);
    REQUIRE(measured.width > 0.0F);
    REQUIRE(measured.height > 0.0F);

    auto shaped = shaper->shape(emoji, font, nk::Color{0.0F, 0.0F, 0.0F, 1.0F});
    REQUIRE(shaped.bitmap_data() != nullptr);
    REQUIRE(shaped.bitmap_width() > 0);
    REQUIRE(shaped.bitmap_height() > 0);
    // The monochrome raster path draws the emoji's base glyph outline. A covering
    // fallback font produces ink; a host missing Segoe UI Emoji still yields a
    // sized .notdef box, so soft-pass instead of asserting on absent fonts.
    if (alpha_sum_for_rows(shaped, 0, shaped.bitmap_height()) == 0U) {
        SUCCEED("No emoji-capable fallback font installed on this host");
        return;
    }
    REQUIRE(alpha_sum_for_rows(shaped, 0, shaped.bitmap_height()) > 0U);
}

TEST_CASE("Windows text shaper renders symbol glyphs through fallback", "[text][windows]") {
    auto shaper = nk::TextShaper::create();
    REQUIRE(shaper != nullptr);

    nk::FontDescriptor font{
        .family = "System",
        .size = 28.0F,
        .weight = nk::FontWeight::Regular,
    };

    // U+2192 RIGHTWARDS ARROW, U+221E INFINITY, U+2605 BLACK STAR — symbols that
    // exercise DirectWrite fallback to Segoe UI Symbol / Segoe UI when the base
    // face lacks coverage.
    const std::string symbols = "\xE2\x86\x92\xE2\x88\x9E\xE2\x98\x85";
    const auto measured = shaper->measure(symbols, font);
    REQUIRE(measured.width > 0.0F);
    REQUIRE(measured.height > 0.0F);

    auto shaped = shaper->shape(symbols, font, nk::Color{0.0F, 0.0F, 0.0F, 1.0F});
    REQUIRE(shaped.bitmap_data() != nullptr);
    REQUIRE(shaped.bitmap_width() > 0);
    REQUIRE(shaped.bitmap_height() > 0);
    if (alpha_sum_for_rows(shaped, 0, shaped.bitmap_height()) == 0U) {
        SUCCEED("No symbol-capable fallback font installed on this host");
        return;
    }
    REQUIRE(alpha_sum_for_rows(shaped, 0, shaped.bitmap_height()) > 0U);
}

TEST_CASE("Windows text shaper widens mixed-script runs past their Latin prefix",
          "[text][windows]") {
    auto shaper = nk::TextShaper::create();
    REQUIRE(shaper != nullptr);

    nk::FontDescriptor font{
        .family = "System",
        .size = 24.0F,
        .weight = nk::FontWeight::Regular,
    };

    // DirectWrite must split this into fallback runs (Latin + CJK + emoji) within
    // one layout. Even on a host that maps uncovered codepoints to .notdef boxes,
    // those boxes still advance, so the mixed string is strictly wider than the
    // Latin prefix alone.
    const auto latin = shaper->measure("Hi", font);
    const auto mixed = shaper->measure("Hi\xE6\xBC\xA2\xF0\x9F\x98\x80", font);

    REQUIRE(latin.width > 0.0F);
    REQUIRE(mixed.width > latin.width);

    auto shaped =
        shaper->shape("Hi\xE6\xBC\xA2\xF0\x9F\x98\x80", font, nk::Color{0.0F, 0.0F, 0.0F, 1.0F});
    REQUIRE(shaped.bitmap_data() != nullptr);
    REQUIRE(static_cast<float>(shaped.bitmap_width()) >= mixed.width - 1.0F);
    REQUIRE(alpha_sum_for_rows(shaped, 0, shaped.bitmap_height()) > 0U);
}

TEST_CASE("Windows text shaper preserves top bitmap padding for baseline-correct placement",
          "[text][windows]") {
    auto shaper = nk::TextShaper::create();
    REQUIRE(shaper != nullptr);

    nk::FontDescriptor font{
        .family = "System",
        .size = 36.0F,
        .weight = nk::FontWeight::Bold,
    };

    auto shaped = shaper->shape("F", font, nk::Color{0.0F, 0.0F, 0.0F, 1.0F});
    REQUIRE(shaped.bitmap_data() != nullptr);
    REQUIRE(shaped.bitmap_width() > 0);
    REQUIRE(shaped.bitmap_height() > 0);

    auto top_row = first_covered_row(shaped);
    REQUIRE(top_row.has_value());
    REQUIRE(*top_row > 0);
}

TEST_CASE("Windows text shaper treats font sizes as logical UI pixels", "[text][windows]") {
    auto shaper = nk::TextShaper::create();
    REQUIRE(shaper != nullptr);

    nk::FontDescriptor font{
        .family = "System",
        .size = 12.0F,
        .weight = nk::FontWeight::Regular,
    };

    auto measured = shaper->measure("Hg", font);
    auto shaped = shaper->shape("Hg", font, nk::Color{0.0F, 0.0F, 0.0F, 1.0F});

    REQUIRE(measured.width > 0.0F);
    REQUIRE(measured.height > 0.0F);
    REQUIRE(shaped.bitmap_data() != nullptr);
    REQUIRE(shaped.bitmap_width() > 0);
    REQUIRE(shaped.bitmap_height() > 0);

    // NodalKit uses FontDescriptor::size as logical UI pixels. The previous
    // Windows implementation treated it as points, inflating 12 px text into
    // an ~16 px request and pushing layout/placement out of sync.
    REQUIRE(measured.height < 19.0F);
    REQUIRE(static_cast<float>(shaped.bitmap_height()) < 19.0F);
}

TEST_CASE("Windows text shaper wraps text to the requested logical width", "[text][windows]") {
    auto shaper = nk::TextShaper::create();
    REQUIRE(shaper != nullptr);

    nk::FontDescriptor font{
        .family = "System",
        .size = 14.0F,
        .weight = nk::FontWeight::Regular,
    };

    const std::string paragraph =
        "Windows wrapped labels need DirectWrite layout instead of falling back to one long line.";
    constexpr float max_width = 150.0F;

    const auto unwrapped = shaper->measure(paragraph, font);
    const auto wrapped = shaper->measure_wrapped(paragraph, font, max_width);

    REQUIRE(unwrapped.width > max_width);
    REQUIRE(wrapped.width <= max_width + 1.0F);
    REQUIRE(wrapped.height > unwrapped.height);

    auto shaped =
        shaper->shape_wrapped(paragraph, font, nk::Color{0.0F, 0.0F, 0.0F, 1.0F}, max_width);
    REQUIRE(shaped.bitmap_data() != nullptr);
    REQUIRE(shaped.bitmap_width() > 0);
    REQUIRE(shaped.bitmap_height() > 0);
    REQUIRE(shaped.text_size().width <= max_width + 1.0F);
    REQUIRE(static_cast<float>(shaped.bitmap_width()) <= max_width + 1.0F);
}

TEST_CASE("Windows wrapped text keeps logical width stable under device scale", "[text][windows]") {
    auto shaper = nk::TextShaper::create();
    REQUIRE(shaper != nullptr);

    nk::FontDescriptor font{
        .family = "System",
        .size = 14.0F,
        .weight = nk::FontWeight::Regular,
    };

    const std::string paragraph =
        "Scaled Windows text should use a high-resolution bitmap without changing layout width.";
    constexpr float max_width = 140.0F;

    shaper->set_scale_factor(2.0F);
    const auto wrapped = shaper->measure_wrapped(paragraph, font, max_width);
    auto shaped =
        shaper->shape_wrapped(paragraph, font, nk::Color{0.0F, 0.0F, 0.0F, 1.0F}, max_width);

    REQUIRE(wrapped.width <= max_width + 1.0F);
    REQUIRE(shaped.bitmap_data() != nullptr);
    REQUIRE(shaped.text_size().width <= max_width + 1.0F);
    REQUIRE(static_cast<float>(shaped.bitmap_width()) > shaped.text_size().width);
    REQUIRE(static_cast<float>(shaped.bitmap_width()) <= (max_width * 2.0F) + 2.0F);
}
#endif

#if defined(__linux__)
TEST_CASE("Linux shaper wraps long single-line text into multiple rendered lines",
          "[text][linux]") {
    auto shaper = nk::TextShaper::create();
    REQUIRE(shaper != nullptr);

    nk::FontDescriptor font{
        .family = "System",
        .size = 14.0F,
        .weight = nk::FontWeight::Regular,
    };

    const std::string paragraph =
        "The quick brown fox jumps over the lazy dog while humming a tune "
        "for the little audience of passing commas and semicolons.";
    const float max_width = 160.0F;

    auto measured = shaper->measure(paragraph, font);
    auto wrapped = shaper->measure_wrapped(paragraph, font, max_width);

    // Unwrapped should be well past the max width; wrapping must bring each line under it and
    // grow the layout vertically instead.
    REQUIRE(measured.width > max_width);
    REQUIRE(wrapped.width <= max_width);
    REQUIRE(wrapped.height > measured.height);

    auto shaped =
        shaper->shape_wrapped(paragraph, font, nk::Color{0.0F, 0.0F, 0.0F, 1.0F}, max_width);
    REQUIRE(shaped.bitmap_data() != nullptr);
    REQUIRE(shaped.bitmap_width() > 0);
    REQUIRE(shaped.bitmap_height() > 0);
    REQUIRE(static_cast<float>(shaped.bitmap_width()) <= max_width + 1.0F);
    REQUIRE(shaped.bitmap_height() > shaped.bitmap_width());
}

TEST_CASE("Linux shaper honors explicit newlines when wrapping", "[text][linux]") {
    auto shaper = nk::TextShaper::create();
    REQUIRE(shaper != nullptr);

    nk::FontDescriptor font{
        .family = "System",
        .size = 14.0F,
        .weight = nk::FontWeight::Regular,
    };

    const auto single_line = shaper->measure_wrapped("one two", font, 1000.0F);
    const auto two_lines = shaper->measure_wrapped("one\ntwo", font, 1000.0F);

    REQUIRE(single_line.height > 0.0F);
    REQUIRE(two_lines.height > single_line.height);
}

TEST_CASE("Linux shaper renders non-Latin text via fontconfig fallback", "[text][linux]") {
    auto shaper = nk::TextShaper::create();
    REQUIRE(shaper != nullptr);

    // Request a font family unlikely to cover CJK directly. The shaper should transparently
    // swap to a covering face via fontconfig's FC_CHARSET path when the host has one installed.
    // On hosts with no CJK-capable font, fc-match falls back to the primary font (which still
    // can't render the glyphs), so we soft-pass rather than assert ink.
    nk::FontDescriptor font{
        .family = "Liberation Sans",
        .size = 24.0F,
        .weight = nk::FontWeight::Regular,
    };

    const std::string cjk = "日本語"; // "Japanese language"
    auto measured = shaper->measure(cjk, font);
    auto shaped = shaper->shape(cjk, font, nk::Color{0.0F, 0.0F, 0.0F, 1.0F});

    // measurement + rasterization must not crash or return garbage sizes for non-Latin input,
    // regardless of whether a covering font is installed.
    REQUIRE(measured.width >= 0.0F);
    REQUIRE(measured.height >= 0.0F);

    if (shaped.bitmap_data() == nullptr || shaped.bitmap_width() <= 0 ||
        shaped.bitmap_height() <= 0) {
        SUCCEED("No CJK-capable font installed on this host; fallback path untested");
        return;
    }

    const auto alpha_sum = alpha_sum_for_rows(shaped, 0, shaped.bitmap_height());
    if (alpha_sum == 0U) {
        // Host lacks a font with glyphs for these codepoints — the shaper correctly produced a
        // sized-but-empty bitmap rather than crashing. Skip the ink assertion.
        SUCCEED("No CJK-capable font installed on this host; fallback produced empty bitmap");
        return;
    }
    REQUIRE(alpha_sum > 0U);
}

TEST_CASE("Linux shaper refuses oversized runs instead of overflowing the byte count",
          "[text][linux]") {
    auto shaper = nk::TextShaper::create();
    REQUIRE(shaper != nullptr);

    // 20k wide glyphs at a 192px em yield a run of several billion bytes. The
    // byte count must be computed overflow-free and the run refused, rather
    // than wrapping the int product (heap overflow) or attempting the
    // multi-gigabyte allocation.
    nk::FontDescriptor huge{
        .family = "System",
        .size = 144.0F,
        .weight = nk::FontWeight::Regular,
    };
    const std::string long_text(20000, 'M');
    const auto refused = shaper->shape(long_text, huge, nk::Color{0.0F, 0.0F, 0.0F, 1.0F});
    REQUIRE(refused.bitmap_data() == nullptr);

    // The shaper keeps working for sane sizes afterwards.
    nk::FontDescriptor sane{
        .family = "System",
        .size = 16.0F,
        .weight = nk::FontWeight::Regular,
    };
    const auto shaped = shaper->shape("NodalKit", sane, nk::Color{0.0F, 0.0F, 0.0F, 1.0F});
    REQUIRE(shaped.bitmap_data() != nullptr);
    REQUIRE(shaped.bitmap_width() > 0);
    REQUIRE(shaped.bitmap_height() > 0);
}
#endif
