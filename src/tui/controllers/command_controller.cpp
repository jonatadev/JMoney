#include "tui/app.hpp"
#include "tui/view_helpers.hpp"

#include <cctype>
#include <iomanip>
#include <sstream>

namespace jmoney::tui {

using internal::to_upper_str;

void JMoneyApp::open_command_bar(std::string_view hint) {
    cmd_bar_.active = true;
    cmd_bar_.input.clear();
    cmd_bar_.history_nav_idx = -1;
    status_banner_ = std::string(hint);
    status_is_error_ = false;
}

void JMoneyApp::handle_command_bar_key(const KeyEvent& ev) {
    if (ev.code == KeyCode::Escape) {
        cmd_bar_.active = false;
        cmd_bar_.input.clear();
        cmd_bar_.history_nav_idx = -1;
        status_banner_ = "COMMAND LINE CANCELLED.";
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::Enter) {
        std::string cmd = cmd_bar_.input;
        cmd_bar_.active = false;
        cmd_bar_.input.clear();
        cmd_bar_.history_nav_idx = -1;
        if (!cmd.empty()) {
            if (cmd_bar_.history.empty() || cmd_bar_.history.back() != cmd) {
                cmd_bar_.history.push_back(cmd);
            }
        }
        execute_command_prompt(cmd);
        return;
    }
    if (ev.code == KeyCode::Up) {
        if (!cmd_bar_.history.empty()) {
            if (cmd_bar_.history_nav_idx < 0) {
                cmd_bar_.history_nav_idx = static_cast<int>(cmd_bar_.history.size()) - 1;
            } else if (cmd_bar_.history_nav_idx > 0) {
                cmd_bar_.history_nav_idx--;
            }
            cmd_bar_.input = cmd_bar_.history[static_cast<size_t>(cmd_bar_.history_nav_idx)];
        }
        return;
    }
    if (ev.code == KeyCode::Down) {
        if (!cmd_bar_.history.empty() && cmd_bar_.history_nav_idx >= 0) {
            cmd_bar_.history_nav_idx++;
            if (cmd_bar_.history_nav_idx >= static_cast<int>(cmd_bar_.history.size())) {
                cmd_bar_.history_nav_idx = -1;
                cmd_bar_.input.clear();
            } else {
                cmd_bar_.input = cmd_bar_.history[static_cast<size_t>(cmd_bar_.history_nav_idx)];
            }
        }
        return;
    }
    if (ev.code == KeyCode::Backspace) {
        if (!cmd_bar_.input.empty()) cmd_bar_.input.pop_back();
        return;
    }
    if (ev.code == KeyCode::Char && ev.ch >= 32 && cmd_bar_.input.size() < 64) {
        cmd_bar_.input.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(ev.ch))));
    }
}

bool JMoneyApp::try_execute_quick_cli_command(std::string_view cmd_raw, std::string_view cmd_upper) {
    // Direct Quick-Entry CLI execution if command has spaces (e.g. `DEB 1042 1200.00 "Rent"`)
    if (!(cmd_upper.starts_with("DEB ") || cmd_upper.starts_with("DEBIT ") || cmd_upper.starts_with("WDR ") ||
          cmd_upper.starts_with("SAQ ") || cmd_upper.starts_with("CRED ") || cmd_upper.starts_with("CREDIT ") ||
          cmd_upper.starts_with("DEP ") || cmd_upper.starts_with("TRF ") || cmd_upper.starts_with("TIR "))) {
        return false;
    }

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
    return true;
}

bool JMoneyApp::try_execute_system_command(std::string_view cmd) {
    if (cmd == "BACEN" || cmd == "SGS" || cmd == "SYNC" || cmd == "API") {
        trigger_bacen_sync_async();
        return true;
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
        return true;
    }
    if (cmd == "TRIAL" || cmd == "BALANCE" || cmd == "BALANCETE") {
        modal_ = ModalType::TrialBalanceModal;
        status_banner_ = "TRIAL BALANCE OPENED. PRESS [X] TO EXPORT CSV OR [ESC] TO CLOSE.";
        status_is_error_ = false;
        return true;
    }
    if (cmd == "QUICK" || cmd == "RAPIDO") {
        open_quick_entry_modal('C');
        return true;
    }
    if (cmd == "SCAN" || cmd == "SCANLINES") {
        scanline_enabled_ = !scanline_enabled_;
        status_banner_ = std::string("CRT SCANLINES EFFECT: ") + (scanline_enabled_ ? "ENABLED [ON]" : "DISABLED [OFF]");
        status_is_error_ = false;
        return true;
    }
    if (cmd == "BR" || cmd == "BRL") {
        domain::LedgerEngine::set_display_usd_mode(false);
        domain::LedgerEngine::set_br_number_format(true);
        status_banner_ = "CURRENCY SET TO BRAZILIAN REAL (R$ 1.234,56).";
        status_is_error_ = false;
        return true;
    }
    if (cmd == "US" || cmd == "USD" || cmd.starts_with("PTAX")) {
        double rate = domain::LedgerEngine::ptax_rate();
        if (cmd.size() > 5 && cmd.starts_with("PTAX ")) {
            try {
                rate = std::stod(std::string(cmd.substr(5)));
            } catch (...) {}
        }
        domain::LedgerEngine::set_display_usd_mode(true, rate);
        std::ostringstream oss;
        oss << "DISPLAY CONVERTED TO US DOLLAR (US$) // PTAX RATE: " << std::fixed << std::setprecision(2)
            << domain::LedgerEngine::ptax_rate();
        status_banner_ = oss.str();
        status_is_error_ = false;
        return true;
    }
    return false;
}

void JMoneyApp::execute_navigation_or_theme_command(const std::string& cmd) {
    if (cmd == "PCAM240" || cmd == "PCAM260" || cmd == "DEP" || cmd == "DEPOSIT") {
        open_sisbacen_form(FormSubMode::DepositCredit, "TRANSACTION " + cmd + " STARTED.");
        if (cmd.starts_with("PCAM")) {
            form_values_[3] = cmd;
            form_values_[4] = "46";
            form_values_[5] = "TIR TYPE 2 (REMITTANCE) - NON-RESIDENT CREDIT";
        }
    } else if (cmd == "WDR" || cmd == "DEBIT" || cmd == "DEB200" || cmd == "SAQ") {
        open_sisbacen_form(FormSubMode::WithdrawalDebit, "WITHDRAWAL / DEBIT TRANSACTION STARTED.");
    } else if (cmd == "TRF" || cmd == "TIR" || cmd == "TRF300" || cmd == "TRANSFER") {
        open_sisbacen_form(FormSubMode::TransferTir, "INTER-ACCOUNT TRANSFER TRANSACTION STARTED.");
    } else if (cmd == "PESP580" || cmd == "REGISTER" || cmd == "CLIENT" || cmd == "ACCOUNT") {
        open_sisbacen_form(FormSubMode::NewClientAccount, "TRANSACTION PESP580 - CLIENT ACCOUNT REGISTRATION.");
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

void JMoneyApp::execute_command_prompt(std::string_view cmd_raw) {
    std::string cmd = to_upper_str(cmd_raw);
    if (cmd.empty()) return;

    if (try_execute_quick_cli_command(cmd_raw, cmd)) return;
    if (try_execute_system_command(cmd)) return;
    execute_navigation_or_theme_command(cmd);
}

} // namespace jmoney::tui
