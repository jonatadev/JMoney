#include "tui/app.hpp"
#include "tui/view_helpers.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace jmoney::tui {

using internal::pad_or_trunc;
using internal::to_upper_str;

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

void JMoneyApp::reset_form_fields() {
    form_field_idx_ = 0;
    form_values_.assign(6, "");
    std::string default_acc = filter_.account_number;
    if (default_acc.empty() && !engine_.accounts().empty()) {
        default_acc = engine_.accounts().front().account_number;
    }
    std::string today_br = domain::LedgerEngine::format_date_br(domain::LedgerEngine::current_iso_date());

    switch (form_mode_) {
        case FormSubMode::DepositCredit:
            // [0] Account, [1] Date, [2] Amount, [3] Tx Code, [4] Group Code, [5] Description
            form_values_[0] = default_acc;
            form_values_[1] = today_br;
            form_values_[2] = "";
            form_values_[3] = "DEP100";
            form_values_[4] = "01";
            form_values_[5] = "CHECKING ACCOUNT DEPOSIT";
            break;
        case FormSubMode::WithdrawalDebit:
            // [0] Account, [1] Date, [2] Amount, [3] Tx Code, [4] Group Code (01 or 46), [5] Description / Linked ID#
            form_values_[0] = default_acc;
            form_values_[1] = today_br;
            form_values_[2] = "";
            form_values_[3] = "DEB200";
            form_values_[4] = "01";
            form_values_[5] = "AUTHORIZED WITHDRAWAL / PAYMENT";
            break;
        case FormSubMode::TransferTir:
            // [0] Source Acct, [1] Dest Acct, [2] Date, [3] Amount, [4] Tx Code/Group, [5] Description
            form_values_[0] = default_acc;
            form_values_[1] = (engine_.accounts().size() > 1 && engine_.accounts()[0].account_number == default_acc)
                                  ? engine_.accounts()[1].account_number
                                  : default_acc;
            form_values_[2] = today_br;
            form_values_[3] = "";
            form_values_[4] = "TRF300";
            form_values_[5] = "INTER-ACCOUNT TRANSFER / TIR";
            break;
        case FormSubMode::NewClientAccount:
            // [0] Account Number, [1] Branch, [2] Name/Legal Entity, [3] Tax ID/CPF/CNPJ/ROF, [4] Domicile (1=RESIDENT, 2=FOREIGN), [5] Opening Balance
            form_values_[0] = "5020-7";
            form_values_[1] = "0001";
            form_values_[2] = "";
            form_values_[3] = "";
            form_values_[4] = "1";
            form_values_[5] = "0.00";
            break;
    }
}

