/// @file settings.cpp
/// @brief Implementation of the persistent Settings store.

#include <array>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <nk/model/settings.h>
#include <string>
#include <string_view>
#include <system_error>

#if !defined(_WIN32)
#include <fcntl.h>
#include <unistd.h>
#endif

#if defined(_WIN32)
#include <fcntl.h>
#include <io.h>
#include <objbase.h>
#include <share.h>
#include <sys/stat.h>
#include <windows.h>
#endif

namespace nk {

namespace {

// Keep accepting leading whitespace and an explicit plus in hand-edited settings.
template <typename T> T parse_numeric_setting(std::string_view text, T fallback) {
    const auto start = text.find_first_not_of(" \t\r\n\f\v");
    if (start == std::string_view::npos) {
        return fallback;
    }
    text.remove_prefix(start);
    if (text.starts_with('+')) {
        text.remove_prefix(1);
        if (text.starts_with('-')) {
            return fallback;
        }
    }
    T value{};
    const auto* begin = text.data();
    const auto* end = begin + text.size();
    const auto [ptr, ec] = std::from_chars(begin, end, value);
    return ec == std::errc{} && ptr == end ? value : fallback;
}

constexpr std::size_t MaxSettingsBytes = 1U << 20;
constexpr std::array<char, 16> kHexDigits = {
    '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'A', 'B', 'C', 'D', 'E', 'F'};

// Percent-encode any byte present in @p reserved, plus '%' itself. Encoding is
// layered: the file layer and the list layer each escape their own structural
// characters (and '%'), so nested encoding round-trips cleanly.
std::string percent_encode(std::string_view text, std::string_view reserved) {
    std::string out;
    out.reserve(text.size());
    for (const char ch : text) {
        const bool is_reserved = ch == '%' || reserved.find(ch) != std::string_view::npos;
        if (is_reserved) {
            const auto byte = static_cast<unsigned char>(ch);
            out.push_back('%');
            out.push_back(kHexDigits[byte >> 4]);
            out.push_back(kHexDigits[byte & 0x0F]);
        } else {
            out.push_back(ch);
        }
    }
    return out;
}

int hex_value(char ch) {
    if (ch >= '0' && ch <= '9') {
        return ch - '0';
    }
    if (ch >= 'a' && ch <= 'f') {
        return ch - 'a' + 10;
    }
    if (ch >= 'A' && ch <= 'F') {
        return ch - 'A' + 10;
    }
    return -1;
}

std::string percent_decode(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '%' && i + 2 < text.size()) {
            const int high = hex_value(text[i + 1]);
            const int low = hex_value(text[i + 2]);
            if (high >= 0 && low >= 0) {
                out.push_back(static_cast<char>((high << 4) | low));
                i += 2;
                continue;
            }
        }
        out.push_back(text[i]);
    }
    return out;
}

// File-structural characters: line and record separators.
constexpr std::string_view kFileReserved = "=\n\r";
// List-structural character: the element separator.
constexpr std::string_view kListReserved = ",";

std::vector<std::string> split_list(std::string_view raw) {
    std::vector<std::string> out;
    if (raw.empty()) {
        return out;
    }
    if (raw == "%") {
        return {""};
    }
    std::size_t start = 0;
    while (true) {
        const std::size_t comma = raw.find(',', start);
        const std::string_view piece = raw.substr(
            start, comma == std::string_view::npos ? std::string_view::npos : comma - start);
        out.push_back(percent_decode(piece));
        if (comma == std::string_view::npos) {
            break;
        }
        start = comma + 1;
    }
    return out;
}

std::string join_list(const std::vector<std::string>& values) {
    // A literal percent is always escaped to %25, so a lone percent is
    // unambiguous. Preserve the legacy empty encoding for an empty list.
    if (values.size() == 1 && values.front().empty()) {
        return "%";
    }
    std::string out;
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i != 0) {
            out.push_back(',');
        }
        out += percent_encode(values[i], kListReserved);
    }
    return out;
}

bool single_path_segment(std::string_view name) {
    return !name.empty() && name != "." && name != ".." &&
           name.find_first_of("/\\:") == std::string_view::npos &&
           name.find('\0') == std::string_view::npos;
}

} // namespace

