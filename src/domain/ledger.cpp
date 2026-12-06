#include "domain/ledger.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <fstream>
#ifndef __EMSCRIPTEN__
#include <future>
#endif
#include <iomanip>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#endif

namespace jmoney::domain {

namespace {

std::atomic<bool> g_use_br_format{false};
std::atomic<bool> g_display_usd_mode{false};
std::atomic<double> g_ptax_rate{5.00};

std::string trim(std::string_view sv) {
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

std::string to_upper(std::string_view sv) {
    std::string out(sv);
    for (char& c : out) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return out;
}

std::string sanitize_pipe(std::string_view sv) {
    std::string out(sv);
    for (char& c : out) {
        if (c == '|' || c == '\n' || c == '\r') {
            c = ' ';
        }
    }
    return out;
}

std::vector<std::string_view> split_pipe_view(std::string_view line) {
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
bool parse_int_sv(std::string_view sv, Int& out) noexcept {
    if (sv.empty()) return false;
    auto [ptr, ec] = std::from_chars(sv.data(), sv.data() + sv.size(), out);
    return ec == std::errc{} && ptr == sv.data() + sv.size();
}

bool is_valid_ymd(int y, int m, int d) {
    if (y < 1900 || y > 2100) return false;
    if (m < 1 || m > 12) return false;
    int days_in_month[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    bool leap = (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
    if (leap) days_in_month[1] = 29;
    return d >= 1 && d <= days_in_month[m - 1];
}

// IEEE 802.3 CRC32 for binary integrity verification
uint32_t update_crc32(uint32_t crc, const void* data, size_t length) {
    const auto* bytes = static_cast<const uint8_t*>(data);
    uint32_t c = ~crc;
    for (size_t i = 0; i < length; ++i) {
        c ^= bytes[i];
        for (int k = 0; k < 8; ++k) {
            c = (c >> 1) ^ (0xEDB88320u & (-(static_cast<int32_t>(c & 1))));
        }
    }
    return ~c;
}

template <typename T>
void write_pod(std::ostream& os, const T& val, uint32_t& crc) {
    os.write(reinterpret_cast<const char*>(&val), sizeof(T));
    crc = update_crc32(crc, &val, sizeof(T));
}

void write_bin_str(std::ostream& os, const std::string& s, uint32_t& crc) {
    uint32_t len = static_cast<uint32_t>(s.size());
    write_pod(os, len, crc);
    if (len > 0) {
        os.write(s.data(), len);
        crc = update_crc32(crc, s.data(), len);
    }
}

template <typename T>
bool read_pod(std::istream& is, T& val, uint32_t& crc) {
    if (!is.read(reinterpret_cast<char*>(&val), sizeof(T))) return false;
    crc = update_crc32(crc, &val, sizeof(T));
    return true;
}

bool read_bin_str(std::istream& is, std::string& s, uint32_t& crc) {
    uint32_t len = 0;
    if (!read_pod(is, len, crc)) return false;
    if (len > 65536) return false;
    s.resize(len);
    if (len > 0) {
        if (!is.read(s.data(), len)) return false;
        crc = update_crc32(crc, s.data(), len);
    }
    return true;
}

// Tokenizer that respects double quotes for Quick-Entry (`DEB 1042 1200.00 "Office Rent"`)
std::vector<std::string> tokenize_command(std::string_view input) {
    std::vector<std::string> tokens;
    std::string current;
    bool in_quotes = false;

    for (size_t i = 0; i < input.size(); ++i) {
        char c = input[i];
        if (c == '"') {
            in_quotes = !in_quotes;
            continue;
        }
        if (!in_quotes && std::isspace(static_cast<unsigned char>(c))) {
            if (!current.empty()) {
                tokens.push_back(std::move(current));
                current.clear();
            }
        } else {
            current.push_back(c);
        }
    }
    if (!current.empty()) {
        tokens.push_back(std::move(current));
    }
    return tokens;
}

std::string http_get_bacen_sgs(int serie_id) {
#ifdef _WIN32
    std::string response;
    HINTERNET hSession = WinHttpOpen(
        L"JMoney-UltraLedger-CoreBanking/2.10.04",
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS,
        0
    );
    if (!hSession) return {};

    WinHttpSetTimeouts(hSession, 2500, 2500, 2500, 2500);

    HINTERNET hConnect = WinHttpConnect(hSession, L"api.bcb.gov.br", INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (hConnect) {
        std::wstring path = L"/dados/serie/bcdata.sgs." + std::to_wstring(serie_id) + L"/dados/ultimos/1?formato=json";
        HINTERNET hRequest = WinHttpOpenRequest(
            hConnect, L"GET", path.c_str(),
            nullptr, WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES,
            WINHTTP_FLAG_SECURE
        );
        if (hRequest) {
            LPCWSTR headers = L"Accept: application/json\r\n";
            if (WinHttpSendRequest(hRequest, headers, static_cast<DWORD>(-1), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
                WinHttpReceiveResponse(hRequest, nullptr)) {
                DWORD dwSize = 0;
                do {
                    if (!WinHttpQueryDataAvailable(hRequest, &dwSize) || dwSize == 0) break;
                    std::string chunk(dwSize, '\0');
                    DWORD dwDownloaded = 0;
                    if (WinHttpReadData(hRequest, chunk.data(), dwSize, &dwDownloaded) && dwDownloaded > 0) {
                        response.append(chunk.data(), dwDownloaded);
                    }
                } while (dwSize > 0 && response.size() < 65536);
            }
            WinHttpCloseHandle(hRequest);
        }
        WinHttpCloseHandle(hConnect);
    }
    WinHttpCloseHandle(hSession);
    return response;
#elif defined(__EMSCRIPTEN__)
    (void)serie_id;
    return {};
#else
    std::string cmd = "curl -sS --max-time 3 -H \"Accept: application/json\" "
                      "\"https://api.bcb.gov.br/dados/serie/bcdata.sgs." +
                      std::to_string(serie_id) + "/dados/ultimos/1?formato=json\" 2>/dev/null";
    std::string response;
    FILE* pipe = popen(cmd.c_str(), "r");
    if (!pipe) return {};
    char buf[512];
    while (std::fgets(buf, sizeof(buf), pipe) != nullptr) {
        response.append(buf);
        if (response.size() > 65536) break;
    }
    pclose(pipe);
    return response;
#endif
}

bool parse_sgs_json_entry(std::string_view json, std::string& out_date, double& out_val) {
    auto extract_json_str = [&](std::string_view key) -> std::string {
        std::string pattern = "\"" + std::string(key) + "\"";
        size_t pos = json.find(pattern);
        if (pos == std::string_view::npos) return {};
        size_t colon = json.find(':', pos + pattern.size());
        if (colon == std::string_view::npos) return {};
        size_t q1 = json.find('"', colon + 1);
        if (q1 == std::string_view::npos) return {};
        size_t q2 = json.find('"', q1 + 1);
        if (q2 == std::string_view::npos) return {};
        return std::string(json.substr(q1 + 1, q2 - q1 - 1));
    };

    std::string dt = extract_json_str("data");
    std::string val_str = extract_json_str("valor");
    if (dt.empty() || val_str.empty()) return false;

    for (char& c : val_str) {
        if (c == ',') c = '.';
    }
    try {
        out_val = std::stod(val_str);
        out_date = std::move(dt);
        return true;
    } catch (...) {
        return false;
    }
}

} // namespace

LedgerEngine::LedgerEngine(std::filesystem::path data_path)
    : data_path_(std::move(data_path)) {}

void LedgerEngine::rebuild_indexes() {
    account_index_.clear();
    account_index_.reserve(accounts_.size());
    for (size_t i = 0; i < accounts_.size(); ++i) {
        account_index_[to_upper(accounts_[i].account_number)] = i;
    }

    entry_index_.clear();
    entry_index_.reserve(entries_.size());
    for (size_t i = 0; i < entries_.size(); ++i) {
        entry_index_[entries_[i].id] = i;
    }
}

void LedgerEngine::set_br_number_format(bool use_br) noexcept {
    g_use_br_format.store(use_br, std::memory_order_relaxed);
}

bool LedgerEngine::is_br_number_format() noexcept {
    return g_use_br_format.load(std::memory_order_relaxed);
}

void LedgerEngine::set_display_usd_mode(bool use_usd, double ptax_rate) noexcept {
    g_display_usd_mode.store(use_usd, std::memory_order_relaxed);
    if (ptax_rate > 0.01) {
        g_ptax_rate.store(ptax_rate, std::memory_order_relaxed);
    }
}

bool LedgerEngine::is_display_usd_mode() noexcept {
    return g_display_usd_mode.load(std::memory_order_relaxed);
}

double LedgerEngine::ptax_rate() noexcept {
    return g_ptax_rate.load(std::memory_order_relaxed);
}

bool LedgerEngine::fetch_bacen_indicators_detached(BacenIndicators& ind, std::string& out_status_message) {
#ifdef __EMSCRIPTEN__
    out_status_message = "USE THE [BACEN SYNC] BUTTON IN THE BOTTOM BAR FOR ASYNC BROWSER SYNC.";
    return ind.live_synced;
#else
    // Fetch all 4 BACEN SGS series concurrently (latency = max instead of sum)
    auto f_usd   = std::async(std::launch::async, [] { return http_get_bacen_sgs(1); });
    auto f_eur   = std::async(std::launch::async, [] { return http_get_bacen_sgs(21619); });
    auto f_selic = std::async(std::launch::async, [] { return http_get_bacen_sgs(432); });
    auto f_ipca  = std::async(std::launch::async, [] { return http_get_bacen_sgs(433); });

    int ok_count = 0;

    // 1. SGS Series 1: USD PTAX Sell
    {
        std::string dt;
        double val = 0.0;
        if (parse_sgs_json_entry(f_usd.get(), dt, val) && val > 0.1) {
            ind.usd_ptax = val;
            ind.usd_date = std::move(dt);
            ok_count++;
        }
    }

    // 2. SGS Series 21619: EUR PTAX Sell
    {
        std::string dt;
        double val = 0.0;
        if (parse_sgs_json_entry(f_eur.get(), dt, val) && val > 0.1) {
            ind.eur_ptax = val;
            ind.eur_date = std::move(dt);
            ok_count++;
        }
    }

    // 3. SGS Series 432: SELIC Target Rate (% p.a.)
    {
        std::string dt;
        double val = 0.0;
        if (parse_sgs_json_entry(f_selic.get(), dt, val) && val > 0.0) {
            ind.selic_meta_aa = val;
            ind.selic_date = std::move(dt);
            ok_count++;
        }
    }

    // 4. SGS Series 433: Monthly IPCA (%)
    {
        std::string dt;
        double val = 0.0;
        if (parse_sgs_json_entry(f_ipca.get(), dt, val)) {
            ind.ipca_mensal = val;
            ind.ipca_date = std::move(dt);
            ok_count++;
        }
    }

    if (ok_count > 0) {
        ind.live_synced = true;
        ind.last_sync_time = current_iso_date() + " " + current_time_str();
        std::ostringstream oss;
        oss << std::fixed << std::setprecision(4)
            << "BACEN REST API (SGS/PTAX) LIVE SYNCED! "
            << "USD PTAX: R$ " << ind.usd_ptax
            << " | EUR PTAX: R$ " << ind.eur_ptax
            << std::setprecision(2)
            << " | SELIC: " << ind.selic_meta_aa << "% p.a."
            << " | IPCA: " << ind.ipca_mensal << "%";
        out_status_message = oss.str();
        return true;
    }

    out_status_message = "FAILED TO CONNECT TO API.BCB.GOV.BR (USING LOCAL CACHED RATES).";
    return false;
#endif
}

bool LedgerEngine::fetch_bacen_live_indicators(std::string& out_status_message) {
    BacenIndicators copy = bacen_indicators_;
    if (fetch_bacen_indicators_detached(copy, out_status_message)) {
        apply_bacen_indicators(copy);
        return true;
    }
    return false;
}

void LedgerEngine::apply_bacen_indicators(const BacenIndicators& indicators) noexcept {
    bacen_indicators_ = indicators;
    if (bacen_indicators_.usd_ptax > 0.1) {
        g_ptax_rate.store(bacen_indicators_.usd_ptax, std::memory_order_relaxed);
    }
    if (bacen_indicators_.last_sync_time.empty()) {
        bacen_indicators_.last_sync_time = current_iso_date() + " " + current_time_str();
    }
    ++revision_;
}

std::filesystem::path LedgerEngine::binary_path() const {
    auto p = data_path_.parent_path();
    return p.empty() ? std::filesystem::path("main.dat") : (p / "main.dat");
}

std::string LedgerEngine::current_iso_date() {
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

std::string LedgerEngine::current_time_str() {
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

std::optional<std::string> LedgerEngine::normalize_date(std::string_view raw) {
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

std::string LedgerEngine::format_date_br(std::string_view iso_date) {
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

std::string LedgerEngine::format_date_retro(std::string_view iso_date) {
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

std::string LedgerEngine::format_currency(int64_t cents, bool include_symbol) {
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

std::string LedgerEngine::format_signed_currency(int64_t cents, bool include_symbol) {
    return format_currency(cents, include_symbol);
}

std::optional<int64_t> LedgerEngine::parse_amount_input(std::string_view raw) {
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

bool LedgerEngine::save_binary_snapshot(const std::filesystem::path& bin_path) const {
    try {
        if (bin_path.has_parent_path()) {
            std::filesystem::create_directories(bin_path.parent_path());
        }
        auto tmp_path = bin_path;
        tmp_path += ".tmp";

        {
            std::ofstream out(tmp_path, std::ios::binary | std::ios::trunc);
            if (!out.is_open()) return false;

            uint32_t crc = 0;
            const char magic[8] = {'J', 'M', 'N', 'Y', 'B', 'I', 'N', '2'};
            out.write(magic, 8);
            crc = update_crc32(crc, magic, 8);

            uint32_t acc_count = static_cast<uint32_t>(accounts_.size());
            uint32_t entry_count = static_cast<uint32_t>(entries_.size());
            write_pod(out, acc_count, crc);
            write_pod(out, entry_count, crc);
            write_pod(out, next_id_, crc);

            for (const auto& a : accounts_) {
                write_bin_str(out, a.account_number, crc);
                write_bin_str(out, a.agency, crc);
                write_bin_str(out, a.name, crc);
                write_bin_str(out, a.document, crc);
                write_bin_str(out, a.residence, crc);
                write_bin_str(out, a.account_class, crc);
                write_pod(out, a.opening_balance_cents, crc);
                write_bin_str(out, a.created_date, crc);
                uint8_t act = a.active ? 1 : 0;
                write_pod(out, act, crc);
            }

            for (const auto& e : entries_) {
                write_pod(out, e.id, crc);
                write_bin_str(out, e.date, crc);
                write_bin_str(out, e.time, crc);
                write_bin_str(out, e.account_number, crc);
                write_bin_str(out, e.counterpart_account, crc);
                write_bin_str(out, e.transaction_code, crc);
                write_bin_str(out, e.group_code, crc);
                write_bin_str(out, e.description, crc);
                write_pod(out, e.debit_cents, crc);
                write_pod(out, e.credit_cents, crc);
                write_pod(out, e.linked_entry_id, crc);
                uint8_t t = static_cast<uint8_t>(e.type);
                uint8_t st = static_cast<uint8_t>(e.status);
                write_pod(out, t, crc);
                write_pod(out, st, crc);
            }

            // Write final CRC32 footer
            out.write(reinterpret_cast<const char*>(&crc), sizeof(crc));
            out.flush();
            last_crc32_ = crc;
        }

        // Atomic replace on filesystem
        std::error_code ec;
        std::filesystem::rename(tmp_path, bin_path, ec);
        if (ec) {
            std::filesystem::copy_file(tmp_path, bin_path, std::filesystem::copy_options::overwrite_existing, ec);
            std::filesystem::remove(tmp_path, ec);
        }
        return true;
    } catch (...) {
        return false;
    }
}

bool LedgerEngine::load() {
    // 1. Try loading from the atomic binary file `main.dat` first if it exists and has a valid CRC32
    auto bin_p = binary_path();
    if (std::filesystem::exists(bin_p)) {
        std::ifstream bin_in(bin_p, std::ios::binary);
        if (bin_in.is_open()) {
            char magic[8]{};
            if (bin_in.read(magic, 8) && std::memcmp(magic, "JMNYBIN2", 8) == 0) {
                uint32_t crc = update_crc32(0, magic, 8);
                uint32_t acc_count = 0, entry_count = 0;
                int64_t nid = 1042;
                bool ok = read_pod(bin_in, acc_count, crc) &&
                          read_pod(bin_in, entry_count, crc) &&
                          read_pod(bin_in, nid, crc);

                std::vector<ClientAccount> loaded_accs;
                std::vector<LedgerEntry> loaded_entries;
                for (uint32_t i = 0; ok && i < acc_count; ++i) {
                    ClientAccount a;
                    uint8_t act = 1;
                    ok = read_bin_str(bin_in, a.account_number, crc) &&
                         read_bin_str(bin_in, a.agency, crc) &&
                         read_bin_str(bin_in, a.name, crc) &&
                         read_bin_str(bin_in, a.document, crc) &&
                         read_bin_str(bin_in, a.residence, crc) &&
                         read_bin_str(bin_in, a.account_class, crc) &&
                         read_pod(bin_in, a.opening_balance_cents, crc) &&
                         read_bin_str(bin_in, a.created_date, crc) &&
                         read_pod(bin_in, act, crc);
                    a.active = (act != 0);
                    loaded_accs.push_back(std::move(a));
                }
                for (uint32_t i = 0; ok && i < entry_count; ++i) {
                    LedgerEntry e;
                    uint8_t t = 1, st = 0;
                    ok = read_pod(bin_in, e.id, crc) &&
                         read_bin_str(bin_in, e.date, crc) &&
                         read_bin_str(bin_in, e.time, crc) &&
                         read_bin_str(bin_in, e.account_number, crc) &&
                         read_bin_str(bin_in, e.counterpart_account, crc) &&
                         read_bin_str(bin_in, e.transaction_code, crc) &&
                         read_bin_str(bin_in, e.group_code, crc) &&
                         read_bin_str(bin_in, e.description, crc) &&
                         read_pod(bin_in, e.debit_cents, crc) &&
                         read_pod(bin_in, e.credit_cents, crc) &&
                         read_pod(bin_in, e.linked_entry_id, crc) &&
                         read_pod(bin_in, t, crc) &&
                         read_pod(bin_in, st, crc);
                    e.type = static_cast<EntryType>(t);
                    e.status = static_cast<EntryStatus>(st);
                    loaded_entries.push_back(std::move(e));
                }
                uint32_t stored_crc = 0;
                if (ok && bin_in.read(reinterpret_cast<char*>(&stored_crc), sizeof(stored_crc)) && stored_crc == crc && !loaded_accs.empty()) {
                    accounts_ = std::move(loaded_accs);
                    entries_ = std::move(loaded_entries);
                    next_id_ = nid;
                    last_crc32_ = crc;
                    rebuild_indexes();
                    ++revision_;
                    return true;
                }
            }
        }
    }

    // 2. Fallback to human-readable journal file (`jmoney_ledger.dat`)
    if (!std::filesystem::exists(data_path_)) {
        seed_demo_data();
        return save();
    }

    std::ifstream in(data_path_);
    if (!in.is_open()) {
        return false;
    }

    accounts_.clear();
    entries_.clear();
    int64_t max_id = 1041;

    std::string line;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;

        auto parts = split_pipe_view(line);
        if (parts.empty()) continue;

        if (parts[0] == "ACC" && parts.size() >= 8) {
            ClientAccount acc;
            acc.account_number = std::string(parts[1]);
            acc.agency = std::string(parts[2]);
            acc.name = std::string(parts[3]);
            acc.document = std::string(parts[4]);
            acc.residence = std::string(parts[5]);
            parse_int_sv(parts[6], acc.opening_balance_cents);
            acc.created_date = std::string(parts[7]);
            acc.active = (parts.size() >= 9) ? (parts[8] == "1") : true;
            acc.account_class = (parts.size() >= 10 && !parts[9].empty()) ? std::string(parts[9]) : "ANALYTICAL";
            accounts_.push_back(std::move(acc));
        } else if (parts[0] == "TXN" && parts.size() >= 13) {
            LedgerEntry e;
            int type_int = 1;
            parse_int_sv(parts[1], e.id);
            e.date = std::string(parts[2]);
            e.time = std::string(parts[3]);
            e.account_number = std::string(parts[4]);
            e.counterpart_account = std::string(parts[5]);
            e.transaction_code = std::string(parts[6]);
            e.group_code = std::string(parts[7]);
            e.description = std::string(parts[8]);
            parse_int_sv(parts[9], e.debit_cents);
            parse_int_sv(parts[10], e.credit_cents);
            parse_int_sv(parts[11], e.linked_entry_id);
            parse_int_sv(parts[12], type_int);
            e.type = static_cast<EntryType>(type_int);
            e.status = (parts.size() >= 14 && parts[13] == "1") ? EntryStatus::Posted : EntryStatus::Unposted;
            if (e.id > max_id) max_id = e.id;
            entries_.push_back(std::move(e));
        }
    }

    rebuild_indexes();

    // Ensure our Synthetic Treasury/Clearing Account exists for Double-Entry Batch Balancing
    if (!find_account("0001-X")) {
        accounts_.push_back(ClientAccount{
            "0001-X", "0001", "CENTRAL VAULT / SYNTHETIC CLEARING ACCOUNT",
            "00.000.000/0001-91", "SYNTHETIC ACCOUNT (TREASURY)", "SYNTHETIC", 0, "2026-01-01", true
        });
        rebuild_indexes();
    }

    next_id_ = max_id + 1;
    if (accounts_.size() <= 1) {
        seed_demo_data();
    }
    rebuild_indexes();
    ++revision_;
    save();
    return true;
}

bool LedgerEngine::save() const {
    try {
        if (data_path_.has_parent_path()) {
            std::filesystem::create_directories(data_path_.parent_path());
        }
        auto tmp_txt = data_path_;
        tmp_txt += ".tmp";

        {
            std::ofstream out(tmp_txt, std::ios::trunc);
            if (!out.is_open()) return false;

            out << "# JMONEY ULTRA-LEDGER / SISBACEN DATA FILE v2.10.04\n";
            out << "# FORMAT: ACC|account|agency|name|document|residence|opening_cents|created_date|active|class\n";
            for (const auto& a : accounts_) {
                out << "ACC|"
                    << sanitize_pipe(a.account_number) << "|"
                    << sanitize_pipe(a.agency) << "|"
                    << sanitize_pipe(a.name) << "|"
                    << sanitize_pipe(a.document) << "|"
                    << sanitize_pipe(a.residence) << "|"
                    << a.opening_balance_cents << "|"
                    << sanitize_pipe(a.created_date) << "|"
                    << (a.active ? "1" : "0") << "|"
                    << sanitize_pipe(a.account_class) << "\n";
            }

            out << "# FORMAT: TXN|id|date|time|account|counterpart|tx_code|group|description|debit_cents|credit_cents|linked_id|type|status\n";
            for (const auto& e : entries_) {
                out << "TXN|"
                    << e.id << "|"
                    << sanitize_pipe(e.date) << "|"
                    << sanitize_pipe(e.time) << "|"
                    << sanitize_pipe(e.account_number) << "|"
                    << sanitize_pipe(e.counterpart_account) << "|"
                    << sanitize_pipe(e.transaction_code) << "|"
                    << sanitize_pipe(e.group_code) << "|"
                    << sanitize_pipe(e.description) << "|"
                    << e.debit_cents << "|"
                    << e.credit_cents << "|"
                    << e.linked_entry_id << "|"
                    << static_cast<int>(e.type) << "|"
                    << (e.status == EntryStatus::Posted ? "1" : "0") << "\n";
            }
            out.flush();
        }

        std::error_code ec;
        std::filesystem::rename(tmp_txt, data_path_, ec);
        if (ec) {
            std::filesystem::copy_file(tmp_txt, data_path_, std::filesystem::copy_options::overwrite_existing, ec);
            std::filesystem::remove(tmp_txt, ec);
        }

        // Also persist atomic binary snapshot `main.dat` with CRC32
        save_binary_snapshot(binary_path());
        return true;
    } catch (...) {
        return false;
    }
}

bool LedgerEngine::export_csv(const StatementFilter& filter, const std::filesystem::path& csv_path, std::string& out_error) const {
    try {
        if (csv_path.has_parent_path()) {
            std::filesystem::create_directories(csv_path.parent_path());
        }
        std::ofstream out(csv_path, std::ios::trunc);
        if (!out.is_open()) {
            out_error = "UNABLE TO CREATE CSV FILE: " + csv_path.string();
            return false;
        }

        auto [rows, sum] = query_statement(filter);
        out << "ID,DATE,TIME,ACCOUNT,COUNTERPART,TRANSACTION,COST_GROUP,DESCRIPTION,DEBIT,CREDIT,RUNNING_BALANCE,STATUS\n";
        for (const auto& r : rows) {
            const auto& e = r.entry;
            out << e.id << ","
                << e.date << ","
                << e.time << ","
                << "\"" << e.account_number << "\","
                << "\"" << e.counterpart_account << "\","
                << "\"" << e.transaction_code << "\","
                << "\"" << e.group_code << "\","
                << "\"" << e.description << "\","
                << (static_cast<double>(e.debit_cents) / 100.0) << ","
                << (static_cast<double>(e.credit_cents) / 100.0) << ","
                << (static_cast<double>(r.running_balance_cents) / 100.0) << ","
                << (e.status == EntryStatus::Posted ? "POSTED" : "UNPOSTED") << "\n";
        }
        return true;
    } catch (const std::exception& ex) {
        out_error = ex.what();
        return false;
    }
}

void LedgerEngine::seed_demo_data() {
    accounts_.clear();
    entries_.clear();
    next_id_ = 1042;

    accounts_.push_back(ClientAccount{
        "1042-0", "0001", "Z-CORP TECHNOLOGY & SYSTEMS INC.", "12.345.678/0001-90",
        "RESIDENT (BR)", "ANALYTICAL", 500000, "2026-01-02", true
    });
    accounts_.push_back(ClientAccount{
        "2400-8", "0001", "GLOBAL NET HOLDINGS LTD (RDE/ROF)", "ROF-998241-EX",
        "NON-RESIDENT FOREIGN (PCAM240)", "ANALYTICAL", 1200000, "2026-01-05", true
    });
    accounts_.push_back(ClientAccount{
        "3010-5", "0001", "ACME SUPPLIES & LOGISTICS LLC", "45.987.123/0001-11",
        "RESIDENT (BR)", "ANALYTICAL", 250000, "2026-01-10", true
    });
    accounts_.push_back(ClientAccount{
        "4055-2", "0001", "CARLOS EDUARDO MEIRELLES (INDIV.)", "381.902.448-00",
        "RESIDENT (BR)", "ANALYTICAL", 85000, "2026-01-12", true
    });
    accounts_.push_back(ClientAccount{
        "0001-X", "0001", "CENTRAL VAULT / SYNTHETIC CLEARING ACCOUNT", "00.000.000/0001-91",
        "SYNTHETIC ACCOUNT (TREASURY)", "SYNTHETIC", 0, "2026-01-01", true
    });

    auto add_seed = [&](std::string date, std::string time, std::string acc, std::string counter,
                        std::string code, std::string grp, std::string desc,
                        int64_t deb, int64_t cred, int64_t linked, EntryType type, EntryStatus st) {
        entries_.push_back(LedgerEntry{
            next_id_++, std::move(date), std::move(time), std::move(acc), std::move(counter),
            std::move(code), std::move(grp), std::move(desc), deb, cred, linked, type, st
        });
    };

    add_seed("2026-01-15", "09:15:22", "1042-0", "", "DEB200", "01", "OFFICE RENT - JAN (HQ LEASE)", 120000, 0, 0, EntryType::Debit, EntryStatus::Posted);
    add_seed("2026-01-18", "10:40:11", "3010-5", "", "DEP100", "01", "ACME SUPPLIES INC. - CASH DEPOSIT", 0, 45025, 0, EntryType::Credit, EntryStatus::Posted);
    add_seed("2026-01-22", "14:05:49", "1042-0", "", "DEP100", "01", "CLIENT PAYMENT: Z-CORP (INVOICE SETTLEMENT)", 0, 350000, 0, EntryType::Credit, EntryStatus::Posted);
    add_seed("2026-01-25", "11:20:05", "1042-0", "", "DEB200", "01", "UTILITIES - ELECTRIC POWER BILL", 21015, 0, 0, EntryType::Debit, EntryStatus::Posted);
    add_seed("2026-02-01", "16:12:30", "1042-0", "", "DEP100", "01", "CONSULTING FEES - SERVICE RECEIPT", 0, 120000, 0, EntryType::Credit, EntryStatus::Posted);
    add_seed("2026-02-03", "09:50:00", "1042-0", "", "SAQ210", "01", "PETTY CASH REPLENISHMENT", 7500, 0, 0, EntryType::Debit, EntryStatus::Posted);
    add_seed("2026-02-05", "13:33:18", "1042-0", "", "DEB200", "01", "SOFTWARE SUBSCRIPTION - MAINFRAME LICENSE", 15000, 0, 0, EntryType::Debit, EntryStatus::Posted);
    add_seed("2026-02-10", "15:10:42", "2400-8", "", "PCAM240", "46", "TIR TYPE 2 (REMITTANCE) - NON-RESIDENT CREDIT", 0, 850000, 0, EntryType::Credit, EntryStatus::Posted);
    add_seed("2026-02-12", "15:45:09", "2400-8", "", "PCAM240", "46", "TIR TYPE 1 (INFLOW) - RDE/ROF INVESTMENT CONV.", 850000, 0, 1049, EntryType::Debit, EntryStatus::Posted);
    add_seed("2026-02-14", "10:05:19", "3010-5", "", "DEP100", "01", "REFUND: OVERPAYMENT BILLING ADJUSTMENT", 0, 12550, 0, EntryType::Credit, EntryStatus::Posted);
    add_seed("2026-02-15", "11:18:00", "1042-0", "4055-2", "TRF300", "01", "PAYROLL BATCH #04 - EXECUTIVE SALARY TRANSFER", 540000, 0, 1053, EntryType::Transfer, EntryStatus::Posted);
    add_seed("2026-02-15", "11:18:00", "4055-2", "1042-0", "TRF300", "01", "PAYROLL BATCH #04 - SALARY CREDIT RECEIVED", 0, 540000, 1052, EntryType::Transfer, EntryStatus::Posted);
    add_seed("2026-02-16", "16:00:00", "1042-0", "", "PESP580", "11", "TAX WITHHOLDING / ACCOUNT REGISTRATION FEE", 110000, 0, 0, EntryType::Fee, EntryStatus::Unposted);
    add_seed("2026-02-20", "17:22:10", "4055-2", "", "DEP100", "01", "DIVIDEND PAYOUT - SHAREHOLDER CREDIT", 0, 80000, 0, EntryType::Credit, EntryStatus::Unposted);
    add_seed("2026-02-22", "12:04:55", "3010-5", "", "DEB200", "01", "COURIER SERVICES - DOCUMENT DISPATCH", 2500, 0, 0, EntryType::Debit, EntryStatus::Unposted);
    rebuild_indexes();
    ++revision_;
}

const ClientAccount* LedgerEngine::find_account_ptr(std::string_view account_number) const {
    std::string target = to_upper(trim(account_number));
    if (auto it = account_index_.find(target); it != account_index_.end() && it->second < accounts_.size()) {
        return &accounts_[it->second];
    }
    for (const auto& a : accounts_) {
        if (to_upper(a.account_number) == target) {
            return &a;
        }
    }
    return nullptr;
}

std::optional<ClientAccount> LedgerEngine::find_account(std::string_view account_number) const {
    if (const ClientAccount* ptr = find_account_ptr(account_number)) {
        return *ptr;
    }
    return std::nullopt;
}

std::optional<ClientAccount> LedgerEngine::find_account_fuzzy(std::string_view prefix_or_number) const {
    if (auto exact = find_account(prefix_or_number)) {
        return exact;
    }
    std::string target = to_upper(trim(prefix_or_number));
    if (target.empty()) return std::nullopt;
    for (const auto& a : accounts_) {
        std::string acc_up = to_upper(a.account_number);
        if (acc_up.starts_with(target) || to_upper(a.name).find(target) != std::string::npos) {
            return a;
        }
    }
    return std::nullopt;
}

bool LedgerEngine::upsert_account(const ClientAccount& account, std::string& out_error) {
    std::string acc_num = to_upper(trim(account.account_number));
    if (acc_num.empty()) {
        out_error = "ACCOUNT NUMBER IS REQUIRED.";
        return false;
    }
    std::string name = to_upper(trim(account.name));
    if (name.empty()) {
        out_error = "ACCOUNT HOLDER / LEGAL ENTITY NAME IS REQUIRED.";
        return false;
    }

    for (auto& existing : accounts_) {
        if (to_upper(existing.account_number) == acc_num) {
            existing.agency = account.agency.empty() ? "0001" : to_upper(trim(account.agency));
            existing.name = name;
            existing.document = to_upper(trim(account.document));
            existing.residence = account.residence.empty() ? "RESIDENT (BR)" : to_upper(trim(account.residence));
            if (!account.account_class.empty()) existing.account_class = to_upper(trim(account.account_class));
            existing.opening_balance_cents = account.opening_balance_cents;
            existing.active = account.active;
            ++revision_;
            save();
            return true;
        }
    }

    ClientAccount created = account;
    created.account_number = acc_num;
    created.agency = account.agency.empty() ? "0001" : to_upper(trim(account.agency));
    created.name = name;
    created.document = to_upper(trim(account.document));
    created.residence = account.residence.empty() ? "RESIDENT (BR)" : to_upper(trim(account.residence));
    created.account_class = account.account_class.empty() ? "ANALYTICAL" : to_upper(trim(account.account_class));
    if (created.created_date.empty()) {
        created.created_date = current_iso_date();
    }
    accounts_.push_back(std::move(created));
    rebuild_indexes();
    ++revision_;
    save();
    return true;
}

bool LedgerEngine::record_deposit(
    std::string_view account_number,
    std::string_view date,
    int64_t amount_cents,
    std::string_view description,
    std::string_view tx_code,
    std::string_view group_code,
    int64_t linked_id,
    std::string& out_error,
    int64_t* out_id
) {
    auto acc = find_account_fuzzy(account_number);
    if (!acc) {
        out_error = "CHECKING ACCOUNT '" + std::string(account_number) + "' NOT FOUND IN REGISTRY.";
        return false;
    }
    if (amount_cents <= 0) {
        out_error = "DEPOSIT/CREDIT AMOUNT MUST BE GREATER THAN ZERO.";
        return false;
    }
    auto norm_date = normalize_date(date);
    if (!norm_date || norm_date->empty()) {
        out_error = "INVALID DATE. USE DD/MM/YYYY OR YYYY-MM-DD.";
        return false;
    }

    LedgerEntry entry;
    entry.id = next_id_++;
    entry.date = *norm_date;
    entry.time = current_time_str();
    entry.account_number = acc->account_number;
    entry.transaction_code = tx_code.empty() ? "DEP100" : to_upper(trim(tx_code));
    entry.group_code = group_code.empty() ? "01" : to_upper(trim(group_code));
    entry.description = description.empty() ? "CHECKING ACCOUNT DEPOSIT" : to_upper(trim(description));
    entry.debit_cents = 0;
    entry.credit_cents = amount_cents;
    entry.linked_entry_id = linked_id;
    entry.type = EntryType::Credit;
    entry.status = EntryStatus::Unposted;

    if (out_id) *out_id = entry.id;
    entry_index_[entry.id] = entries_.size();
    entries_.push_back(std::move(entry));
    ++revision_;
    save();
    return true;
}

bool LedgerEngine::record_withdrawal(
    std::string_view account_number,
    std::string_view date,
    int64_t amount_cents,
    std::string_view description,
    std::string_view tx_code,
    std::string_view group_code,
    int64_t linked_id,
    std::string& out_error,
    int64_t* out_id
) {
    auto acc = find_account_fuzzy(account_number);
    if (!acc) {
        out_error = "CHECKING ACCOUNT '" + std::string(account_number) + "' NOT FOUND IN REGISTRY.";
        return false;
    }
    if (amount_cents <= 0) {
        out_error = "WITHDRAWAL/DEBIT AMOUNT MUST BE GREATER THAN ZERO.";
        return false;
    }
    auto norm_date = normalize_date(date);
    if (!norm_date || norm_date->empty()) {
        out_error = "INVALID DATE. USE DD/MM/YYYY OR YYYY-MM-DD.";
        return false;
    }

    std::string grp = group_code.empty() ? "01" : to_upper(trim(group_code));
    if (grp == "46") {
        if (linked_id <= 0) {
            out_error = "BACEN PCAM240 (GROUP 46): LINKAGE TO TYPE 2 (REMITTANCE/CREDIT) ENTRY ID# IS REQUIRED.";
            return false;
        }
        const LedgerEntry* linked_ptr = nullptr;
        if (auto it = entry_index_.find(linked_id); it != entry_index_.end() && it->second < entries_.size()) {
            linked_ptr = &entries_[it->second];
        } else {
            for (const auto& e : entries_) {
                if (e.id == linked_id) {
                    linked_ptr = &e;
                    break;
                }
            }
        }
        if (!linked_ptr) {
            out_error = "BACEN PCAM240: LINKED ENTRY ID# " + std::to_string(linked_id) + " NOT FOUND.";
            return false;
        }
        if (linked_ptr->credit_cents != amount_cents) {
            out_error = "BACEN PCAM240: DEBIT AMOUNT (" + format_currency(amount_cents, true) +
                        ") DOES NOT MATCH LINKED TYPE 2 ENTRY (" + format_currency(linked_ptr->credit_cents, true) + ").";
            return false;
        }
    }

    LedgerEntry entry;
    entry.id = next_id_++;
    entry.date = *norm_date;
    entry.time = current_time_str();
    entry.account_number = acc->account_number;
    entry.transaction_code = tx_code.empty() ? "DEB200" : to_upper(trim(tx_code));
    entry.group_code = grp;
    entry.description = description.empty() ? "CHECKING ACCOUNT WITHDRAWAL / DEBIT" : to_upper(trim(description));
    entry.debit_cents = amount_cents;
    entry.credit_cents = 0;
    entry.linked_entry_id = linked_id;
    entry.type = (entry.transaction_code == "PESP580") ? EntryType::Fee : EntryType::Debit;
    entry.status = EntryStatus::Unposted;

    if (out_id) *out_id = entry.id;
    entry_index_[entry.id] = entries_.size();
    entries_.push_back(std::move(entry));
    ++revision_;
    save();
    return true;
}

bool LedgerEngine::record_transfer(
    std::string_view from_account,
    std::string_view to_account,
    std::string_view date,
    int64_t amount_cents,
    std::string_view description,
    std::string_view tx_code,
    std::string_view group_code,
    std::string& out_error,
    int64_t* out_debit_id,
    int64_t* out_credit_id
) {
    auto from_acc = find_account_fuzzy(from_account);
    if (!from_acc) {
        out_error = "SOURCE ACCOUNT (DEBIT) NOT FOUND.";
        return false;
    }
    auto to_acc = find_account_fuzzy(to_account);
    if (!to_acc) {
        out_error = "DESTINATION ACCOUNT (CREDIT) NOT FOUND.";
        return false;
    }
    if (from_acc->account_number == to_acc->account_number) {
        out_error = "SOURCE AND DESTINATION ACCOUNTS CANNOT BE THE SAME.";
        return false;
    }
    if (amount_cents <= 0) {
        out_error = "TRANSFER AMOUNT MUST BE GREATER THAN ZERO.";
        return false;
    }
    auto norm_date = normalize_date(date);
    if (!norm_date || norm_date->empty()) {
        out_error = "INVALID DATE. USE DD/MM/YYYY OR YYYY-MM-DD.";
        return false;
    }

    int64_t id_deb = next_id_++;
    int64_t id_cred = next_id_++;
    std::string now_time = current_time_str();
    std::string code = tx_code.empty() ? "TRF300" : to_upper(trim(tx_code));
    std::string grp = group_code.empty() ? "01" : to_upper(trim(group_code));
    std::string base_desc = description.empty() ? "INTER-ACCOUNT TRANSFER" : to_upper(trim(description));

    LedgerEntry deb;
    deb.id = id_deb;
    deb.date = *norm_date;
    deb.time = now_time;
    deb.account_number = from_acc->account_number;
    deb.counterpart_account = to_acc->account_number;
    deb.transaction_code = code;
    deb.group_code = grp;
    deb.description = base_desc + " -> ACCT " + to_acc->account_number;
    deb.debit_cents = amount_cents;
    deb.credit_cents = 0;
    deb.linked_entry_id = id_cred;
    deb.type = EntryType::Transfer;
    deb.status = EntryStatus::Unposted;

    LedgerEntry cred;
    cred.id = id_cred;
    cred.date = *norm_date;
    cred.time = now_time;
    cred.account_number = to_acc->account_number;
    cred.counterpart_account = from_acc->account_number;
    cred.transaction_code = code;
    cred.group_code = grp;
    cred.description = base_desc + " <- ACCT " + from_acc->account_number;
    cred.debit_cents = 0;
    cred.credit_cents = amount_cents;
    cred.linked_entry_id = id_deb;
    cred.type = EntryType::Transfer;
    cred.status = EntryStatus::Unposted;

    if (out_debit_id) *out_debit_id = id_deb;
    if (out_credit_id) *out_credit_id = id_cred;

    entry_index_[deb.id] = entries_.size();
    entries_.push_back(std::move(deb));
    entry_index_[cred.id] = entries_.size();
    entries_.push_back(std::move(cred));
    ++revision_;
    save();
    return true;
}

bool LedgerEngine::execute_quick_entry_command(
    std::string_view command_line,
    std::string_view default_account,
    std::string& out_message,
    int64_t* out_created_id
) {
    auto tokens = tokenize_command(command_line);
    if (tokens.empty()) {
        out_message = "EMPTY COMMAND. E.G.: DEB 1042 1200.00 \"RENT\" OR CRED 1042 500.00 \"DEPOSIT\"";
        return false;
    }

    std::string verb = to_upper(tokens[0]);
    std::string today = current_iso_date();

    // Transfer syntax: TRF <from> <to> <amount> [description...]
    if (verb == "TRF" || verb == "TIR" || verb == "TRANSF" || verb == "TRANSFER") {
        if (tokens.size() < 4) {
            out_message = "TRF SYNTAX: TRF <FROM_ACCT> <TO_ACCT> <AMOUNT> \"DESCRIPTION\"";
            return false;
        }
        auto cents = parse_amount_input(tokens[3]);
        if (!cents) {
            out_message = "INVALID AMOUNT IN TRF COMMAND: '" + tokens[3] + "'";
            return false;
        }
        std::string desc = "QUICK TRANSFER";
        if (tokens.size() >= 5) {
            desc.clear();
            for (size_t i = 4; i < tokens.size(); ++i) {
                if (!desc.empty()) desc.push_back(' ');
                desc.append(tokens[i]);
            }
        }
        int64_t did = 0, cid = 0;
        std::string err;
        if (!record_transfer(tokens[1], tokens[2], today, *cents, desc, "TRF300", "01", err, &did, &cid)) {
            out_message = err;
            return false;
        }
        if (out_created_id) *out_created_id = did;
        out_message = "DOUBLE-ENTRY TRANSFER (ID#" + std::to_string(did) + "/#" + std::to_string(cid) +
                      ") OF " + format_currency(*cents, true) + " RECORDED!";
        return true;
    }

    // Deposit/Credit or Withdrawal/Debit syntax:
    // DEB <acct> <amount> [description...]  OR  DEB <amount> [description...] (using default_account)
    bool is_debit = (verb == "DEB" || verb == "DEBIT" || verb == "WITHDRAW" || verb == "WDR" || verb == "PAY" || verb == "DEBITO" || verb == "SAQ");
    bool is_credit = (verb == "CRED" || verb == "CREDIT" || verb == "DEP" || verb == "DEPOSIT" || verb == "REC" || verb == "CREDITO");

    if (!is_debit && !is_credit) {
        out_message = "UNKNOWN OPERATION '" + verb + "'. USE: DEB, CRED, DEP, WDR OR TRF.";
        return false;
    }

    if (tokens.size() < 2) {
        out_message = "SYNTAX: " + verb + " <ACCOUNT> <AMOUNT> \"DESCRIPTION\"";
        return false;
    }

    std::string acc_token;
    std::string amt_token;
    size_t desc_start_idx = 3;

    // Check if tokens[1] is an account or directly an amount
    auto maybe_acc = find_account_fuzzy(tokens[1]);
    if (maybe_acc && tokens.size() >= 3) {
        acc_token = maybe_acc->account_number;
        amt_token = tokens[2];
        desc_start_idx = 3;
    } else if (!default_account.empty()) {
        acc_token = std::string(default_account);
        amt_token = tokens[1];
        desc_start_idx = 2;
    } else if (maybe_acc) {
        out_message = "MISSING AMOUNT! E.G.: " + verb + " " + maybe_acc->account_number + " 1200.00 \"DESCRIPTION\"";
        return false;
    } else {
        acc_token = tokens[1];
        amt_token = (tokens.size() >= 3) ? tokens[2] : "";
        desc_start_idx = 3;
    }

    auto cents = parse_amount_input(amt_token);
    if (!cents) {
        out_message = "INVALID MONETARY AMOUNT: '" + amt_token + "'. E.G.: 1200.00";
        return false;
    }

    std::string desc;
    for (size_t i = desc_start_idx; i < tokens.size(); ++i) {
        if (!desc.empty()) desc.push_back(' ');
        desc.append(tokens[i]);
    }
    if (desc.empty()) {
        desc = is_debit ? "QUICK DEBIT ENTRY" : "QUICK CREDIT ENTRY";
    }

    int64_t new_id = 0;
    std::string err;
    bool ok = false;
    if (is_debit) {
        ok = record_withdrawal(acc_token, today, *cents, desc, "DEB200", "01", 0, err, &new_id);
    } else {
        ok = record_deposit(acc_token, today, *cents, desc, "DEP100", "01", 0, err, &new_id);
    }

    if (!ok) {
        out_message = err;
        return false;
    }

    if (out_created_id) *out_created_id = new_id;
    out_message = (is_debit ? "DEBIT" : "CREDIT") + std::string(" ID# ") + std::to_string(new_id) +
                  " [ACCT " + acc_token + "] " + format_currency(*cents, true) + " RECORDED IN REAL TIME!";
    return true;
}

bool LedgerEngine::delete_unposted_entry(int64_t entry_id, std::string& out_error) {
    auto it = std::find_if(entries_.begin(), entries_.end(), [&](const LedgerEntry& e) {
        return e.id == entry_id;
    });
    if (it == entries_.end()) {
        out_error = "ENTRY ID# " + std::to_string(entry_id) + " NOT FOUND.";
        return false;
    }
    if (it->status == EntryStatus::Posted) {
        out_error = "ENTRY ID# " + std::to_string(entry_id) + " IS ALREADY POSTED! USE REVERSAL (COUNTERPART ENTRY).";
        return false;
    }

    int64_t partner_id = (it->type == EntryType::Transfer) ? it->linked_entry_id : 0;
    entries_.erase(it);

    if (partner_id > 0) {
        auto pit = std::find_if(entries_.begin(), entries_.end(), [&](const LedgerEntry& e) {
            return e.id == partner_id && e.status == EntryStatus::Unposted;
        });
        if (pit != entries_.end()) {
            entries_.erase(pit);
        }
    }
    rebuild_indexes();
    ++revision_;
    save();
    return true;
}

BatchBalanceAudit LedgerEngine::audit_unposted_batch(std::string_view account_filter) const {
    std::string acc = to_upper(trim(account_filter));
    if (acc.starts_with("@")) acc.clear(); // Class filters audit the full batch

    BatchBalanceAudit audit{};
    for (const auto& e : entries_) {
        if (e.status == EntryStatus::Unposted) {
            if (acc.empty() || to_upper(e.account_number) == acc) {
                audit.unposted_count++;
                audit.unposted_debits_cents += e.debit_cents;
                audit.unposted_credits_cents += e.credit_cents;
            }
        }
    }
    audit.discrepancy_cents = audit.unposted_credits_cents - audit.unposted_debits_cents;
    return audit;
}

bool LedgerEngine::post_all_unposted_strict(std::string_view account_filter, size_t& out_posted_count, std::string& out_error) {
    out_posted_count = 0;
    auto audit = audit_unposted_batch(account_filter);

    if (audit.unposted_count == 0) {
        out_error = "NO PENDING (UNPOSTED) ENTRIES IN THE CURRENT BATCH.";
        return false;
    }

    // Strict Double-Entry Verification: Total Unposted Debits MUST equal Total Unposted Credits!
    if (audit.unposted_debits_cents != audit.unposted_credits_cents) {
        std::ostringstream oss;
        oss << "DOUBLE-ENTRY VIOLATION IN BATCH! "
            << "BATCH DEBITS: " << format_currency(audit.unposted_debits_cents, true)
            << " != BATCH CREDITS: " << format_currency(audit.unposted_credits_cents, true)
            << " (DIFF: " << format_signed_currency(audit.discrepancy_cents, true) << ").";
        out_error = oss.str();
        return false;
    }

    std::string acc = to_upper(trim(account_filter));
    if (acc.starts_with("@")) acc.clear();

    for (auto& e : entries_) {
        if (e.status == EntryStatus::Unposted) {
            if (acc.empty() || to_upper(e.account_number) == acc) {
                e.status = EntryStatus::Posted;
                ++out_posted_count;
            }
        }
    }
    if (out_posted_count > 0) {
        ++revision_;
        save();
    }
    return true;
}

bool LedgerEngine::create_balancing_counterpart_entry(std::string_view account_filter, std::string& out_message, int64_t* out_id) {
    auto audit = audit_unposted_batch(account_filter);
    if (audit.unposted_count == 0) {
        out_message = "NO PENDING BATCH TO BALANCE.";
        return false;
    }
    if (audit.discrepancy_cents == 0) {
        out_message = "CURRENT BATCH IS ALREADY PERFECTLY BALANCED (DEBITS == CREDITS).";
        return true;
    }

    // Ensure synthetic clearing account exists
    if (!find_account("0001-X")) {
        std::string dummy_err;
        upsert_account(ClientAccount{
            "0001-X", "0001", "CENTRAL VAULT / SYNTHETIC CLEARING ACCOUNT",
            "00.000.000/0001-91", "SYNTHETIC ACCOUNT (TREASURY)", "SYNTHETIC", 0, current_iso_date(), true
        }, dummy_err);
    }

    std::string target_acc = (!account_filter.empty() && !account_filter.starts_with("@"))
                                 ? std::string(account_filter)
                                 : std::string("0001-X");

    LedgerEntry bal;
    bal.id = next_id_++;
    bal.date = current_iso_date();
    bal.time = current_time_str();
    bal.account_number = target_acc;
    bal.counterpart_account = "0001-X";
    bal.transaction_code = "CMP700";
    bal.group_code = "01";
    bal.status = EntryStatus::Unposted;

    if (audit.discrepancy_cents > 0) {
        // Credits > Debits: we need a balancing Debit of `discrepancy_cents`
        bal.debit_cents = audit.discrepancy_cents;
        bal.credit_cents = 0;
        bal.type = EntryType::Debit;
        bal.description = "AUTO CLEARING COUNTERPART CENTRAL VAULT (DOUBLE-ENTRY)";
    } else {
        // Debits > Credits: we need a balancing Credit of `-discrepancy_cents`
        bal.debit_cents = 0;
        bal.credit_cents = -audit.discrepancy_cents;
        bal.type = EntryType::Credit;
        bal.description = "AUTO FUNDING COUNTERPART CENTRAL VAULT (DOUBLE-ENTRY)";
    }

    if (out_id) *out_id = bal.id;
    entry_index_[bal.id] = entries_.size();
    entries_.push_back(std::move(bal));
    ++revision_;
    save();

    out_message = "ACCOUNTING COUNTERPART CREATED ON ACCOUNT " + target_acc +
                  "! BATCH NOW HAS DEBITS == CREDITS (PRESS [F7] TO POST).";
    return true;
}

bool LedgerEngine::reverse_posted_entry(int64_t entry_id, std::string_view reversal_date, std::string& out_error) {
    const LedgerEntry* orig = nullptr;
    for (const auto& e : entries_) {
        if (e.id == entry_id) {
            orig = &e;
            break;
        }
    }
    if (!orig) {
        out_error = "ENTRY ID# " + std::to_string(entry_id) + " NOT FOUND.";
        return false;
    }
    if (orig->status != EntryStatus::Posted) {
        out_error = "ENTRY NOT YET POSTED (UNPOSTED). USE [F4] DEL TO DELETE.";
        return false;
    }

    auto norm_date = normalize_date(reversal_date);
    std::string dt = (norm_date && !norm_date->empty()) ? *norm_date : current_iso_date();

    LedgerEntry rev;
    rev.id = next_id_++;
    rev.date = dt;
    rev.time = current_time_str();
    rev.account_number = orig->account_number;
    rev.counterpart_account = orig->counterpart_account;
    rev.transaction_code = "EST999";
    rev.group_code = orig->group_code;
    rev.description = "REVERSAL ENTRY #" + std::to_string(orig->id) + " (" + orig->description.substr(0, 22) + ")";
    rev.debit_cents = orig->credit_cents;
    rev.credit_cents = orig->debit_cents;
    rev.linked_entry_id = orig->id;
    rev.type = (rev.credit_cents > 0) ? EntryType::Credit : EntryType::Debit;
    rev.status = EntryStatus::Posted;

    entries_.push_back(std::move(rev));
    rebuild_indexes();
    ++revision_;
    save();
    return true;
}

std::pair<std::vector<StatementRow>, StatementSummary> LedgerEngine::query_statement(const StatementFilter& filter) const {
    std::string acc_filter = to_upper(trim(filter.account_number));
    std::string start_dt = trim(filter.start_date);
    std::string end_dt = trim(filter.end_date);
    std::string grp_filter = to_upper(trim(filter.group_filter));
    std::string query_upper = to_upper(trim(filter.search_query));

    StatementSummary summary{};

    auto matches_account_scope = [&](std::string_view acc_num) -> bool {
        if (acc_filter.empty()) return true;
        if (acc_filter == "@SYNTHETIC" || acc_filter == "@ANALYTICAL" ||
            acc_filter == "@SINTETICA" || acc_filter == "@ANALITICA") {
            bool want_synth = (acc_filter == "@SYNTHETIC" || acc_filter == "@SINTETICA");
            const ClientAccount* acc_obj = find_account_ptr(acc_num);
            if (!acc_obj) return !want_synth;
            std::string cls = to_upper(acc_obj->account_class);
            bool is_synth = (cls == "SYNTHETIC" || cls == "SINTETICA");
            return want_synth ? is_synth : !is_synth;
        }
        return to_upper(acc_num) == acc_filter;
    };

    for (const auto& acc : accounts_) {
        if (matches_account_scope(acc.account_number)) {
            summary.opening_balance_cents += acc.opening_balance_cents;
        }
    }

    std::vector<const LedgerEntry*> sorted_entries;
    sorted_entries.reserve(entries_.size());
    for (const auto& e : entries_) {
        if (!matches_account_scope(e.account_number)) {
            continue;
        }
        if (filter.posted_only && e.status != EntryStatus::Posted) {
            continue;
        }
        sorted_entries.push_back(&e);
    }

    std::sort(sorted_entries.begin(), sorted_entries.end(), [](const LedgerEntry* a, const LedgerEntry* b) {
        if (a->date != b->date) return a->date < b->date;
        return a->id < b->id;
    });

    int64_t running = summary.opening_balance_cents;
    std::vector<StatementRow> rows;
    rows.reserve(sorted_entries.size());

    for (const LedgerEntry* e : sorted_entries) {
        if (!start_dt.empty() && e->date < start_dt) {
            running += (e->credit_cents - e->debit_cents);
            summary.opening_balance_cents = running;
            continue;
        }

        if (!end_dt.empty() && e->date > end_dt) {
            continue;
        }

        // Filter by Cost Center / Group Code if specified
        if (!grp_filter.empty() && to_upper(e->group_code) != grp_filter) {
            continue;
        }

        running += (e->credit_cents - e->debit_cents);

        if (!query_upper.empty()) {
            bool match = false;
            if (to_upper(e->description).find(query_upper) != std::string::npos) match = true;
            else if (to_upper(e->transaction_code).find(query_upper) != std::string::npos) match = true;
            else if (to_upper(e->account_number).find(query_upper) != std::string::npos) match = true;
            else if (to_upper(e->group_code).find(query_upper) != std::string::npos) match = true;
            else if (std::to_string(e->id).find(query_upper) != std::string::npos) match = true;
            if (!match) continue;
        }

        summary.total_debits_cents += e->debit_cents;
        summary.total_credits_cents += e->credit_cents;
        summary.total_entries++;
        if (e->status == EntryStatus::Unposted) {
            summary.unposted_entries++;
            summary.unposted_debits_cents += e->debit_cents;
            summary.unposted_credits_cents += e->credit_cents;
        }

        rows.push_back(StatementRow{*e, running});
    }

    summary.net_diff_cents = summary.total_credits_cents - summary.total_debits_cents;
    summary.closing_balance_cents = summary.opening_balance_cents + summary.net_diff_cents;
    summary.unposted_diff_cents = summary.unposted_credits_cents - summary.unposted_debits_cents;

    return {std::move(rows), summary};
}

} // namespace jmoney::domain
