#include "domain/formatting.hpp"
#include "domain/ledger_internal.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <ctime>
#include <iomanip>
#include <sstream>

namespace jmoney::domain::format {

using internal::parse_int_sv;
using internal::trim;

namespace {

std::atomic<bool> g_use_br_format{false};
std::atomic<bool> g_display_usd_mode{false};
std::atomic<double> g_ptax_rate{5.00};

bool is_valid_ymd(int y, int m, int d) {
    if (y < 1900 || y > 2100) return false;
    if (m < 1 || m > 12) return false;
    int days_in_month[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    bool leap = (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
    if (leap) days_in_month[1] = 29;
    return d >= 1 && d <= days_in_month[m - 1];
}

} // namespace

void set_br_number_format(bool use_br) noexcept {
    g_use_br_format.store(use_br, std::memory_order_relaxed);
}

bool is_br_number_format() noexcept {
    return g_use_br_format.load(std::memory_order_relaxed);
}

void set_display_usd_mode(bool use_usd, double ptax_rate_val) noexcept {
    g_display_usd_mode.store(use_usd, std::memory_order_relaxed);
    if (ptax_rate_val > 0.01) {
        g_ptax_rate.store(ptax_rate_val, std::memory_order_relaxed);
    }
}

bool is_display_usd_mode() noexcept {
    return g_display_usd_mode.load(std::memory_order_relaxed);
}

double ptax_rate() noexcept {
    return g_ptax_rate.load(std::memory_order_relaxed);
}

std::string current_iso_date() {
    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm_val{};
#ifdef _WIN32
    localtime_s(&tm_val, &t);
#else
    localtime_r(&t, &tm_val);
#endif
    std::ostringstream oss;
    oss << std::setfill('0') << std::setw(4) << (tm_val.tm_year + 1900) << "-"
        << std::setw(2) << (tm_val.tm_mon + 1) << "-"
        << std::setw(2) << tm_val.tm_mday;
    return oss.str();
}

std::string current_time_str() {
    auto now = std::chrono::system_clock::now();
    std::time_t t = std::chrono::system_clock::to_time_t(now);
    std::tm tm_val{};
#ifdef _WIN32
    localtime_s(&tm_val, &t);
#else
    localtime_r(&t, &tm_val);
#endif
    std::ostringstream oss;
    oss << std::setfill('0') << std::setw(2) << tm_val.tm_hour << ":"
        << std::setw(2) << tm_val.tm_min << ":"
        << std::setw(2) << tm_val.tm_sec;
    return oss.str();
}

std::optional<std::string> normalize_date(std::string_view raw) {
    std::string s = trim(raw);
    if (s.empty()) return std::string{};
    std::string_view sv(s);

    auto format_ymd = [](int y, int m, int d) -> std::string {
        char buf[11];
        std::snprintf(buf, sizeof(buf), "%04d-%02d-%02d", y, m, d);
        return std::string(buf, 10);
    };

    int y = 0, m = 0, d = 0;
    if (sv.size() == 10 && sv[4] == '-' && sv[7] == '-') {
        if (!parse_int_sv(sv.substr(0, 4), y) ||
            !parse_int_sv(sv.substr(5, 2), m) ||
            !parse_int_sv(sv.substr(8, 2), d) ||
            !is_valid_ymd(y, m, d)) {
            return std::nullopt;
        }
        return format_ymd(y, m, d);
    }

    if (sv.size() == 10 && (sv[2] == '/' || sv[2] == '-') && (sv[5] == '/' || sv[5] == '-')) {
        if (!parse_int_sv(sv.substr(0, 2), d) ||
            !parse_int_sv(sv.substr(3, 2), m) ||
            !parse_int_sv(sv.substr(6, 4), y) ||
            !is_valid_ymd(y, m, d)) {
            return std::nullopt;
        }
        return format_ymd(y, m, d);
    }

    if (sv.size() == 8 && std::all_of(sv.begin(), sv.end(), [](unsigned char c) { return std::isdigit(c); })) {
        if (!parse_int_sv(sv.substr(0, 2), d) ||
            !parse_int_sv(sv.substr(2, 2), m) ||
            !parse_int_sv(sv.substr(4, 4), y) ||
            !is_valid_ymd(y, m, d)) {
            return std::nullopt;
        }
        return format_ymd(y, m, d);
    }

    return std::nullopt;
}

std::string format_date_br(std::string_view iso_date) {
    if (iso_date.size() == 10 && iso_date[4] == '-' && iso_date[7] == '-') {
        std::string out;
        out.reserve(10);
        out.append(iso_date.substr(8, 2));
        out.push_back('/');
        out.append(iso_date.substr(5, 2));
        out.push_back('/');
        out.append(iso_date.substr(0, 4));
        return out;
    }
    return std::string(iso_date);
}

std::string format_date_retro(std::string_view iso_date) {
    if (iso_date.size() == 10 && iso_date[4] == '-' && iso_date[7] == '-') {
        std::string out;
        out.reserve(8);
        out.append(iso_date.substr(8, 2));
        out.push_back('/');
        out.append(iso_date.substr(5, 2));
        out.push_back('/');
        out.append(iso_date.substr(2, 2));
        return out;
    }
    return std::string(iso_date);
}

std::string format_currency(int64_t cents, bool include_symbol) {
    const bool use_usd = g_display_usd_mode.load(std::memory_order_relaxed);
    const double rate = g_ptax_rate.load(std::memory_order_relaxed);
    const bool use_br = g_use_br_format.load(std::memory_order_relaxed);

    int64_t effective_cents = cents;
    if (use_usd && rate > 0.01) {
        effective_cents = static_cast<int64_t>(std::llround(static_cast<double>(cents) / rate));
    }

    const bool neg = effective_cents < 0;
    uint64_t abs_cents = static_cast<uint64_t>(neg ? -effective_cents : effective_cents);
    const char thousand_sep = use_br ? '.' : ',';
    const char dec_sep = use_br ? ',' : '.';

    char buf[40];
    char* p = buf + sizeof(buf);
    *--p = static_cast<char>('0' + (abs_cents % 10));
    abs_cents /= 10;
    *--p = static_cast<char>('0' + (abs_cents % 10));
    abs_cents /= 10;
    *--p = dec_sep;

    int digits = 0;
    do {
        if (digits > 0 && digits % 3 == 0) {
            *--p = thousand_sep;
        }
        *--p = static_cast<char>('0' + (abs_cents % 10));
        abs_cents /= 10;
        ++digits;
    } while (abs_cents > 0);

    if (neg) {
        *--p = '-';
    }

    const size_t num_len = static_cast<size_t>((buf + sizeof(buf)) - p);
    std::string out;
    out.reserve(num_len + (include_symbol ? 4 : 0));
    if (include_symbol) {
        out.append(use_usd ? "US$ " : "R$ ");
    }
    out.append(p, num_len);
    return out;
}

std::string format_signed_currency(int64_t cents, bool include_symbol) {
    return format_currency(cents, include_symbol);
}

std::optional<int64_t> parse_amount_input(std::string_view raw) {
    std::string s = trim(raw);
    if (s.empty()) return std::nullopt;

    bool has_separator = false;
    char last_sep = '\0';
    size_t last_sep_pos = std::string::npos;

    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '.' || s[i] == ',') {
            has_separator = true;
            last_sep = s[i];
            last_sep_pos = i;
        }
    }

