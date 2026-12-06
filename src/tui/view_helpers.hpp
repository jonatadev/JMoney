#pragma once

#include <cctype>
#include <string>
#include <string_view>

namespace jmoney::tui::internal {

inline std::string to_upper_str(std::string_view sv) {
    std::string out(sv);
    for (char& c : out) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return out;
}

inline std::string pad_or_trunc(std::string_view sv, size_t width) {
    if (sv.size() >= width) {
        return std::string(sv.substr(0, width));
    }
    std::string out(sv);
    out.append(width - sv.size(), ' ');
    return out;
}

} // namespace jmoney::tui::internal