void JMoneyApp::open_security_modal(std::string title, std::string msg1, std::string msg2, bool allow_auto_balance) {
    alert_title_ = std::move(title);
    alert_line1_ = std::move(msg1);
    alert_line2_ = std::move(msg2);
    alert_allow_auto_balance_ = allow_auto_balance;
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

void JMoneyApp::open_quick_entry_modal(char initial_type) {
    modal_ = ModalType::QuickEntryModal;
    quick_field_idx_ = 0;
    quick_prompt_line_.clear();
    quick_type_ = (initial_type == 'D' || initial_type == 'S') ? "DEB" : "CRED";
    if (!filter_.account_number.empty() && !filter_.account_number.starts_with("@")) {
        quick_account_ = filter_.account_number;
    } else if (!engine_.accounts().empty()) {
        quick_account_ = engine_.accounts().front().account_number;
    }
    quick_amount_.clear();
    quick_group_ = "01";
    quick_desc_ = (quick_type_ == "DEB") ? "QUICK WITHDRAWAL / DEBIT" : "QUICK DEPOSIT / CREDIT";
}

void JMoneyApp::submit_quick_entry_modal() {
    std::string msg;
    int64_t created_id = 0;
    std::string default_acc = (!filter_.account_number.empty() && !filter_.account_number.starts_with("@"))
                                  ? filter_.account_number
                                  : quick_account_;

    if (!quick_prompt_line_.empty()) {
        if (engine_.execute_quick_entry_command(quick_prompt_line_, default_acc, msg, &created_id)) {
            if (quick_auto_counterpart_) {
                std::string bal_msg;
                engine_.create_balancing_counterpart_entry("", bal_msg);
            }
            modal_ = ModalType::None;
            refresh_statement();
            status_banner_ = msg;
            status_is_error_ = false;
        } else {
            status_banner_ = msg;
            status_is_error_ = true;
        }
        return;
    }

    auto cents = domain::LedgerEngine::parse_amount_input(quick_amount_);
    if (!cents) {
        status_banner_ = "ENTER A CLI COMMAND ON LINE 1 OR A VALID AMOUNT IN THE AMOUNT FIELD (E.G.: 1200.00)!";
        status_is_error_ = true;
        return;
    }

    std::string today = domain::LedgerEngine::current_iso_date();
    bool ok = false;
    if (quick_type_ == "DEB") {
        ok = engine_.record_withdrawal(quick_account_, today, *cents, quick_desc_, "DEB200", quick_group_, 0, msg, &created_id);
    } else {
        ok = engine_.record_deposit(quick_account_, today, *cents, quick_desc_, "DEP100", quick_group_, 0, msg, &created_id);
    }

    if (ok) {
        if (quick_auto_counterpart_) {
            std::string bal_msg;
            engine_.create_balancing_counterpart_entry("", bal_msg);
        }
        modal_ = ModalType::None;
        refresh_statement();
        status_banner_ = (quick_type_ == "DEB" ? "QUICK DEBIT" : "QUICK CREDIT") + std::string(" ID# ") +
                         std::to_string(created_id) + " (" + domain::LedgerEngine::format_currency(*cents, true) + ") RECORDED!";
        status_is_error_ = false;
    } else {
        status_banner_ = msg;
        status_is_error_ = true;
    }
}

void JMoneyApp::handle_key(const KeyEvent& ev) {
    // Global quit on Ctrl+Q
    if (ev.ctrl && (ev.ch == 'Q' || ev.ch == 'q')) {
        running_ = false;
        return;
    }

    // Global Ctrl+S: Toggle CRT Scanline sweep effect
    if (ev.ctrl && (ev.ch == 'S' || ev.ch == 's')) {
        scanline_enabled_ = !scanline_enabled_;
        status_banner_ = std::string("CRT SCANLINES EFFECT: ") + (scanline_enabled_ ? "ENABLED [ON]" : "DISABLED [OFF]");
        status_is_error_ = false;
        return;
    }

    // Global Ctrl+B: Toggle Brazilian (1.234,56) vs US/Mainframe (1,234.56) number format
    if (ev.ctrl && (ev.ch == 'B' || ev.ch == 'b')) {
        bool next_fmt = !domain::LedgerEngine::is_br_number_format();
        domain::LedgerEngine::set_br_number_format(next_fmt);
        status_banner_ = std::string("NUMBER FORMAT: ") +
                         (next_fmt ? "BRAZILIAN STANDARD (1.234,56)" : "MAINFRAME STANDARD (1,234.56)");
        status_is_error_ = false;
        return;
    }

    // Global Ctrl+U: Toggle Currency BRL (R$) vs USD (US$ PTAX)
    if (ev.ctrl && (ev.ch == 'U' || ev.ch == 'u')) {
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
        return;
    }

    // Global Ctrl+E: Export active statement to CSV (`data/statement_export.csv`)
    if (ev.ctrl && (ev.ch == 'E' || ev.ch == 'e')) {
        std::string err;
        auto csv_path = engine_.data_path().parent_path() / "statement_export.csv";
        if (engine_.export_csv(filter_, csv_path, err)) {
            status_banner_ = "STATEMENT EXPORTED TO CSV SUCCESSFULLY: " + csv_path.generic_string();
            status_is_error_ = false;
        } else {
            open_security_modal("CSV EXPORT ERROR", err, csv_path.generic_string());
        }
        return;
    }

    // Global Ctrl+N: Open Quick-Entry Floating Modal
    if (ev.ctrl && (ev.ch == 'N' || ev.ch == 'n')) {
        open_quick_entry_modal('C');
        return;
    }

    // Global Ctrl+R: Synchronize Live Indicators with BACEN REST API (api.bcb.gov.br)
    if (ev.ctrl && (ev.ch == 'R' || ev.ch == 'r')) {
        trigger_bacen_sync_async();
        return;
    }

    // Active modal intercepts all keys first
    if (modal_ != ModalType::None) {
        handle_modal_key(ev);
        return;
    }

    // Active Sisbacen command bar `=>` intercepts typing & history navigation
    if (command_bar_active_) {
        handle_command_bar_key(ev);
        return;
    }

    // Global Function Keys across views
    if (ev.code == KeyCode::F1) {
        modal_ = ModalType::HelpOverlay;
        return;
    }
    if (ev.code == KeyCode::F8) {
        int next_t = (static_cast<int>(theme_) + 1) % 4;
        theme_ = static_cast<ThemeId>(next_t);
        status_banner_ = "TUI THEME CHANGED TO: " + Terminal::get_palette(theme_).name;
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::F9) {
        open_security_modal(
            "SECURITY CRITICAL",
            "UNAUTHORIZED UPLINK DETECTED AT PORT: 0801",
            "SYSTEM HALT INITIATED TO PREVENT DATA CORRUPTION"
        );
        return;
    }
    if (ev.code == KeyCode::F10) {
        // Cycle through the 4 primary screens
        int next_v = (static_cast<int>(view_) + 1) % 4;
        view_ = static_cast<ViewMode>(next_v);
        if (view_ == ViewMode::SisbacenForm && theme_ == ThemeId::UltraLedgerGreen) {
            status_banner_ = "SISBACEN/PCAM240 TRANSACTION SCREEN. TIP: PRESS [F8] TO ENABLE SISBACEN NAVY BLUE!";
        } else {
            status_banner_ = "SWITCHED VIEW MODULE ([F10]).";
        }
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::F12) {
        view_ = ViewMode::SplashSisbacen;
        status_banner_ = "RETURNED TO SISBACEN / JMONEY BOOT SCREEN (PF12).";
        status_is_error_ = false;
        return;
    }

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

void JMoneyApp::handle_command_bar_key(const KeyEvent& ev) {
    if (ev.code == KeyCode::Escape) {
        command_bar_active_ = false;
        command_bar_input_.clear();
        history_nav_idx_ = -1;
        status_banner_ = "COMMAND LINE CANCELLED.";
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::Enter) {
        std::string cmd = command_bar_input_;
        command_bar_active_ = false;
        command_bar_input_.clear();
        history_nav_idx_ = -1;
        if (!cmd.empty()) {
            if (command_history_.empty() || command_history_.back() != cmd) {
                command_history_.push_back(cmd);
            }
        }
        execute_command_prompt(cmd);
        return;
    }
    if (ev.code == KeyCode::Up) {
        if (!command_history_.empty()) {
            if (history_nav_idx_ < 0) {
                history_nav_idx_ = static_cast<int>(command_history_.size()) - 1;
            } else if (history_nav_idx_ > 0) {
                history_nav_idx_--;
            }
            command_bar_input_ = command_history_[static_cast<size_t>(history_nav_idx_)];
        }
        return;
    }
    if (ev.code == KeyCode::Down) {
        if (!command_history_.empty() && history_nav_idx_ >= 0) {
            history_nav_idx_++;
            if (history_nav_idx_ >= static_cast<int>(command_history_.size())) {
                history_nav_idx_ = -1;
                command_bar_input_.clear();
            } else {
                command_bar_input_ = command_history_[static_cast<size_t>(history_nav_idx_)];
            }
        }
        return;
    }
    if (ev.code == KeyCode::Backspace) {
        if (!command_bar_input_.empty()) command_bar_input_.pop_back();
        return;
    }
    if (ev.code == KeyCode::Char && ev.ch >= 32 && command_bar_input_.size() < 64) {
        command_bar_input_.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(ev.ch))));
        return;
    }
}

