/// @file settings_test.cpp
/// @brief Tests for the persistent Settings store.

#include <barrier>
#include <catch2/catch_test_macros.hpp>
#include <clocale>
#include <filesystem>
#include <fstream>
#include <nk/model/settings.h>
#include <string>
#include <thread>
#include <vector>

namespace {

// A unique-per-test temp file that removes itself on scope exit.
struct TempSettingsFile {
    std::filesystem::path path;

    explicit TempSettingsFile(const std::string& name)
        : path(std::filesystem::temp_directory_path() / ("nk_settings_test_" + name) /
               "settings.conf") {
        std::error_code ec;
        std::filesystem::remove_all(path.parent_path(), ec);
    }

    ~TempSettingsFile() {
        std::error_code ec;
        std::filesystem::remove_all(path.parent_path(), ec);
    }
};

} // namespace

TEST_CASE("typed values round-trip in memory", "[settings]") {
    nk::Settings settings(std::filesystem::path("unused"));

    settings.set_string("name", "Cxbx");
    settings.set_int("width", 1280);
    settings.set_bool("fullscreen", true);
    settings.set_double("scale", 1.5);

    CHECK(settings.get_string("name") == "Cxbx");
    CHECK(settings.get_int("width") == 1280);
    CHECK(settings.get_bool("fullscreen") == true);
    CHECK(settings.get_double("scale") == 1.5);
}

TEST_CASE("doubles round-trip at full precision through save and load", "[settings]") {
    TempSettingsFile temp("double_precision");

    // A value that std::to_string (6 fractional digits) would truncate.
    constexpr double precise = 0.123456789123;
    constexpr double large = 1234567.890123456;

    {
        nk::Settings settings(temp.path);
        settings.set_double("precise", precise);
        settings.set_double("large", large);
        // In-memory must already be exact, not just after reload.
        CHECK(settings.get_double("precise") == precise);
        REQUIRE(settings.save());
    }

    nk::Settings reloaded(temp.path);
    REQUIRE(reloaded.load());
    CHECK(reloaded.get_double("precise") == precise);
    CHECK(reloaded.get_double("large") == large);
}

TEST_CASE("Settings use decimal points regardless of the numeric locale", "[settings]") {
    nk::Settings settings("unused");
    const std::string original = std::setlocale(LC_NUMERIC, nullptr);
    for (const char* locale : {"de-DE", "de_DE.UTF-8", "fr_FR.UTF-8"}) {
        if (std::setlocale(LC_NUMERIC, locale) != nullptr) {
            break;
        }
    }
    settings.set_double("scale", 1.5);
    const auto value = settings.get_double("scale", -1);
    std::setlocale(LC_NUMERIC, original.c_str());
    CHECK(settings.get_string("scale") == "1.5");
    CHECK(value == 1.5);
    settings.set_string("scale", "1,5");
    CHECK(settings.get_double("scale", -1) == -1);
    settings.set_string("scale", "  +1.25e2");
    CHECK(settings.get_double("scale") == 125);
    settings.set_string("scale", "1e9999");
    CHECK(settings.get_double("scale", -1) == -1);
}

TEST_CASE("missing keys and bad parses return the fallback", "[settings]") {
    nk::Settings settings(std::filesystem::path("unused"));
    settings.set_string("not_a_number", "hello");

    CHECK(settings.get_string("absent", "default") == "default");
    CHECK(settings.get_int("absent", 42) == 42);
    CHECK(settings.get_bool("absent", true) == true);
    CHECK(settings.get_double("absent", 3.5) == 3.5);
    CHECK(settings.get_int("not_a_number", 7) == 7);
    CHECK(settings.get_double("not_a_number", 2.0) == 2.0);
}

TEST_CASE("values persist across save and load", "[settings]") {
    TempSettingsFile temp("persist");

    {
        nk::Settings settings(temp.path);
        settings.set_string("title", "Halo");
        settings.set_int("recent_count", 3);
        settings.set_bool("auto_convert", true);
        REQUIRE(settings.save());
    }

    nk::Settings reloaded(temp.path);
    REQUIRE(reloaded.load());
    CHECK(reloaded.get_string("title") == "Halo");
    CHECK(reloaded.get_int("recent_count") == 3);
    CHECK(reloaded.get_bool("auto_convert") == true);
}

TEST_CASE("loading a fresh (missing) file reports false and leaves an empty store", "[settings]") {
    TempSettingsFile temp("fresh");
    nk::Settings settings(temp.path);
    CHECK_FALSE(settings.load());
    CHECK(settings.size() == 0);
}

