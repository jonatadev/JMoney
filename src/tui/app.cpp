#include "tui/app.hpp"

#include <algorithm>
#include <iomanip>
#include <sstream>

namespace jmoney::tui {

JMoneyApp::JMoneyApp(domain::LedgerEngine& engine)
    : engine_(engine) {
    reset_form_fields();
    refresh_statement();
}

void JMoneyApp::refresh_statement() {
    auto [r, s] = engine_.query_statement(filter_);
    rows_ = std::move(r);
    summary_ = s;
    if (rows_.empty()) {
        selected_row_ = 0;
        scroll_offset_ = 0;
    } else {
        if (selected_row_ >= static_cast<int>(rows_.size())) {
            selected_row_ = static_cast<int>(rows_.size()) - 1;
        }
        if (selected_row_ < 0) {
            selected_row_ = 0;
        }
    }
}

void JMoneyApp::open_security_modal(std::string title, std::string msg1, std::string msg2, bool allow_auto_balance) {
    alert_.title = std::move(title);
    alert_.line1 = std::move(msg1);
    alert_.line2 = std::move(msg2);
    alert_.allow_auto_balance = allow_auto_balance;
    modal_ = ModalType::SecurityAlertModal;
}

void JMoneyApp::ensure_analytics_cache() {
    const uint64_t rev = engine_.revision();
    if (analytics_cache_rev_ == rev) {
        return;
    }

    domain::StatementFilter all_filter{};
    auto [all_rows, all_sum] = engine_.query_statement(all_filter);
    cached_vault_summary_ = all_sum;

    cached_custody_ranking_.clear();
    cached_custody_ranking_.reserve(engine_.accounts().size());
    cached_total_positive_custody_ = 0;
    cached_resident_custody_ = 0;
    cached_non_resident_custody_ = 0;

    for (const auto& a : engine_.accounts()) {
        domain::StatementFilter af{};
        af.account_number = a.account_number;
        auto [arows, asum] = engine_.query_statement(af);
        cached_custody_ranking_.push_back(CustodyRankItem{a, asum.closing_balance_cents});
        if (asum.closing_balance_cents > 0) {
            cached_total_positive_custody_ += asum.closing_balance_cents;
        }
        if (a.residence.find("FOREIGN") != std::string::npos ||
            a.residence.find("NON-RESIDENT") != std::string::npos ||
            a.residence.find("EXTERIOR") != std::string::npos) {
            cached_non_resident_custody_ += asum.closing_balance_cents;
        } else {
            cached_resident_custody_ += asum.closing_balance_cents;
        }
    }

    std::sort(cached_custody_ranking_.begin(), cached_custody_ranking_.end(),
              [](const CustodyRankItem& x, const CustodyRankItem& y) { return x.bal > y.bal; });

    analytics_cache_rev_ = rev;
}

void JMoneyApp::trigger_bacen_sync_async() {
#ifdef __EMSCRIPTEN__
    std::string msg;
    status_is_error_ = !engine_.fetch_bacen_live_indicators(msg);
    status_banner_ = msg;
#else
    bool expected = false;
    if (!bacen_sync_in_flight_.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        status_banner_ = "BACEN REST API SYNC ALREADY IN PROGRESS...";
        status_is_error_ = false;
        return;
    }

    status_banner_ = "SYNCING BACEN SGS/PTAX INDICATORS IN BACKGROUND...";
    status_is_error_ = false;
    domain::BacenIndicators base = engine_.bacen_indicators();

    bacen_worker_ = std::jthread([this, base]() mutable {
        std::string msg;
        bool ok = domain::LedgerEngine::fetch_bacen_indicators_detached(base, msg);
        {
            std::scoped_lock lk(bacen_mtx_);
            pending_bacen_ = BacenSyncResult{std::move(base), std::move(msg), ok};
        }
        bacen_sync_in_flight_.store(false, std::memory_order_release);
    });
#endif
}

void JMoneyApp::poll_bacen_sync_result() {
#ifndef __EMSCRIPTEN__
    std::optional<BacenSyncResult> ready;
    {
        std::scoped_lock lk(bacen_mtx_);
        if (pending_bacen_.has_value()) {
            ready = std::move(pending_bacen_);
            pending_bacen_.reset();
        }
    }
    if (ready.has_value()) {
        if (ready->ok) {
            engine_.apply_bacen_indicators(ready->indicators);
        }
        status_banner_ = std::move(ready->message);
        status_is_error_ = !ready->ok;
    }
#endif
}

void JMoneyApp::run() {
    Terminal term;
    ScreenBuffer buf;

    while (running_) {
        poll_bacen_sync_result();
        auto [w, h] = term.get_size();
        if (term.consume_resize_event() || buf.width() != w || buf.height() != h) {
            buf.resize(w, h);
        }

        frame_tick_++;
        cursor_blink_on_ = ((frame_tick_ / 6) % 2 == 0);
        if (boot_handshake_progress_ < 100) {
            boot_handshake_progress_ = std::min(100, boot_handshake_progress_ + 5);
            boot_packets_tx_ += 17;
        }

        if (frame_tick_ == 1 || frame_tick_ % 15 == 0) {
            const char* view_label = "BOOT-CRT";
            switch (view_) {
                case ViewMode::SplashSisbacen: view_label = "MAIN TERMINAL"; break;
                case ViewMode::MainLedger:     view_label = "ULTRA-LEDGER GENERAL LEDGER"; break;
                case ViewMode::SisbacenForm:   view_label = "SISBACEN PCAM240 TRANSACTION"; break;
                case ViewMode::TelemetryCrt:   view_label = "CRT TELEMETRY"; break;
            }
            Terminal::set_window_title(std::string("\xF0\x9F\x8F\xA6 JMONEY // ") + view_label + " [v2.10.04]");
        }

        render_to_buffer(buf);
        std::string_view delta = buf.render_ansi_diff_view();
        if (!delta.empty()) {
            term.flush_frame(delta);
        }

        KeyEvent ev = term.read_key(60);
        if (ev.code != KeyCode::None) {
            handle_key(ev);
        }
    }
}

std::string JMoneyApp::step_frame(int cols, int rows) {
    int w = std::max(60, cols);
    int h = std::max(20, rows);
    if (web_buf_.width() != w || web_buf_.height() != h) {
        web_buf_.resize(w, h);
    }

    frame_tick_++;
    cursor_blink_on_ = ((frame_tick_ / 6) % 2 == 0);
    if (boot_handshake_progress_ < 100) {
        boot_handshake_progress_ = std::min(100, boot_handshake_progress_ + 5);
        boot_packets_tx_ += 17;
    }

    render_to_buffer(web_buf_);
    return web_buf_.render_ansi_diff();
}

void JMoneyApp::dispatch_key(const KeyEvent& ev) {
    if (ev.code != KeyCode::None) {
        handle_key(ev);
    }
}

void JMoneyApp::set_status_message(std::string msg, bool is_error) {
    status_banner_ = std::move(msg);
    status_is_error_ = is_error;
}

void JMoneyApp::reload_after_external_change() {
    filter_ = domain::StatementFilter{};
    selected_row_ = 0;
    scroll_offset_ = 0;
    modal_ = ModalType::None;
    reset_form_fields();
    refresh_statement();
    web_buf_.invalidate_diff();
}

bool JMoneyApp::handle_global_ctrl_shortcut(const KeyEvent& ev) {
    if (!ev.ctrl) return false;

    if (ev.ch == 'Q' || ev.ch == 'q') {
        running_ = false;
        return true;
    }
    if (ev.ch == 'S' || ev.ch == 's') {
        scanline_enabled_ = !scanline_enabled_;
        status_banner_ = std::string("CRT SCANLINES EFFECT: ") + (scanline_enabled_ ? "ENABLED [ON]" : "DISABLED [OFF]");
        status_is_error_ = false;
        return true;
    }
    if (ev.ch == 'B' || ev.ch == 'b') {
        bool next_fmt = !domain::LedgerEngine::is_br_number_format();
        domain::LedgerEngine::set_br_number_format(next_fmt);
        status_banner_ = std::string("NUMBER FORMAT: ") +
                         (next_fmt ? "BRAZILIAN STANDARD (1.234,56)" : "MAINFRAME STANDARD (1,234.56)");
        status_is_error_ = false;
        return true;
    }
    if (ev.ch == 'U' || ev.ch == 'u') {
        bool next_usd = !domain::LedgerEngine::is_display_usd_mode();
        domain::LedgerEngine::set_display_usd_mode(next_usd, domain::LedgerEngine::ptax_rate());
        std::ostringstream oss;
        oss << "DISPLAY CURRENCY CHANGED TO: "
            << (next_usd ? "US DOLLAR (US$ // PTAX " : "BRAZILIAN REAL (R$)");
        if (next_usd) {
            oss << std::fixed << std::setprecision(2) << domain::LedgerEngine::ptax_rate() << ")";
        }
        status_banner_ = oss.str();
        status_is_error_ = false;
        return true;
    }
    if (ev.ch == 'E' || ev.ch == 'e') {
        std::string err;
        auto csv_path = engine_.data_path().parent_path() / "statement_export.csv";
        if (engine_.export_csv(filter_, csv_path, err)) {
            status_banner_ = "STATEMENT EXPORTED TO CSV SUCCESSFULLY: " + csv_path.generic_string();
            status_is_error_ = false;
        } else {
            open_security_modal("CSV EXPORT ERROR", err, csv_path.generic_string());
        }
        return true;
    }
    if (ev.ch == 'N' || ev.ch == 'n') {
        open_quick_entry_modal('C');
        return true;
    }
    if (ev.ch == 'R' || ev.ch == 'r') {
        trigger_bacen_sync_async();
        return true;
    }
    return false;
}

bool JMoneyApp::handle_global_function_key(const KeyEvent& ev) {
    if (ev.code == KeyCode::F1) {
        modal_ = ModalType::HelpOverlay;
        return true;
    }
    if (ev.code == KeyCode::F8) {
        int next_t = (static_cast<int>(theme_) + 1) % 4;
        theme_ = static_cast<ThemeId>(next_t);
        status_banner_ = "TUI THEME CHANGED TO: " + Terminal::get_palette(theme_).name;
        status_is_error_ = false;
        return true;
    }
    if (ev.code == KeyCode::F9) {
        open_security_modal(
            "SECURITY CRITICAL",
            "UNAUTHORIZED UPLINK DETECTED AT PORT: 0801",
            "SYSTEM HALT INITIATED TO PREVENT DATA CORRUPTION"
        );
        return true;
    }
    if (ev.code == KeyCode::F10) {
        int next_v = (static_cast<int>(view_) + 1) % 4;
        view_ = static_cast<ViewMode>(next_v);
        if (view_ == ViewMode::SisbacenForm && theme_ == ThemeId::UltraLedgerGreen) {
            status_banner_ = "SISBACEN/PCAM240 TRANSACTION SCREEN. TIP: PRESS [F8] TO ENABLE SISBACEN NAVY BLUE!";
        } else {
            status_banner_ = "SWITCHED VIEW MODULE ([F10]).";
        }
        status_is_error_ = false;
        return true;
    }
    if (ev.code == KeyCode::F12) {
        view_ = ViewMode::SplashSisbacen;
        status_banner_ = "RETURNED TO SISBACEN / JMONEY BOOT SCREEN (PF12).";
        status_is_error_ = false;
        return true;
    }
    return false;
}

void JMoneyApp::handle_key(const KeyEvent& ev) {
    if (handle_global_ctrl_shortcut(ev)) return;

    if (modal_ != ModalType::None) {
        handle_modal_key(ev);
        return;
    }
    if (cmd_bar_.active) {
        handle_command_bar_key(ev);
        return;
    }
    if (handle_global_function_key(ev)) return;

    switch (view_) {
        case ViewMode::SplashSisbacen:
            handle_splash_key(ev);
            break;
        case ViewMode::MainLedger:
            handle_ledger_key(ev);
            break;
        case ViewMode::SisbacenForm:
            handle_form_key(ev);
            break;
        case ViewMode::TelemetryCrt:
            handle_telemetry_key(ev);
            break;
    }
}

void JMoneyApp::render_to_buffer(ScreenBuffer& buf) {
    const auto& pal = Terminal::get_palette(theme_);
    buf.clear(Style{pal.fg_primary, pal.bg_primary, false});

    switch (view_) {
        case ViewMode::SplashSisbacen:
            render_splash_sisbacen(buf, pal);
            break;
        case ViewMode::MainLedger:
            render_main_ledger(buf, pal);
            break;
        case ViewMode::SisbacenForm:
            render_sisbacen_form(buf, pal);
            break;
        case ViewMode::TelemetryCrt:
            render_telemetry_crt(buf, pal);
            break;
    }

    if (modal_ != ModalType::None) {
        render_active_modal(buf, pal);
    }
}

void JMoneyApp::render_sisbacen_status_line(ScreenBuffer& buf, const ThemePalette& pal, std::string_view tx_code) {
    int w = buf.width();
    int h = buf.height();

    if (cmd_bar_.active) {
        buf.fill_rect(1, h - 2, w - 2, 1, " ", Style{pal.fg_highlight, pal.bg_highlight, true});
        buf.put_text(2, h - 2, "=> " + cmd_bar_.input + "_", Style{pal.fg_highlight, pal.bg_highlight, true});
    }

    Style bar_style{Rgb{15, 15, 20}, Rgb{205, 208, 214}, false};
    Style bar_bold{Rgb{0, 0, 90}, Rgb{205, 208, 214}, true};
    buf.fill_rect(0, h - 1, w, 1, " ", bar_style);

    std::string left_ind = "4 \xE2\x96\xA1"; // "4 □"
    buf.put_text(1, h - 1, left_ind, bar_bold);
    buf.put_text(22, h - 1, "Aa  A Sisbacen // JMoney", bar_bold);

    std::ostringstream rc;
    rc << "R " << std::setw(2) << (selected_row_ + 1) << " C " << std::setw(2) << (form_field_idx_ + 1)
       << "  [" << tx_code << "]";
    buf.put_text(50, h - 1, rc.str(), bar_style);

    std::string dt_now = domain::LedgerEngine::current_time_str().substr(0, 5) + "  " +
                         domain::LedgerEngine::format_date_retro(domain::LedgerEngine::current_iso_date());
    buf.put_text_right(w - 2, h - 1, dt_now, bar_bold);
}

} // namespace jmoney::tui