void JMoneyApp::execute_command_prompt(std::string_view cmd_raw) {
    std::string cmd = to_upper_str(cmd_raw);
    if (cmd.empty()) return;

    // Direct Quick-Entry CLI execution if command has spaces (e.g. `DEB 1042 1200.00 "Rent"`, `CRED 1042 500`, `TRF 1042 3010 250`)
    if (cmd.starts_with("DEB ") || cmd.starts_with("DEBIT ") || cmd.starts_with("WDR ") || cmd.starts_with("SAQ ") ||
        cmd.starts_with("CRED ") || cmd.starts_with("CREDIT ") || cmd.starts_with("DEP ") ||
        cmd.starts_with("TRF ") || cmd.starts_with("TIR ")) {
        std::string msg;
        std::string default_acc = (!filter_.account_number.empty() && !filter_.account_number.starts_with("@"))
                                      ? filter_.account_number
                                      : "";
        if (engine_.execute_quick_entry_command(cmd_raw, default_acc, msg)) {
            refresh_statement();
            status_banner_ = msg;
            status_is_error_ = false;
        } else {
            status_banner_ = msg;
            status_is_error_ = true;
        }
        return;
    }

    if (cmd == "BACEN" || cmd == "SGS" || cmd == "SYNC" || cmd == "API") {
        trigger_bacen_sync_async();
        return;
    }
    if (cmd == "CSV" || cmd == "EXPORT") {
        std::string err;
        auto csv_path = engine_.data_path().parent_path() / "statement_export.csv";
        if (engine_.export_csv(filter_, csv_path, err)) {
            status_banner_ = "STATEMENT EXPORTED TO CSV: " + csv_path.generic_string();
            status_is_error_ = false;
        } else {
            status_banner_ = err;
            status_is_error_ = true;
        }
        return;
    }
    if (cmd == "TRIAL" || cmd == "BALANCE" || cmd == "BALANCETE") {
        modal_ = ModalType::TrialBalanceModal;
        status_banner_ = "TRIAL BALANCE OPENED. PRESS [X] TO EXPORT CSV OR [ESC] TO CLOSE.";
        status_is_error_ = false;
        return;
    }
    if (cmd == "QUICK" || cmd == "RAPIDO") {
        open_quick_entry_modal('C');
        return;
    }
    if (cmd == "SCAN" || cmd == "SCANLINES") {
        scanline_enabled_ = !scanline_enabled_;
        status_banner_ = std::string("CRT SCANLINES EFFECT: ") + (scanline_enabled_ ? "ENABLED [ON]" : "DISABLED [OFF]");
        status_is_error_ = false;
        return;
    }
    if (cmd == "BR" || cmd == "BRL") {
        domain::LedgerEngine::set_display_usd_mode(false);
        domain::LedgerEngine::set_br_number_format(true);
        status_banner_ = "CURRENCY SET TO BRAZILIAN REAL (R$ 1.234,56).";
        status_is_error_ = false;
        return;
    }
    if (cmd == "US" || cmd == "USD" || cmd.starts_with("PTAX")) {
        double rate = domain::LedgerEngine::ptax_rate();
        if (cmd.size() > 5 && cmd.starts_with("PTAX ")) {
            try {
                rate = std::stod(cmd.substr(5));
            } catch (...) {}
        }
        domain::LedgerEngine::set_display_usd_mode(true, rate);
        std::ostringstream oss;
        oss << "DISPLAY CONVERTED TO US DOLLAR (US$) // PTAX RATE: " << std::fixed << std::setprecision(2) << domain::LedgerEngine::ptax_rate();
        status_banner_ = oss.str();
        status_is_error_ = false;
        return;
    }

    if (cmd == "PCAM240" || cmd == "PCAM260" || cmd == "DEP" || cmd == "DEPOSIT") {
        view_ = ViewMode::SisbacenForm;
        form_mode_ = FormSubMode::DepositCredit;
        reset_form_fields();
        if (cmd.starts_with("PCAM")) {
            form_values_[3] = cmd;
            form_values_[4] = "46";
            form_values_[5] = "TIR TYPE 2 (REMITTANCE) - NON-RESIDENT CREDIT";
        }
        status_banner_ = "TRANSACTION " + cmd + " STARTED.";
        status_is_error_ = false;
    } else if (cmd == "WDR" || cmd == "DEBIT" || cmd == "DEB200" || cmd == "SAQ") {
        view_ = ViewMode::SisbacenForm;
        form_mode_ = FormSubMode::WithdrawalDebit;
        reset_form_fields();
        status_banner_ = "WITHDRAWAL / DEBIT TRANSACTION STARTED.";
        status_is_error_ = false;
    } else if (cmd == "TRF" || cmd == "TIR" || cmd == "TRF300" || cmd == "TRANSFER") {
        view_ = ViewMode::SisbacenForm;
        form_mode_ = FormSubMode::TransferTir;
        reset_form_fields();
        status_banner_ = "INTER-ACCOUNT TRANSFER TRANSACTION STARTED.";
        status_is_error_ = false;
    } else if (cmd == "PESP580" || cmd == "REGISTER" || cmd == "CLIENT" || cmd == "ACCOUNT") {
        view_ = ViewMode::SisbacenForm;
        form_mode_ = FormSubMode::NewClientAccount;
        reset_form_fields();
        status_banner_ = "TRANSACTION PESP580 - CLIENT ACCOUNT REGISTRATION.";
        status_is_error_ = false;
    } else if (cmd == "LEDGER" || cmd == "STATEMENT") {
        view_ = ViewMode::MainLedger;
        status_banner_ = "ULTRA-LEDGER / STATEMENT MODULE ACTIVE.";
        status_is_error_ = false;
    } else if (cmd == "STATUS" || cmd == "CRT" || cmd == "TELEMETRY") {
        view_ = ViewMode::TelemetryCrt;
        status_banner_ = "CRT TELEMETRY & CASHFLOW ANALYTICS MONITOR ACTIVE.";
        status_is_error_ = false;
    } else if (cmd == "GREEN") {
        theme_ = ThemeId::UltraLedgerGreen;
        status_banner_ = "THEME CHANGED: " + Terminal::get_palette(theme_).name;
        status_is_error_ = false;
    } else if (cmd == "BLUE" || cmd == "SISBACEN") {
        theme_ = ThemeId::SisbacenBlue;
        status_banner_ = "THEME CHANGED: " + Terminal::get_palette(theme_).name;
        status_is_error_ = false;
    } else if (cmd == "AMBER") {
        theme_ = ThemeId::CyberAmber;
        status_banner_ = "THEME CHANGED: " + Terminal::get_palette(theme_).name;
        status_is_error_ = false;
    } else if (cmd == "BLOOMBERG" || cmd == "BBG") {
        theme_ = ThemeId::BloombergTerminal;
        status_banner_ = "THEME CHANGED: " + Terminal::get_palette(theme_).name;
        status_is_error_ = false;
    } else if (cmd == "QUIT" || cmd == "EXIT") {
        running_ = false;
    } else {
        status_banner_ = "UNKNOWN TRANSACTION: '" + cmd + "'. TRY: PCAM240, PESP580, DEP, WDR, TRF, LEDGER, CRT.";
        status_is_error_ = true;
    }
}

