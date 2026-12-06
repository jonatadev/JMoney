#pragma once

#include <cctype>
#include <charconv>
#include <string>
#include <string_view>
#include <vector>

namespace jmoney::domain::internal {

inline std::string trim(std::string_view sv) {
    size_t first = 0;
    while (first < sv.size() && std::isspace(static_cast<unsigned char>(sv[first]))) {
        ++first;
    }
    size_t last = sv.size();
    while (last > first && std::isspace(static_cast<unsigned char>(sv[last - 1]))) {
        --last;
    }
    return std::string(sv.substr(first, last - first));
}

inline std::string to_upper(std::string_view sv) {
    std::string out(sv);
    for (char& c : out) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return out;
}

inline std::string sanitize_pipe(std::string_view sv) {
    std::string out(sv);
    for (char& c : out) {
        if (c == '|' || c == '\n' || c == '\r') {
            c = ' ';
        }
    }
    return out;
}

inline std::vector<std::string_view> split_pipe_view(std::string_view line) {
    std::vector<std::string_view> parts;
    parts.reserve(14);
    size_t start = 0;
    while (start <= line.size()) {
        size_t pos = line.find('|', start);
        if (pos == std::string_view::npos) {
            parts.push_back(line.substr(start));
            break;
        }
        parts.push_back(line.substr(start, pos - start));
        start = pos + 1;
    }
    return parts;
}

template <typename Int>
inline bool parse_int_sv(std::string_view sv, Int& out) noexcept {
    if (sv.empty()) return false;
    auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), out);
    return ec == std::errc{} && ptr == sv.data() + sv.size();
}

} // namespace jmoney::domain::internal