std::filesystem::path Settings::default_path(std::string_view app_name) {
    if (!single_path_segment(app_name)) {
        return {};
    }
    const std::string name(app_name);
#if defined(_WIN32)
    if (const char* appdata = std::getenv("APPDATA"); appdata != nullptr && *appdata != '\0') {
        return std::filesystem::path(appdata) / name / "settings.conf";
    }
#elif defined(__APPLE__)
    if (const char* home = std::getenv("HOME"); home != nullptr && *home != '\0') {
        return std::filesystem::path(home) / "Library" / "Application Support" / name /
               "settings.conf";
    }
#else
    if (const char* xdg = std::getenv("XDG_CONFIG_HOME"); xdg != nullptr && *xdg != '\0') {
        return std::filesystem::path(xdg) / name / "settings.conf";
    }
    if (const char* home = std::getenv("HOME"); home != nullptr && *home != '\0') {
        return std::filesystem::path(home) / ".config" / name / "settings.conf";
    }
#endif
    return std::filesystem::path(name) / "settings.conf";
}

Settings::Settings(std::filesystem::path file) : file_(std::move(file)) {}

bool Settings::load() {
    values_.clear();
    std::error_code ec;
    const auto size = std::filesystem::file_size(file_, ec);
    if (ec || size > MaxSettingsBytes) {
        return false;
    }
    std::ifstream in(file_, std::ios::binary);
    if (!in) {
        return false;
    }
    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            continue;
        }
        const std::size_t eq = line.find('=');
        if (eq == std::string::npos) {
            continue;
        }
        std::string key = percent_decode(std::string_view(line).substr(0, eq));
        std::string value = percent_decode(std::string_view(line).substr(eq + 1));
        values_.insert_or_assign(std::move(key), std::move(value));
    }
    return true;
}

