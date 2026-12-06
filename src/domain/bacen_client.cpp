#include "domain/ledger.hpp"

#include <cstdio>
#ifndef __EMSCRIPTEN__
#include <future>
#endif
#include <iomanip>
#include <sstream>
#include <string>
#include <string_view>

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
        set_display_usd_mode(is_display_usd_mode(), bacen_indicators_.usd_ptax);
    }
    if (bacen_indicators_.last_sync_time.empty()) {
        bacen_indicators_.last_sync_time = current_iso_date() + " " + current_time_str();
    }
    ++revision_;
}

} // namespace jmoney::domain