void JMoneyApp::handle_modal_key(const KeyEvent& ev) {
    if (modal_ == ModalType::TrialBalanceModal) {
        if (ev.code == KeyCode::Escape || ev.code == KeyCode::Enter) {
            modal_ = ModalType::None;
            return;
        }
        if (ev.code == KeyCode::Char && (ev.ch == 'x' || ev.ch == 'X')) {
            std::string err;
            auto csv_path = engine_.data_path().parent_path() / "trial_balance.csv";
            if (engine_.export_trial_balance_csv(csv_path, err, false)) {
                status_banner_ = "TRIAL BALANCE EXPORTED TO CSV: " + csv_path.generic_string();
                status_is_error_ = false;
            } else {
                status_banner_ = err;
                status_is_error_ = true;
            }
            modal_ = ModalType::None;
            return;
        }
        return;
    }

    if (modal_ == ModalType::HelpOverlay || modal_ == ModalType::SecurityAlertModal) {
        if (ev.code == KeyCode::Escape || ev.code == KeyCode::Enter || ev.code == KeyCode::F1 ||
            ev.code == KeyCode::F9 || ev.code == KeyCode::Char) {
            modal_ = ModalType::None;
            status_banner_ = "OPERATION RESUMED.";
            status_is_error_ = false;
        }
        return;
    }

    if (modal_ == ModalType::QuickEntryModal) {
        if (ev.code == KeyCode::Escape) {
            modal_ = ModalType::None;
            return;
        }
        if (ev.code == KeyCode::Tab || ev.code == KeyCode::Down) {
            quick_field_idx_ = (quick_field_idx_ + 1) % 7;
            return;
        }
        if (ev.code == KeyCode::ShiftTab || ev.code == KeyCode::Up) {
            quick_field_idx_ = (quick_field_idx_ + 6) % 7;
            return;
        }
        if (ev.code == KeyCode::Enter || ev.code == KeyCode::F2) {
            submit_quick_entry_modal();
            return;
        }
        if (quick_field_idx_ == 1) {
            if (ev.code == KeyCode::Char && (ev.ch == ' ' || ev.ch == 'd' || ev.ch == 'D' || ev.ch == 'c' || ev.ch == 'C')) {
                quick_type_ = (quick_type_ == "CRED") ? "DEB" : "CRED";
            }
            return;
        }
        if (quick_field_idx_ == 6) {
            if (ev.code == KeyCode::Char && (ev.ch == ' ' || ev.ch == 'x' || ev.ch == 'X')) {
                quick_auto_counterpart_ = !quick_auto_counterpart_;
            }
            return;
        }

        std::string* qtarget = nullptr;
        size_t max_len = 36;
        if (quick_field_idx_ == 0) { qtarget = &quick_prompt_line_; max_len = 52; }
        else if (quick_field_idx_ == 2) { qtarget = &quick_account_; max_len = 14; }
        else if (quick_field_idx_ == 3) { qtarget = &quick_amount_; max_len = 16; }
        else if (quick_field_idx_ == 4) { qtarget = &quick_group_; max_len = 4; }
        else if (quick_field_idx_ == 5) { qtarget = &quick_desc_; max_len = 38; }

        if (qtarget) {
            if (ev.code == KeyCode::Backspace && !qtarget->empty()) {
                qtarget->pop_back();
            } else if (ev.code == KeyCode::Char && ev.ch >= 32 && qtarget->size() < max_len) {
                qtarget->push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(ev.ch))));
            }
        }
        return;
    }

    if (modal_ == ModalType::EntryDetailModal) {
        if (ev.code == KeyCode::Escape || ev.code == KeyCode::Enter) {
            modal_ = ModalType::None;
            return;
        }
        if (ev.code == KeyCode::Char && (ev.ch == 'r' || ev.ch == 'R' || ev.ch == 'e' || ev.ch == 'E') && !rows_.empty()) {
            const auto& entry = rows_[static_cast<size_t>(selected_row_)].entry;
            std::string err;
            if (engine_.reverse_posted_entry(entry.id, domain::LedgerEngine::current_iso_date(), err)) {
                modal_ = ModalType::None;
                refresh_statement();
                status_banner_ = "ACCOUNTING REVERSAL RECORDED SUCCESSFULLY FOR ENTRY ID# " + std::to_string(entry.id) + ".";
                status_is_error_ = false;
            } else {
                modal_ = ModalType::None;
                open_security_modal("OPERATION DENIED BY LEDGER", err, "VERIFY ENTRY STATUS BEFORE REVERSING");
            }
            return;
        }
        return;
    }

    if (modal_ == ModalType::AccountPickerModal) {
        int total_options = static_cast<int>(engine_.accounts().size()) + 1; // Option 0 = CONSOLIDATED LEDGER (ALL ACCOUNTS)
        if (ev.code == KeyCode::Escape) {
            modal_ = ModalType::None;
            return;
        }
        if (ev.code == KeyCode::Up || ev.code == KeyCode::WheelUp || (ev.code == KeyCode::Char && (ev.ch == 'k' || ev.ch == 'K'))) {
            picker_idx_ = (picker_idx_ - 1 + total_options) % total_options;
            return;
        }
        if (ev.code == KeyCode::Down || ev.code == KeyCode::WheelDown || (ev.code == KeyCode::Char && (ev.ch == 'j' || ev.ch == 'J'))) {
            picker_idx_ = (picker_idx_ + 1) % total_options;
            return;
        }
        if (ev.code == KeyCode::Enter) {
            if (picker_idx_ == 0) {
                filter_.account_number.clear();
                status_banner_ = "VIEWING CONSOLIDATED GENERAL LEDGER (ALL ACCOUNTS).";
            } else {
                const auto& acc = engine_.accounts()[static_cast<size_t>(picker_idx_ - 1)];
                filter_.account_number = acc.account_number;
                status_banner_ = "SELECTED ACCOUNT: ACCT " + acc.account_number + " - " + acc.name;
            }
            status_is_error_ = false;
            modal_ = ModalType::None;
            selected_row_ = 0;
            scroll_offset_ = 0;
            refresh_statement();
            return;
        }
        if (ev.code == KeyCode::F3 || (ev.code == KeyCode::Char && (ev.ch == 'n' || ev.ch == 'N'))) {
            modal_ = ModalType::None;
            view_ = ViewMode::SisbacenForm;
            form_mode_ = FormSubMode::NewClientAccount;
            reset_form_fields();
            status_banner_ = "FILL IN THE FIELDS TO REGISTER A NEW CLIENT (PESP580).";
            status_is_error_ = false;
            return;
        }
        return;
    }

    if (modal_ == ModalType::DateFilterModal) {
        if (ev.code == KeyCode::Escape) {
            modal_ = ModalType::None;
            return;
        }
        if (ev.code == KeyCode::F4 || (ev.ctrl && (ev.ch == 'L' || ev.ch == 'l'))) {
            // Clear all date/group/query filters
            filter_start_input_.clear();
            filter_end_input_.clear();
            filter_group_input_.clear();
            filter_query_input_.clear();
            filter_posted_only_ = false;
            filter_.start_date.clear();
            filter_.end_date.clear();
            filter_.group_filter.clear();
            filter_.search_query.clear();
            filter_.posted_only = false;
            modal_ = ModalType::None;
            refresh_statement();
            status_banner_ = "DATE, BACEN GROUP, AND SEARCH FILTERS CLEARED (SHOWING FULL PERIOD).";
            status_is_error_ = false;
            return;
        }
        if (ev.code == KeyCode::Tab || ev.code == KeyCode::Down) {
            filter_field_idx_ = (filter_field_idx_ + 1) % 5;
            return;
        }
        if (ev.code == KeyCode::ShiftTab || ev.code == KeyCode::Up) {
            filter_field_idx_ = (filter_field_idx_ + 4) % 5;
            return;
        }
        if (ev.code == KeyCode::Enter) {
            auto norm_s = domain::LedgerEngine::normalize_date(filter_start_input_);
            auto norm_e = domain::LedgerEngine::normalize_date(filter_end_input_);
            if (!norm_s) {
                status_banner_ = "INVALID START DATE! USE DD/MM/YYYY OR YYYY-MM-DD.";
                status_is_error_ = true;
                return;
            }
            if (!norm_e) {
                status_banner_ = "INVALID END DATE! USE DD/MM/YYYY OR YYYY-MM-DD.";
                status_is_error_ = true;
                return;
            }
            if (!norm_s->empty() && !norm_e->empty() && *norm_s > *norm_e) {
                status_banner_ = "START DATE CANNOT BE LATER THAN END DATE!";
                status_is_error_ = true;
                return;
            }
            filter_.start_date = *norm_s;
            filter_.end_date = *norm_e;
            filter_.group_filter = filter_group_input_;
            filter_.search_query = filter_query_input_;
            filter_.posted_only = filter_posted_only_;
            modal_ = ModalType::None;
            selected_row_ = 0;
            scroll_offset_ = 0;
            refresh_statement();
            status_banner_ = "STATEMENT FILTERED SUCCESSFULLY. PERIOD OPENING BALANCE RECALCULATED.";
            status_is_error_ = false;
            return;
        }

        if (filter_field_idx_ == 4) {
            if (ev.code == KeyCode::Char && (ev.ch == ' ' || ev.ch == 'x' || ev.ch == 'X')) {
                filter_posted_only_ = !filter_posted_only_;
            }
            return;
        }

        std::string* target = nullptr;
        size_t max_len = 28;
        if (filter_field_idx_ == 0) { target = &filter_start_input_; max_len = 10; }
        else if (filter_field_idx_ == 1) { target = &filter_end_input_; max_len = 10; }
        else if (filter_field_idx_ == 2) { target = &filter_group_input_; max_len = 4; }
        else if (filter_field_idx_ == 3) { target = &filter_query_input_; max_len = 28; }

        if (target) {
            if (ev.code == KeyCode::Backspace && !target->empty()) {
                target->pop_back();
            } else if (ev.code == KeyCode::Char && ev.ch >= 32 && target->size() < max_len) {
                target->push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(ev.ch))));
            }
        }
    }
}