bool Settings::save() const {
    std::error_code ec;
    const std::filesystem::path parent = file_.parent_path();
    if (!parent.empty()) {
        std::filesystem::create_directories(parent, ec);
        if (ec) {
            return false;
        }
    }

    // Encode before opening the temporary file so allocation failures leave no scratch file.
    std::string encoded;
    for (const auto& [key, value] : values_) {
        if (key.size() > MaxSettingsBytes || value.size() > MaxSettingsBytes) {
            return false;
        }
        encoded += percent_encode(key, kFileReserved);
        encoded += '=';
        encoded += percent_encode(value, kFileReserved);
        encoded += '\n';
        if (encoded.size() > MaxSettingsBytes) {
            return false;
        }
    }

#if defined(_WIN32)
    GUID id{};
    wchar_t name[40]{};
    if (FAILED(CoCreateGuid(&id)) || StringFromGUID2(id, name, 40) == 0) {
        return false;
    }
    const auto temporary = parent / name;
    int fd = -1;
    if (_wsopen_s(&fd,
                  temporary.c_str(),
                  _O_WRONLY | _O_CREAT | _O_EXCL | _O_BINARY | _O_NOINHERIT,
                  _SH_DENYRW,
                  _S_IREAD | _S_IWRITE) != 0) {
        return false;
    }
    auto* out = _fdopen(fd, "wb");
#else
    auto temporary = (parent / ".nk-settings-XXXXXX").string();
    const int fd = ::mkostemp(temporary.data(), O_CLOEXEC);
    if (fd < 0) {
        return false;
    }
    auto* out = ::fdopen(fd, "wb");
#endif
    if (!out) {
#if defined(_WIN32)
        _close(fd);
#else
        ::close(fd);
#endif
        std::filesystem::remove(temporary, ec);
        return false;
    }
    const bool written = std::fwrite(encoded.data(), 1, encoded.size(), out) == encoded.size() &&
                         std::fflush(out) == 0;
#if defined(_WIN32)
    const bool flushed = written && _commit(fd) == 0;
    // CRT descriptors do not share delete access. Close before replacing the destination.
    if (std::fclose(out) == 0 && flushed &&
        MoveFileExW(temporary.c_str(),
                    file_.c_str(),
                    MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0) {
        return true;
    }
#else
    if (written && ::fsync(fd) == 0) {
        std::filesystem::rename(temporary, file_, ec);
        if (!ec) {
            return std::fclose(out) == 0;
        }
    }
    std::fclose(out);
#endif
    std::filesystem::remove(temporary, ec);
    return false;
}

void Settings::set_string(std::string_view key, std::string_view value) {
    values_.insert_or_assign(std::string(key), std::string(value));
}

std::string Settings::get_string(std::string_view key, std::string_view fallback) const {
    const auto it = values_.find(key);
    return it != values_.end() ? it->second : std::string(fallback);
}

void Settings::set_int(std::string_view key, std::int64_t value) {
    values_.insert_or_assign(std::string(key), std::to_string(value));
}

std::int64_t Settings::get_int(std::string_view key, std::int64_t fallback) const {
    const auto it = values_.find(key);
    return it == values_.end() ? fallback : parse_numeric_setting(it->second, fallback);
}

void Settings::set_bool(std::string_view key, bool value) {
    values_.insert_or_assign(std::string(key), value ? "true" : "false");
}

bool Settings::get_bool(std::string_view key, bool fallback) const {
    const auto it = values_.find(key);
    if (it == values_.end()) {
        return fallback;
    }
    if (it->second == "true" || it->second == "1") {
        return true;
    }
    if (it->second == "false" || it->second == "0") {
        return false;
    }
    return fallback;
}

void Settings::set_double(std::string_view key, double value) {
    // std::to_string fixes 6 fractional digits and loses precision. std::to_chars
    // emits the shortest decimal that round-trips back to the exact same double.
    std::array<char, 32> buffer{};
    const auto [ptr, ec] = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    std::string text = ec == std::errc() ? std::string(buffer.data(), ptr) : std::to_string(value);
    values_.insert_or_assign(std::string(key), std::move(text));
}

double Settings::get_double(std::string_view key, double fallback) const {
    const auto it = values_.find(key);
    return it == values_.end() ? fallback : parse_numeric_setting(it->second, fallback);
}

void Settings::set_string_list(std::string_view key, const std::vector<std::string>& values) {
    values_.insert_or_assign(std::string(key), join_list(values));
}

std::vector<std::string> Settings::get_string_list(std::string_view key) const {
    const auto it = values_.find(key);
    if (it == values_.end()) {
        return {};
    }
    return split_list(it->second);
}

void Settings::set_window_geometry(std::string_view key, const WindowGeometry& geometry) {
    set_string_list(key,
                    {std::to_string(geometry.x),
                     std::to_string(geometry.y),
                     std::to_string(geometry.width),
                     std::to_string(geometry.height)});
}

std::optional<WindowGeometry> Settings::get_window_geometry(std::string_view key) const {
    const std::vector<std::string> parts = get_string_list(key);
    if (parts.size() != 4) {
        return std::nullopt;
    }
    WindowGeometry geometry{};
    auto parse = [](const std::string& text, int& out) {
        const auto* end = text.data() + text.size();
        const auto result = std::from_chars(text.data(), end, out);
        return result.ec == std::errc{} && result.ptr == end;
    };
    if (!parse(parts[0], geometry.x) || !parse(parts[1], geometry.y) ||
        !parse(parts[2], geometry.width) || !parse(parts[3], geometry.height)) {
        return std::nullopt;
    }
    return geometry;
}

void Settings::push_recent_file(std::string_view path,
                                std::size_t max_entries,
                                std::string_view key) {
    std::vector<std::string> recents = get_string_list(key);
    const std::string entry(path);
    for (auto it = recents.begin(); it != recents.end();) {
        it = (*it == entry) ? recents.erase(it) : it + 1;
    }
    recents.insert(recents.begin(), entry);
    if (max_entries != 0 && recents.size() > max_entries) {
        recents.resize(max_entries);
    }
    set_string_list(key, recents);
}

std::vector<std::string> Settings::recent_files(std::string_view key) const {
    return get_string_list(key);
}

bool Settings::contains(std::string_view key) const {
    return values_.find(key) != values_.end();
}

void Settings::remove(std::string_view key) {
    const auto it = values_.find(key);
    if (it != values_.end()) {
        values_.erase(it);
    }
}

void Settings::clear() {
    values_.clear();
}

} // namespace nk