    if (!has_separator) {
        for (char c : s) {
            if (!std::isdigit(static_cast<unsigned char>(c))) return std::nullopt;
        }
        try {
            int64_t val = std::stoll(s);
            if (val <= 0) return std::nullopt;
            return val * 100;
        } catch (...) {
            return std::nullopt;
        }
    }

    std::string int_part_raw = s.substr(0, last_sep_pos);
    std::string frac_part_raw = s.substr(last_sep_pos + 1);

    if (frac_part_raw.size() == 3 && std::count(s.begin(), s.end(), last_sep) == 1) {
        std::string digits;
        for (char c : s) {
            if (std::isdigit(static_cast<unsigned char>(c))) digits.push_back(c);
            else if (c != '.' && c != ',') return std::nullopt;
        }
        try {
            int64_t val = std::stoll(digits);
            return val > 0 ? std::optional<int64_t>(val * 100) : std::nullopt;
        } catch (...) {
            return std::nullopt;
        }
    }

    std::string clean_int;
    for (char c : int_part_raw) {
        if (std::isdigit(static_cast<unsigned char>(c))) {
            clean_int.push_back(c);
        } else if (c != '.' && c != ',') {
            return std::nullopt;
        }
    }
    if (clean_int.empty()) clean_int = "0";

    for (char c : frac_part_raw) {
        if (!std::isdigit(static_cast<unsigned char>(c))) return std::nullopt;
    }
    if (frac_part_raw.empty()) frac_part_raw = "00";
    else if (frac_part_raw.size() == 1) frac_part_raw.push_back('0');
    else if (frac_part_raw.size() > 2) frac_part_raw = frac_part_raw.substr(0, 2);

    try {
        int64_t whole = std::stoll(clean_int);
        int64_t frac = std::stoll(frac_part_raw);
        int64_t total = whole * 100 + frac;
        return total > 0 ? std::optional<int64_t>(total) : std::nullopt;
    } catch (...) {
        return std::nullopt;
    }
}

} // namespace jmoney::domain::format