TEST_CASE("string lists survive separators and reserved characters", "[settings]") {
    TempSettingsFile temp("lists");

    const std::vector<std::string> tricky = {
        R"(C:\games\Halo, Combat Evolved.xbe)", // contains a comma
        "path=with=equals",                     // contains the record separator
        "percent%20literal",                    // contains a percent
        "line\nbreak",                          // contains a newline
        "",                                     // empty element
    };

    {
        nk::Settings settings(temp.path);
        settings.set_string_list("paths", tricky);
        REQUIRE(settings.save());
    }

    nk::Settings reloaded(temp.path);
    REQUIRE(reloaded.load());
    CHECK(reloaded.get_string_list("paths") == tricky);
}

TEST_CASE("empty and absent lists both yield an empty vector", "[settings]") {
    nk::Settings settings(std::filesystem::path("unused"));
    CHECK(settings.get_string_list("absent").empty());
    settings.set_string_list("empty", {});
    CHECK(settings.get_string_list("empty").empty());
}

TEST_CASE("recent files dedupe, promote, and trim", "[settings]") {
    nk::Settings settings(std::filesystem::path("unused"));

    settings.push_recent_file("a.xbe", 3);
    settings.push_recent_file("b.xbe", 3);
    settings.push_recent_file("c.xbe", 3);
    CHECK(settings.recent_files() == std::vector<std::string>{"c.xbe", "b.xbe", "a.xbe"});

    // Re-opening an older entry promotes it to the front without duplicating.
    settings.push_recent_file("a.xbe", 3);
    CHECK(settings.recent_files() == std::vector<std::string>{"a.xbe", "c.xbe", "b.xbe"});

    // Adding beyond the cap drops the oldest.
    settings.push_recent_file("d.xbe", 3);
    CHECK(settings.recent_files() == std::vector<std::string>{"d.xbe", "a.xbe", "c.xbe"});
}

TEST_CASE("window geometry round-trips and rejects malformed data", "[settings]") {
    TempSettingsFile temp("geometry");

    {
        nk::Settings settings(temp.path);
        settings.set_window_geometry(
            "main", nk::WindowGeometry{.x = 10, .y = 20, .width = 800, .height = 600});
        REQUIRE(settings.save());
    }

    nk::Settings reloaded(temp.path);
    REQUIRE(reloaded.load());
    const auto geometry = reloaded.get_window_geometry("main");
    REQUIRE(geometry.has_value());
    CHECK(geometry->x == 10);
    CHECK(geometry->y == 20);
    CHECK(geometry->width == 800);
    CHECK(geometry->height == 600);

    CHECK_FALSE(reloaded.get_window_geometry("absent").has_value());
    reloaded.set_string("broken", "not,four,ints");
    CHECK_FALSE(reloaded.get_window_geometry("broken").has_value());
}

TEST_CASE("contains, remove, and clear behave", "[settings]") {
    nk::Settings settings(std::filesystem::path("unused"));
    settings.set_string("a", "1");
    settings.set_string("b", "2");

    CHECK(settings.contains("a"));
    settings.remove("a");
    CHECK_FALSE(settings.contains("a"));
    CHECK(settings.contains("b"));

    settings.clear();
    CHECK(settings.size() == 0);
    CHECK_FALSE(settings.contains("b"));
}

TEST_CASE("load rejects a settings file larger than 1 MiB", "[settings]") {
    TempSettingsFile temp("oversized");
    std::filesystem::create_directories(temp.path.parent_path());
    {
        std::ofstream out(temp.path, std::ios::binary | std::ios::trunc);
        REQUIRE(out);
        out << "token=";
        out << std::string(1024U * 1024U, 'x');
        out << '\n';
    }
    nk::Settings settings(temp.path);
    settings.set_string("keep", "memory");
    CHECK_FALSE(settings.load());
    CHECK(settings.get_string("keep").empty());
}

TEST_CASE("default_path is under a per-app directory", "[settings]") {
    const std::filesystem::path path = nk::Settings::default_path("NodalKitTestApp");
    CHECK(path.filename() == "settings.conf");
    CHECK(path.parent_path().filename() == "NodalKitTestApp");
    CHECK(nk::Settings::default_path("").empty());
    CHECK(nk::Settings::default_path(".").empty());
    CHECK(nk::Settings::default_path("..").empty());
    CHECK(nk::Settings::default_path("a/b").empty());
    CHECK(nk::Settings::default_path("../escape").empty());
}

TEST_CASE("saved settings are owner-only on POSIX", "[settings]") {
    TempSettingsFile temp("permissions");
    nk::Settings settings(temp.path);
    settings.set_string("token", "value");
    REQUIRE(settings.save());
#if !defined(_WIN32)
    const auto permissions = std::filesystem::status(temp.path).permissions();
    const auto others = std::filesystem::perms::others_all | std::filesystem::perms::group_all;
    CHECK((permissions & others) == std::filesystem::perms::none);
    CHECK((permissions & std::filesystem::perms::owner_read) != std::filesystem::perms::none);
    CHECK((permissions & std::filesystem::perms::owner_write) != std::filesystem::perms::none);
#endif
}

