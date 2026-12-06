#include "domain/ledger.hpp"
#include "tui/app.hpp"
#include "tui/terminal.hpp"

#include <filesystem>
#include <fstream>
#include <iomanip>
#include <memory>
#include <sstream>
#include <string>

#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#define JMONEY_EXPORT EMSCRIPTEN_KEEPALIVE
#else
#define JMONEY_EXPORT
#endif

namespace {

std::unique_ptr<jmoney::domain::LedgerEngine> g_engine;
std::unique_ptr<jmoney::tui::JMoneyApp> g_app;
std::string g_frame_buf;
std::string g_csv_buf;

} // namespace

extern "C" {

JMONEY_EXPORT void jmoney_init() {
    std::filesystem::path data_path = std::filesystem::path("data") / "jmoney_ledger.dat";
    std::error_code ec;
    std::filesystem::create_directories(data_path.parent_path(), ec);

    g_engine = std::make_unique<jmoney::domain::LedgerEngine>(data_path);
    g_engine->load();
    g_app = std::make_unique<jmoney::tui::JMoneyApp>(*g_engine);
    g_app->force_full_redraw();
}

JMONEY_EXPORT const char* jmoney_tick(int cols, int rows) {
    if (!g_app) {
        return "";
    }
    g_frame_buf = g_app->step_frame(cols, rows);
    return g_frame_buf.c_str();
}

JMONEY_EXPORT void jmoney_key_event(int key_code, int ch, int ctrl, int alt) {
    if (!g_app) {
        return;
    }
    if (key_code < 0 || key_code > static_cast<int>(jmoney::tui::KeyCode::WheelDown)) {
        return;
    }
    jmoney::tui::KeyEvent ev;
    ev.code = static_cast<jmoney::tui::KeyCode>(key_code);
    ev.ch = static_cast<char>(ch & 0x7F);
    ev.ctrl = (ctrl != 0);
    ev.alt = (alt != 0);
    g_app->dispatch_key(ev);
}

JMONEY_EXPORT int jmoney_is_running() {
    return (g_app && g_app->is_running()) ? 1 : 0;
}

JMONEY_EXPORT void jmoney_restart() {
    if (!g_engine) {
        jmoney_init();
        return;
    }
    g_app = std::make_unique<jmoney::tui::JMoneyApp>(*g_engine);
    g_app->force_full_redraw();
}

JMONEY_EXPORT void jmoney_force_redraw() {
    if (g_app) {
        g_app->force_full_redraw();
    }
}

JMONEY_EXPORT const char* jmoney_export_csv() {
    g_csv_buf.clear();
    if (!g_engine || !g_app) {
        return "";
    }
    std::filesystem::path csv_path = std::filesystem::path("data") / "statement_export.csv";
    std::string err;
    if (!g_engine->export_csv(g_app->current_filter(), csv_path, err)) {
        g_app->set_status_message("ERROR EXPORTING CSV: " + err, true);
        return "";
    }
    std::ifstream in(csv_path, std::ios::binary);
    if (!in) {
        g_app->set_status_message("ERROR READING EXPORTED CSV FILE.", true);
        return "";
    }
    std::ostringstream oss;
    oss << in.rdbuf();
    g_csv_buf = oss.str();
    g_app->set_status_message("CSV STATEMENT EXPORTED FOR BROWSER DOWNLOAD!", false);
    return g_csv_buf.c_str();
}

JMONEY_EXPORT void jmoney_set_bacen_rates(
    double usd, const char* usd_dt,
    double eur, const char* eur_dt,
    double selic, const char* selic_dt,
    double ipca, const char* ipca_dt,
    int live_ok
) {
    if (!g_engine || !g_app) {
        return;
    }
    if (!live_ok) {
        g_app->set_status_message(
            "BACEN API UNAVAILABLE OR BLOCKED BY CORS (USING LOCAL CACHED RATES).",
            true
        );
        return;
    }

    jmoney::domain::BacenIndicators ind = g_engine->bacen_indicators();
    ind.live_synced = true;
    if (usd > 0.1) {
        ind.usd_ptax = usd;
        if (usd_dt && *usd_dt) ind.usd_date = usd_dt;
    }
    if (eur > 0.1) {
        ind.eur_ptax = eur;
        if (eur_dt && *eur_dt) ind.eur_date = eur_dt;
    }
    if (selic > 0.0) {
        ind.selic_meta_aa = selic;
        if (selic_dt && *selic_dt) ind.selic_date = selic_dt;
    }
    if (ipca_dt && *ipca_dt) {
        ind.ipca_mensal = ipca;
        ind.ipca_date = ipca_dt;
    }
    ind.last_sync_time = jmoney::domain::LedgerEngine::current_iso_date() + " " +
                         jmoney::domain::LedgerEngine::current_time_str();
    g_engine->apply_bacen_indicators(ind);

    std::ostringstream oss;
    oss << std::fixed << std::setprecision(4)
        << "BACEN SGS/PTAX LIVE! USD: R$ " << ind.usd_ptax
        << " | EUR: R$ " << ind.eur_ptax
        << std::setprecision(2)
        << " | SELIC: " << ind.selic_meta_aa << "% p.a."
        << " | IPCA: " << ind.ipca_mensal << "%";
    g_app->set_status_message(oss.str(), false);
}

JMONEY_EXPORT void jmoney_reset_demo() {
    if (!g_engine || !g_app) {
        jmoney_init();
        return;
    }
    g_engine->seed_demo_data();
    g_engine->save();
    g_app->reload_after_external_change();
    g_app->set_status_message("DEMO DATABASE RESTORED SUCCESSFULLY!", false);
}

JMONEY_EXPORT int jmoney_reload_from_vfs() {
    if (!g_engine || !g_app) {
        jmoney_init();
        return 1;
    }
    std::error_code ec;
    std::filesystem::remove(g_engine->binary_path(), ec);
    if (!g_engine->load()) {
        g_app->set_status_message("FAILED TO LOAD RESTORED BACKUP FILE.", true);
        return 0;
    }
    g_app->reload_after_external_change();
    g_app->set_status_message("LEDGER BACKUP RESTORED SUCCESSFULLY!", false);
    return 1;
}

} // extern "C"
