#pragma once
#include <cstddef>
#include <string>
#include <string_view>

namespace nk::detail {
enum class TokenKind { Text, Keyword, Number, Literal, Comment };

struct CodeToken {
    TokenKind kind;
    std::string_view text;
};

// Line-local C++ tokenization. Quoted and commented braces never start folds.
inline CodeToken next_code_token(std::string_view line) {
    const auto first = line.front();
    auto digit = [](char c) { return c >= '0' && c <= '9'; };
    auto letter = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
               static_cast<unsigned char>(c) >= 128;
    };
    if (line.starts_with("//")) {
        return {TokenKind::Comment, line};
    }
    if (line.starts_with("/*")) {
        auto end = line.find("*/", 2);
        return {TokenKind::Comment, line.substr(0, end == line.npos ? end : end + 2)};
    }
    std::size_t n = 1;
    if (first == '"' || first == '\'') {
        while (n < line.size()) {
            char c = line[n++];
            if (c == first) {
                break;
            }
            if (c == '\\' && n < line.size()) {
                ++n;
            }
        }
        return {TokenKind::Literal, line.substr(0, n)};
    }
    if (digit(first)) {
        while (n < line.size() && (digit(line[n]) || line[n] == '.' || letter(line[n]))) {
            ++n;
        }
        return {TokenKind::Number, line.substr(0, n)};
    }
    if (letter(first) || first == '#') {
        while (n < line.size() && (letter(line[n]) || digit(line[n]))) {
            ++n;
        }
        constexpr std::string_view keywords =
            " alignas auto bool break case catch char class concept const consteval constexpr "
            "continue default delete do double else enum explicit export false float for if inline "
            "int long namespace new noexcept nullptr operator override private protected public "
            "requires return short signed static struct switch template this throw true try "
            "typedef typename union unsigned using virtual void while ";
        const auto word = line.substr(0, n);
        if (first == '#' || keywords.find(" " + std::string(word) + " ") != keywords.npos) {
            return {TokenKind::Keyword, word};
        }
    }
    return {TokenKind::Text, line.substr(0, n)};
}
} // namespace nk::detail