void JMoneyApp::handle_splash_key(const KeyEvent& ev) {
    auto activate_menu_item = [&](int idx) {
        switch (idx) {
            case 0: // [1] GENERAL LEDGER (ULTRA-LEDGER)
                view_ = ViewMode::MainLedger;
                status_banner_ = "ULTRA-LEDGER ACTIVE. USE ARROWS/J/K, [F3] TRANSACTIONS, [F5] STATEMENT BY DATE.";
                status_is_error_ = false;
                break;
            case 1: // [2] NEW TRANSACTION / DEPOSIT / FX (SISBACEN PCAM240)
                view_ = ViewMode::SisbacenForm;
                form_mode_ = FormSubMode::DepositCredit;
                reset_form_fields();
                status_banner_ = "SISBACEN TRANSACTION MODE (DEP100 / PCAM240). USE [F6/F7] TO SWITCH OPERATION.";
                status_is_error_ = false;
                break;
            case 2: // [3] QUERY CLIENT STATEMENT BY DATE
                view_ = ViewMode::MainLedger;
                filter_field_idx_ = 0;
                filter_start_input_ = filter_.start_date.empty() ? "" : domain::LedgerEngine::format_date_br(filter_.start_date);
                filter_end_input_ = filter_.end_date.empty() ? "" : domain::LedgerEngine::format_date_br(filter_.end_date);
                filter_group_input_ = filter_.group_filter;
                filter_query_input_ = filter_.search_query;
                filter_posted_only_ = filter_.posted_only;
                modal_ = ModalType::DateFilterModal;
                status_banner_ = "ENTER START DATE, END DATE, AND BACEN GROUP TO GENERATE STATEMENT.";
                status_is_error_ = false;
                break;
            case 3: // [4] CRT ANALYTICS MONITOR (DATA USAGE & TELEMETRY)
                view_ = ViewMode::TelemetryCrt;
                status_banner_ = "CRT TELEMETRY & CASHFLOW ANALYTICS MONITOR ACTIVE.";
                status_is_error_ = false;
                break;
            case 4: // [5] CLIENT REGISTRATION (SISBACEN PESP580)
                view_ = ViewMode::SisbacenForm;
                form_mode_ = FormSubMode::NewClientAccount;
                reset_form_fields();
                status_banner_ = "CLIENT ACCOUNT REGISTRATION FOR ONBOARDING (PESP580).";
                status_is_error_ = false;
                break;
            default:
                view_ = ViewMode::MainLedger;
                break;
        }
    };

    if (ev.code == KeyCode::Up || ev.code == KeyCode::ShiftTab ||
        (ev.code == KeyCode::Char && (ev.ch == 'k' || ev.ch == 'K'))) {
        splash_menu_idx_ = (splash_menu_idx_ + 4) % 5;
        return;
    }
    if (ev.code == KeyCode::Down || ev.code == KeyCode::Tab ||
        (ev.code == KeyCode::Char && (ev.ch == 'j' || ev.ch == 'J'))) {
        splash_menu_idx_ = (splash_menu_idx_ + 1) % 5;
        return;
    }
    if (ev.code == KeyCode::Home) {
        splash_menu_idx_ = 0;
        return;
    }
    if (ev.code == KeyCode::End) {
        splash_menu_idx_ = 4;
        return;
    }
    if (ev.code == KeyCode::Enter) {
        activate_menu_item(splash_menu_idx_);
        return;
    }

    // Direct number hotkeys [1..5]
    if (ev.code == KeyCode::Char && ev.ch >= '1' && ev.ch <= '5') {
        splash_menu_idx_ = ev.ch - '1';
        activate_menu_item(splash_menu_idx_);
        return;
    }

    // Function key shortcuts from the boot screen
    if (ev.code == KeyCode::F3) {
        activate_menu_item(1);
        return;
    }
    if (ev.code == KeyCode::F5) {
        activate_menu_item(2);
        return;
    }
    if (ev.code == KeyCode::F6) {
        view_ = ViewMode::MainLedger;
        modal_ = ModalType::AccountPickerModal;
        return;
    }
    if (ev.code == KeyCode::Char && (ev.ch == 'b' || ev.ch == 'B')) {
        trigger_bacen_sync_async();
        return;
    }

    // ':' activates Sisbacen bottom command line `=>`
    if (ev.code == KeyCode::Char && ev.ch == ':') {
        command_bar_active_ = true;
        command_bar_input_.clear();
        status_banner_ = "TYPE TRANSACTION CODE (E.G.: PCAM240, PESP580, DEP, WDR, TRF, CRT, QUIT) AND PRESS ENTER.";
        status_is_error_ = false;
        return;
    }

    if (ev.code == KeyCode::Escape || (ev.code == KeyCode::Char && (ev.ch == 'q' || ev.ch == 'Q'))) {
        running_ = false;
        return;
    }
}