TEST_CASE("Repeated saves replace content without leaving temporary files", "[settings]") {
    TempSettingsFile temp("atomic_replace");
    nk::Settings settings(temp.path);
    settings.set_string("value", "first");
    REQUIRE(settings.save());
    settings.set_string("value", "second");
    REQUIRE(settings.save());

    nk::Settings reloaded(temp.path);
    REQUIRE(reloaded.load());
    CHECK(reloaded.get_string("value") == "second");
    CHECK(std::distance(std::filesystem::directory_iterator(temp.path.parent_path()),
                        std::filesystem::directory_iterator{}) == 1);
}

TEST_CASE("Saving settings preserves neighboring files", "[settings]") {
    TempSettingsFile temp("neighbors");
    std::filesystem::create_directories(temp.path.parent_path());
    const auto neighbor = temp.path.parent_path() / "settings.conf.tmp";
    std::ofstream(neighbor) << "keep";
    nk::Settings settings(temp.path);
    REQUIRE(settings.save());
    std::string contents;
    std::ifstream(neighbor) >> contents;
    CHECK(contents == "keep");
    CHECK(std::distance(std::filesystem::directory_iterator(temp.path.parent_path()),
                        std::filesystem::directory_iterator{}) == 2);
}

TEST_CASE("Independent settings writers publish whole files", "[settings]") {
    TempSettingsFile temp("writers");
    std::barrier start(2);
    auto publish = [&](char marker, bool& saved) {
        nk::Settings settings(temp.path);
        settings.set_string("marker", std::string(1, marker));
        settings.set_string("payload", std::string(65536, marker));
        start.arrive_and_wait();
        saved = settings.save();
    };
    bool first = false;
    bool second = false;
    std::thread worker(publish, 'a', std::ref(first));
    publish('b', second);
    worker.join();
    REQUIRE(first);
    REQUIRE(second);
    nk::Settings settings(temp.path);
    REQUIRE(settings.load());
    const auto marker = settings.get_string("marker");
    REQUIRE((marker == "a" || marker == "b"));
    CHECK(settings.get_string("payload") == std::string(65536, marker.front()));
}

TEST_CASE("A failed settings replacement cleans up its scratch file", "[settings]") {
    TempSettingsFile temp("failed_replace");
    std::filesystem::create_directories(temp.path);
    nk::Settings settings(temp.path);
    settings.set_string("value", "new");
    CHECK_FALSE(settings.save());
    CHECK(std::filesystem::is_directory(temp.path));
    CHECK(std::distance(std::filesystem::directory_iterator(temp.path.parent_path()),
                        std::filesystem::directory_iterator{}) == 1);
}

TEST_CASE("Settings reject oversized encodings without replacing the last readable file",
          "[settings]") {
    TempSettingsFile temp("size_limit");
    nk::Settings settings(temp.path);
    constexpr std::size_t Limit = 1U << 20;
    const std::string exact(Limit - 3, 'x');
    settings.set_string("k", exact);
    REQUIRE(settings.save());
    REQUIRE(std::filesystem::file_size(temp.path) == Limit);
    settings.set_string("k", exact + "x");
    CHECK_FALSE(settings.save());
    settings.set_string("k", std::string(Limit / 2, '%'));
    CHECK_FALSE(settings.save());
    REQUIRE(settings.load());
    CHECK(settings.get_string("k") == exact);
}

TEST_CASE("Empty string list elements remain distinct on disk", "[settings]") {
    TempSettingsFile temp("singleton");
    nk::Settings settings(temp.path);
    settings.set_string_list("empty", {});
    settings.set_string_list("one", {""});
    settings.set_string_list("many", {"", ""});
    settings.set_string_list("percent", {"%"});
    REQUIRE(settings.save());
    nk::Settings loaded(temp.path);
    REQUIRE(loaded.load());
    CHECK(loaded.get_string_list("empty").empty());
    CHECK(loaded.get_string_list("one") == std::vector<std::string>{""});
    CHECK(loaded.get_string_list("many") == std::vector<std::string>{"", ""});
    CHECK(loaded.get_string_list("percent") == std::vector<std::string>{"%"});
}

TEST_CASE("Numeric settings reject trailing data and out-of-range geometry", "[settings]") {
    nk::Settings settings("unused");
    for (const auto& text :
         {"1,2,4294967297,200", "-2147483649,2,3,4", "1,2,3,", "0,1,2,3suffix"}) {
        settings.set_string("geometry", text);
        CHECK_FALSE(settings.get_window_geometry("geometry").has_value());
    }
    settings.set_string("number", std::string("42\0x", 4));
    CHECK(settings.get_int("number", -1) == -1);
    CHECK(settings.get_double("number", -1.0) == -1.0);
}