void JMoneyApp::handle_ledger_key(const KeyEvent& ev) {
    int count = static_cast<int>(rows_.size());

    if (ev.code == KeyCode::Up || ev.code == KeyCode::WheelUp || (ev.code == KeyCode::Char && (ev.ch == 'k' || ev.ch == 'K'))) {
        if (count > 0) {
            selected_row_ = std::max(0, selected_row_ - 1);
        }
        return;
    }
    if (ev.code == KeyCode::Down || ev.code == KeyCode::WheelDown || (ev.code == KeyCode::Char && (ev.ch == 'j' || ev.ch == 'J'))) {
        if (count > 0) {
            selected_row_ = std::min(count - 1, selected_row_ + 1);
        }
        return;
    }
    if (ev.code == KeyCode::PageUp) {
        if (count > 0) {
            selected_row_ = std::max(0, selected_row_ - 10);
        }
        return;
    }
    if (ev.code == KeyCode::PageDown) {
        if (count > 0) {
            selected_row_ = std::min(count - 1, selected_row_ + 10);
        }
        return;
    }
    if (ev.code == KeyCode::Home || (ev.code == KeyCode::Char && ev.ch == 'g')) {
        selected_row_ = 0;
        return;
    }
    if (ev.code == KeyCode::End || (ev.code == KeyCode::Char && ev.ch == 'G')) {
        if (count > 0) selected_row_ = count - 1;
        return;
    }
    if (ev.code == KeyCode::Left) {
        top_menu_index_ = (top_menu_index_ + 6) % 7;
        const char* menu_hints[] = {
            "MENU [FILE]: PRESS [M] TO SAVE LEDGER AND CRC32 SNAPSHOT TO DISK",
            "MENU [EDIT]: PRESS [M] TO OPEN QUICK-ENTRY MODAL (CLI/FORM)",
            "MENU [VIEW]: PRESS [M] TO TOGGLE CRT SCANLINE EFFECT",
            "MENU [REPORTS]: PRESS [M] TO EXPORT FILTERED STATEMENT TO CSV",
            "MENU [TOOLS]: PRESS [M] TO RUN CRC32 & DOUBLE-ENTRY BATCH AUDIT",
            "MENU [UTILITIES]: PRESS [M] TO TOGGLE NUMBER FORMAT (BR <-> MAINFRAME)",
            "MENU [HELP]: PRESS [M] OR [F1] TO OPEN THE FULL KEYBOARD MANUAL"
        };
        status_banner_ = menu_hints[top_menu_index_];
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::Right) {
        top_menu_index_ = (top_menu_index_ + 1) % 7;
        const char* menu_hints[] = {
            "MENU [FILE]: PRESS [M] TO SAVE LEDGER AND CRC32 SNAPSHOT TO DISK",
            "MENU [EDIT]: PRESS [M] TO OPEN QUICK-ENTRY MODAL (CLI/FORM)",
            "MENU [VIEW]: PRESS [M] TO TOGGLE CRT SCANLINE EFFECT",
            "MENU [REPORTS]: PRESS [M] TO EXPORT FILTERED STATEMENT TO CSV",
            "MENU [TOOLS]: PRESS [M] TO RUN CRC32 & DOUBLE-ENTRY BATCH AUDIT",
            "MENU [UTILITIES]: PRESS [M] TO TOGGLE NUMBER FORMAT (BR <-> MAINFRAME)",
            "MENU [HELP]: PRESS [M] OR [F1] TO OPEN THE FULL KEYBOARD MANUAL"
        };
        status_banner_ = menu_hints[top_menu_index_];
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::Char && (ev.ch == 'm' || ev.ch == 'M')) {
        switch (top_menu_index_) {
            case 0: // FILE
                engine_.save();
                status_banner_ = "FILES SAVED WITH CRC32 INTEGRITY (0x" + std::to_string(engine_.last_crc32()) + ").";
                status_is_error_ = false;
                break;
            case 1: // EDIT
                open_quick_entry_modal('C');
                break;
            case 2: // VIEW
                scanline_enabled_ = !scanline_enabled_;
                status_banner_ = std::string("VIEW // CRT SCANLINES EFFECT: ") + (scanline_enabled_ ? "ON" : "OFF");
                status_is_error_ = false;
                break;
            case 3: { // REPORTS
                std::string err;
                auto csv_path = engine_.data_path().parent_path() / "statement_export.csv";
                if (engine_.export_csv(filter_, csv_path, err)) {
                    status_banner_ = "CSV REPORT GENERATED AT: " + csv_path.generic_string();
                    status_is_error_ = false;
                } else {
                    status_banner_ = err;
                    status_is_error_ = true;
                }
                break;
            }
            case 4: { // TOOLS
                auto audit = engine_.audit_unposted_batch(filter_.account_number);
                std::ostringstream oss;
                oss << "TOOLS AUDIT // CRC32: 0x" << std::hex << std::uppercase << engine_.last_crc32()
                    << std::dec << " | OPEN BATCH: " << audit.unposted_count << " ENTRIES (DIFF: "
                    << domain::LedgerEngine::format_signed_currency(audit.discrepancy_cents, true) << ")";
                status_banner_ = oss.str();
                status_is_error_ = false;
                break;
            }
            case 5: { // UTILITIES
                bool next_br = !domain::LedgerEngine::is_br_number_format();
                domain::LedgerEngine::set_br_number_format(next_br);
                status_banner_ = std::string("UTILITIES // NUMBER FORMAT: ") +
                                 (next_br ? "BR STANDARD (1.234,56)" : "MAINFRAME STANDARD (1,234.56)");
                status_is_error_ = false;
                break;
            }
            case 6: // HELP
                modal_ = ModalType::HelpOverlay;
                break;
            default:
                break;
        }
        return;
    }
    if (ev.code == KeyCode::Char && (ev.ch == 'i' || ev.ch == 'I')) {
        open_quick_entry_modal('C');
        return;
    }
    if (ev.code == KeyCode::Char && (ev.ch == 'x' || ev.ch == 'X')) {
        std::string err;
        auto csv_path = engine_.data_path().parent_path() / "statement_export.csv";
        if (engine_.export_csv(filter_, csv_path, err)) {
            status_banner_ = "STATEMENT EXPORTED TO CSV: " + csv_path.generic_string();
            status_is_error_ = false;
        } else {
            status_banner_ = err;
            status_is_error_ = true;
        }
        return;
    }
    if (ev.code == KeyCode::Char && (ev.ch == 'b' || ev.ch == 'B')) {
        trigger_bacen_sync_async();
        return;
    }

    // [ENTER] Inspect entry details & linked entries
    if (ev.code == KeyCode::Enter) {
        if (!rows_.empty()) {
            modal_ = ModalType::EntryDetailModal;
        }
        return;
    }

    // [F2] Save ledger explicitly
    if (ev.code == KeyCode::F2) {
        if (engine_.save()) {
            status_banner_ = "GENERAL LEDGER FILE SAVED SUCCESSFULLY TO: " + engine_.data_path().string();
            status_is_error_ = false;
        } else {
            open_security_modal("DISK WRITE ERROR", "FAILED TO WRITE GENERAL LEDGER FILE", engine_.data_path().string());
        }
        return;
    }

    // [F3] or Insert or 'd'/'s'/'t'/'n': Open Transaction / Movement screen
    if (ev.code == KeyCode::F3 || ev.code == KeyCode::Insert ||
        (ev.code == KeyCode::Char && (ev.ch == 'd' || ev.ch == 'D'))) {
        view_ = ViewMode::SisbacenForm;
        form_mode_ = FormSubMode::DepositCredit;
        reset_form_fields();
        status_banner_ = "DEPOSIT / CREDIT ENTRY MODE (PRESS F6/F7 TO SWITCH OPERATION).";
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::Char && (ev.ch == 's' || ev.ch == 'S' || ev.ch == 'w' || ev.ch == 'W')) {
        view_ = ViewMode::SisbacenForm;
        form_mode_ = FormSubMode::WithdrawalDebit;
        reset_form_fields();
        status_banner_ = "WITHDRAWAL / DEBIT / PCAM240 ENTRY MODE.";
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::Char && (ev.ch == 't' || ev.ch == 'T')) {
        view_ = ViewMode::SisbacenForm;
        form_mode_ = FormSubMode::TransferTir;
        reset_form_fields();
        status_banner_ = "INTER-ACCOUNT TRANSFER MODE (DOUBLE-ENTRY).";
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::Char && (ev.ch == 'n' || ev.ch == 'N')) {
        view_ = ViewMode::SisbacenForm;
        form_mode_ = FormSubMode::NewClientAccount;
        reset_form_fields();
        status_banner_ = "CLIENT / CHECKING ACCOUNT REGISTRATION MODE (SISBACEN PESP580).";
        status_is_error_ = false;
        return;
    }

    // [F4] or Delete: Delete unposted entry (or trigger Security Lockdown if Posted!)
    if (ev.code == KeyCode::F4 || ev.code == KeyCode::Delete) {
        if (rows_.empty()) return;
        const auto& entry = rows_[static_cast<size_t>(selected_row_)].entry;
        std::string err;
        if (engine_.delete_unposted_entry(entry.id, err)) {
            refresh_statement();
            status_banner_ = "UNPOSTED BATCH ENTRY ID# " + std::to_string(entry.id) + " DELETED.";
            status_is_error_ = false;
        } else {
            open_security_modal(
                "SECURITY CRITICAL // AUDIT VIOLATION",
                err,
                "POSTED RECORDS ARE IMMUTABLE IN THE GENERAL LEDGER!"
            );
        }
        return;
    }

    // [F5] or '/': Filter Statement by Date Range / Group / Query
    if (ev.code == KeyCode::F5 || (ev.code == KeyCode::Char && ev.ch == '/')) {
        filter_field_idx_ = 0;
        filter_start_input_ = filter_.start_date.empty() ? "" : domain::LedgerEngine::format_date_br(filter_.start_date);
        filter_end_input_ = filter_.end_date.empty() ? "" : domain::LedgerEngine::format_date_br(filter_.end_date);
        filter_group_input_ = filter_.group_filter;
        filter_query_input_ = filter_.search_query;
        filter_posted_only_ = filter_.posted_only;
        modal_ = ModalType::DateFilterModal;
        return;
    }

    // [F6] or 'c'/'C': Select Client Account / Consolidated Ledger
    if (ev.code == KeyCode::F6 || (ev.code == KeyCode::Char && (ev.ch == 'c' || ev.ch == 'C'))) {
        picker_idx_ = 0;
        for (size_t i = 0; i < engine_.accounts().size(); ++i) {
            if (engine_.accounts()[i].account_number == filter_.account_number) {
                picker_idx_ = static_cast<int>(i + 1);
                break;
            }
        }
        modal_ = ModalType::AccountPickerModal;
        return;
    }

    // [F7] or 'p'/'P': POST all unposted entries to immutable ledger
    if (ev.code == KeyCode::F7 || (ev.code == KeyCode::Char && (ev.ch == 'p' || ev.ch == 'P'))) {
        size_t posted = 0;
        std::string err;
        if (engine_.post_all_unposted_strict(filter_.account_number, posted, err)) {
            refresh_statement();
            status_banner_ = "POSTED " + std::to_string(posted) + " ENTRY(IES) TO THE IMMUTABLE GENERAL LEDGER!";
            status_is_error_ = false;
        } else {
            auto audit = engine_.audit_unposted_batch(filter_.account_number);
            if (audit.unposted_count == 0) {
                status_banner_ = err;
                status_is_error_ = false;
            } else {
                std::string msg;
                if (engine_.create_balancing_counterpart_entry(filter_.account_number, msg) &&
                    engine_.post_all_unposted_strict(filter_.account_number, posted, err)) {
                    refresh_statement();
                    status_banner_ = "POSTED " + std::to_string(posted) + " ENTRY(IES) TO THE IMMUTABLE GENERAL LEDGER!";
                    status_is_error_ = false;
                } else {
                    open_security_modal("DOUBLE-ENTRY AUDIT VIOLATION", err, "DOUBLE-ENTRY REQUIRES DEBITS == CREDITS IN THE BATCH", true);
                }
            }
        }
        return;
    }

    // ':' activates Sisbacen bottom command line `=>`
    if (ev.code == KeyCode::Char && ev.ch == ':') {
        command_bar_active_ = true;
        command_bar_input_.clear();
        status_banner_ = "TYPE TRANSACTION CODE (E.G.: PCAM240, PESP580, DEP, WDR, TRF, CRT, QUIT) AND PRESS ENTER.";
        status_is_error_ = false;
        return;
    }

    // [ESC] or 'q': Prompt or exit
    if (ev.code == KeyCode::Escape || (ev.code == KeyCode::Char && (ev.ch == 'q' || ev.ch == 'Q'))) {
        running_ = false;
        return;
    }
}

void JMoneyApp::handle_form_key(const KeyEvent& ev) {
    if (ev.code == KeyCode::Escape || ev.code == KeyCode::F3) {
        view_ = ViewMode::MainLedger;
        status_banner_ = "RETURNED TO GENERAL LEDGER (F3=BACK).";
        status_is_error_ = false;
        return;
    }

    // F6 / F7 (or PF7 / PF8 in Sisbacen): Previous / Next Service Tab
    if (ev.code == KeyCode::F6) {
        int prev = (static_cast<int>(form_mode_) + 3) % 4;
        form_mode_ = static_cast<FormSubMode>(prev);
        reset_form_fields();
        status_banner_ = "PREVIOUS SERVICE SELECTED.";
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::F7) {
        int next = (static_cast<int>(form_mode_) + 1) % 4;
        form_mode_ = static_cast<FormSubMode>(next);
        reset_form_fields();
        status_banner_ = "NEXT SERVICE SELECTED.";
        status_is_error_ = false;
        return;
    }

    // F5: Quick account picker while inside form
    if (ev.code == KeyCode::F5) {
        modal_ = ModalType::AccountPickerModal;
        return;
    }

    if (ev.code == KeyCode::Tab || ev.code == KeyCode::Down) {
        form_field_idx_ = (form_field_idx_ + 1) % 6;
        return;
    }
    if (ev.code == KeyCode::ShiftTab || ev.code == KeyCode::Up) {
        form_field_idx_ = (form_field_idx_ + 5) % 6;
        return;
    }

    // F2 or Enter on last field (or Enter anywhere): Confirm / Submit form (ENTRA=SEGUE)
    if (ev.code == KeyCode::F2 || ev.code == KeyCode::Enter) {
        submit_current_form();
        return;
    }

    std::string& field = form_values_[static_cast<size_t>(form_field_idx_)];
    if (ev.code == KeyCode::Backspace) {
        if (!field.empty()) field.pop_back();
        return;
    }
    if (ev.code == KeyCode::Char && ev.ch >= 32 && field.size() < 42) {
        field.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(ev.ch))));
    }
}

void JMoneyApp::submit_current_form() {
    std::string err;

    if (form_mode_ == FormSubMode::DepositCredit) {
        auto cents = domain::LedgerEngine::parse_amount_input(form_values_[2]);
        if (!cents) {
            status_banner_ = "INVALID AMOUNT! ENTER A POSITIVE AMOUNT (E.G.: 1500.00 OR 1500,50).";
            status_is_error_ = true;
            return;
        }
        int64_t new_id = 0;
        if (engine_.record_deposit(
                form_values_[0], form_values_[1], *cents,
                form_values_[5], form_values_[3], form_values_[4], 0, err, &new_id)) {
            filter_.account_number = form_values_[0];
            refresh_statement();
            view_ = ViewMode::MainLedger;
            status_banner_ = "DEPOSIT/CREDIT ID# " + std::to_string(new_id) + " (" +
                             domain::LedgerEngine::format_currency(*cents, true) + ") RECORDED SUCCESSFULLY!";
            status_is_error_ = false;
        } else {
            open_security_modal("BANKING VALIDATION ERROR", err, "CHECK THE CREDIT TRANSACTION FIELDS");
        }
        return;
    }

    if (form_mode_ == FormSubMode::WithdrawalDebit) {
        auto cents = domain::LedgerEngine::parse_amount_input(form_values_[2]);
        if (!cents) {
            status_banner_ = "INVALID AMOUNT! ENTER A POSITIVE AMOUNT (E.G.: 450.00).";
            status_is_error_ = true;
            return;
        }
        // Check if description contains `#1049` or numeric linked ID when group is 46
        int64_t linked_id = 0;
        std::string desc = form_values_[5];
        size_t hash_pos = desc.find('#');
        if (hash_pos != std::string::npos) {
            std::string num_str;
            for (size_t i = hash_pos + 1; i < desc.size() && std::isdigit(static_cast<unsigned char>(desc[i])); ++i) {
                num_str.push_back(desc[i]);
            }
            if (!num_str.empty()) {
                linked_id = std::stoll(num_str);
            }
        }
        int64_t new_id = 0;
        if (engine_.record_withdrawal(
                form_values_[0], form_values_[1], *cents,
                desc, form_values_[3], form_values_[4], linked_id, err, &new_id)) {
            filter_.account_number = form_values_[0];
            refresh_statement();
            view_ = ViewMode::MainLedger;
            status_banner_ = "WITHDRAWAL/DEBIT ID# " + std::to_string(new_id) + " (" +
                             domain::LedgerEngine::format_currency(*cents, true) + ") RECORDED IN GENERAL LEDGER!";
            status_is_error_ = false;
        } else {
            open_security_modal("BACEN REGULATORY BLOCK / PCAM240", err, "BACEN COMMUNIQUE 7.485 - MANDATORY GROUP 46 LINKAGE");
        }
        return;
    }

    if (form_mode_ == FormSubMode::TransferTir) {
        auto cents = domain::LedgerEngine::parse_amount_input(form_values_[3]);
        if (!cents) {
            status_banner_ = "INVALID TRANSFER AMOUNT!";
            status_is_error_ = true;
            return;
        }
        int64_t deb_id = 0;
        int64_t cred_id = 0;
        if (engine_.record_transfer(
                form_values_[0], form_values_[1], form_values_[2], *cents,
                form_values_[5], form_values_[4], "01", err, &deb_id, &cred_id)) {
            refresh_statement();
            view_ = ViewMode::MainLedger;
            status_banner_ = "DOUBLE-ENTRY TRANSFER COMPLETED: DEBIT ID# " +
                             std::to_string(deb_id) + " / CREDIT ID# " + std::to_string(cred_id) + ".";
            status_is_error_ = false;
        } else {
            open_security_modal("INTER-ACCOUNT TRANSFER FAILED", err, "CHECK SOURCE AND DESTINATION ACCOUNTS");
        }
        return;
    }

    if (form_mode_ == FormSubMode::NewClientAccount) {
        int64_t open_cents = 0;
        if (!form_values_[5].empty() && form_values_[5] != "0" && form_values_[5] != "0.00" && form_values_[5] != "0,00") {
            auto parsed = domain::LedgerEngine::parse_amount_input(form_values_[5]);
            if (parsed) open_cents = *parsed;
        }
        domain::ClientAccount acc;
        acc.account_number = form_values_[0];
        acc.agency = form_values_[1];
        acc.name = form_values_[2];
        acc.document = form_values_[3];
        acc.residence = (form_values_[4] == "2" || form_values_[4].find("EXT") != std::string::npos || form_values_[4].find("FOR") != std::string::npos)
                            ? "NON-RESIDENT FOREIGN (PCAM240)"
                            : "RESIDENT (BR)";
        acc.opening_balance_cents = open_cents;
        acc.created_date = domain::LedgerEngine::current_iso_date();
        acc.active = true;

        if (engine_.upsert_account(acc, err)) {
            filter_.account_number = acc.account_number;
            refresh_statement();
            view_ = ViewMode::MainLedger;
            status_banner_ = "PESP580 REGISTRY UPDATED: ACCT " + acc.account_number + " (" + acc.name + ").";
            status_is_error_ = false;
        } else {
            open_security_modal("PESP580 REGISTRATION ERROR", err, "FILL IN ACCOUNT NUMBER AND HOLDER NAME");
        }
    }
}

void JMoneyApp::handle_telemetry_key(const KeyEvent& ev) {
    if (ev.code == KeyCode::Escape || ev.code == KeyCode::F3) {
        view_ = ViewMode::MainLedger;
        status_banner_ = "RETURNED TO GENERAL LEDGER.";
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::Tab || ev.code == KeyCode::Right || ev.code == KeyCode::F7 ||
        (ev.code == KeyCode::Char && (ev.ch == 'l' || ev.ch == 'L'))) {
        telemetry_tab_idx_ = (telemetry_tab_idx_ + 1) % 3;
        status_banner_ = "SWITCHED CRT METRICS & CHARTS TAB.";
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::ShiftTab || ev.code == KeyCode::Left ||
        (ev.code == KeyCode::Char && (ev.ch == 'h' || ev.ch == 'H'))) {
        telemetry_tab_idx_ = (telemetry_tab_idx_ + 2) % 3;
        status_banner_ = "SWITCHED CRT METRICS & CHARTS TAB.";
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::Char && ev.ch >= '1' && ev.ch <= '3') {
        telemetry_tab_idx_ = ev.ch - '1';
        status_banner_ = "TELEMETRY TAB [" + std::string(1, ev.ch) + "] SELECTED.";
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::F5 || (ev.code == KeyCode::Char && ev.ch == '/')) {
        filter_field_idx_ = 0;
        filter_start_input_ = filter_.start_date.empty() ? "" : domain::LedgerEngine::format_date_br(filter_.start_date);
        filter_end_input_ = filter_.end_date.empty() ? "" : domain::LedgerEngine::format_date_br(filter_.end_date);
        filter_group_input_ = filter_.group_filter;
        filter_query_input_ = filter_.search_query;
        filter_posted_only_ = filter_.posted_only;
        modal_ = ModalType::DateFilterModal;
        return;
    }
    if (ev.code == KeyCode::F6 || (ev.code == KeyCode::Char && (ev.ch == 'c' || ev.ch == 'C'))) {
        modal_ = ModalType::AccountPickerModal;
        return;
    }
    if (ev.code == KeyCode::Char && (ev.ch == 'b' || ev.ch == 'B')) {
        trigger_bacen_sync_async();
        return;
    }
    if (ev.code == KeyCode::Char && ev.ch == ':') {
        command_bar_active_ = true;
        command_bar_input_.clear();
        status_banner_ = "TYPE TRANSACTION CODE (E.G.: PCAM240, PESP580, DEP, WDR, TRF, LEDGER, QUIT).";
        status_is_error_ = false;
        return;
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

    if (command_bar_active_) {
        buf.fill_rect(1, h - 2, w - 2, 1, " ", Style{pal.fg_highlight, pal.bg_highlight, true});
        buf.put_text(2, h - 2, "=> " + command_bar_input_ + "_", Style{pal.fg_highlight, pal.bg_highlight, true});
    }

    // Bottom status bar modeled after EXTRA! A - Sisbacen (Images 4 & 5)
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
