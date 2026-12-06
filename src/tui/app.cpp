#include "tui/app.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <iomanip>
#include <sstream>

namespace jmoney::tui {

namespace {

std::string to_upper_str(std::string_view sv) {
    std::string out(sv);
    for (char& c : out) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return out;
}

std::string pad_or_trunc(std::string_view sv, size_t width) {
    if (sv.size() >= width) {
        return std::string(sv.substr(0, width));
    }
    std::string out(sv);
    out.append(width - sv.size(), ' ');
    return out;
}

} // namespace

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
            // [0] Conta, [1] Data, [2] Valor, [3] Cod Transacao, [4] Cod Grupo, [5] Historico
            form_values_[0] = default_acc;
            form_values_[1] = today_br;
            form_values_[2] = "";
            form_values_[3] = "DEP100";
            form_values_[4] = "01";
            form_values_[5] = "DEPOSITO EM CONTA CORRENTE";
            break;
        case FormSubMode::WithdrawalDebit:
            // [0] Conta, [1] Data, [2] Valor, [3] Cod Transacao, [4] Cod Grupo (01 ou 46), [5] Historico / ID# Vinculado
            form_values_[0] = default_acc;
            form_values_[1] = today_br;
            form_values_[2] = "";
            form_values_[3] = "DEB200";
            form_values_[4] = "01";
            form_values_[5] = "SAQUE / PAGAMENTO AUTORIZADO";
            break;
        case FormSubMode::TransferTir:
            // [0] Conta Origem, [1] Conta Destino, [2] Data, [3] Valor, [4] Cod Transacao/Grupo, [5] Historico
            form_values_[0] = default_acc;
            form_values_[1] = (engine_.accounts().size() > 1 && engine_.accounts()[0].account_number == default_acc)
                                  ? engine_.accounts()[1].account_number
                                  : default_acc;
            form_values_[2] = today_br;
            form_values_[3] = "";
            form_values_[4] = "TRF300";
            form_values_[5] = "TRANSFERENCIA ENTRE CONTAS / TIR";
            break;
        case FormSubMode::NewClientAccount:
            // [0] Numero Conta, [1] Agencia, [2] Nome/Razao Social, [3] CPF/CNPJ/ROF, [4] Domicilio (1=RESIDENTE, 2=EXTERIOR), [5] Saldo Inicial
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

void JMoneyApp::run() {
    Terminal term;
    ScreenBuffer buf;

    while (running_) {
        auto [w, h] = term.get_size();
        if (buf.width() != w || buf.height() != h) {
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
                case ViewMode::SplashSisbacen: view_label = "TERMINAL PRINCIPAL"; break;
                case ViewMode::MainLedger:     view_label = "LIVRO-RAZAO ULTRA-LEDGER"; break;
                case ViewMode::SisbacenForm:   view_label = "TRANSACAO SISBACEN PCAM240"; break;
                case ViewMode::TelemetryCrt:   view_label = "TELEMETRIA CRT"; break;
            }
            Terminal::set_window_title(std::string("\xF0\x9F\x8F\xA6 JMONEY // ") + view_label + " [v2.10.04]");
        }

        render_to_buffer(buf);
        std::string delta = buf.render_ansi_diff();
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
    quick_desc_ = (quick_type_ == "DEB") ? "SAQUE / DEBITO RAPIDO" : "DEPOSITO / CREDITO RAPIDO";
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
        status_banner_ = "INFORME UM COMANDO CLI NA LINHA 1 OU UM VALOR VALIDO NO CAMPO VALOR (EX: 1200.00)!";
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
        status_banner_ = (quick_type_ == "DEB" ? "DEBITO" : "CREDITO") + std::string(" RAPIDO ID# ") +
                         std::to_string(created_id) + " (" + domain::LedgerEngine::format_currency(*cents, true) + ") REGISTRADO!";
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
        status_banner_ = std::string("EFEITO CRT SCANLINES: ") + (scanline_enabled_ ? "ATIVADO [ON]" : "DESATIVADO [OFF]");
        status_is_error_ = false;
        return;
    }

    // Global Ctrl+B: Toggle Brazilian (1.234,56) vs US/Mainframe (1,234.56) number format
    if (ev.ctrl && (ev.ch == 'B' || ev.ch == 'b')) {
        bool next_fmt = !domain::LedgerEngine::is_br_number_format();
        domain::LedgerEngine::set_br_number_format(next_fmt);
        status_banner_ = std::string("FORMATO NUMERICO MONETARIO: ") +
                         (next_fmt ? "PADRAO BRASILEIRO (1.234,56)" : "PADRAO MAINFRAME (1,234.56)");
        status_is_error_ = false;
        return;
    }

    // Global Ctrl+U: Toggle Currency BRL (R$) vs USD (US$ PTAX)
    if (ev.ctrl && (ev.ch == 'U' || ev.ch == 'u')) {
        bool next_usd = !domain::LedgerEngine::is_display_usd_mode();
        domain::LedgerEngine::set_display_usd_mode(next_usd, domain::LedgerEngine::ptax_rate());
        std::ostringstream oss;
        oss << "MOEDA DE EXIBICAO ALTERADA PARA: "
            << (next_usd ? "DOLAR (US$ // PTAX " : "REAL BRASILEIRO (R$)");
        if (next_usd) {
            oss << std::fixed << std::setprecision(2) << domain::LedgerEngine::ptax_rate() << ")";
        }
        status_banner_ = oss.str();
        status_is_error_ = false;
        return;
    }

    // Global Ctrl+E: Export active statement to CSV (`data/extrato_export.csv`)
    if (ev.ctrl && (ev.ch == 'E' || ev.ch == 'e')) {
        std::string err;
        auto csv_path = engine_.data_path().parent_path() / "extrato_export.csv";
        if (engine_.export_csv(filter_, csv_path, err)) {
            status_banner_ = "EXTRATO EXPORTADO PARA CSV COM SUCESSO: " + csv_path.generic_string();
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
        std::string msg;
        if (engine_.fetch_bacen_live_indicators(msg)) {
            status_banner_ = msg;
            status_is_error_ = false;
        } else {
            status_banner_ = msg;
            status_is_error_ = true;
        }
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
        status_banner_ = "ESTETICA TUI ALTERADA PARA: " + Terminal::get_palette(theme_).name;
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
            status_banner_ = "TELA DE MOVIMENTACAO SISBACEN/PCAM240. DICA: TECLANDO [F8] ATIVA O AZUL SISBACEN!";
        } else {
            status_banner_ = "ALTERNADO MODULO DE VISUALIZACAO ([F10]).";
        }
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::F12) {
        view_ = ViewMode::SplashSisbacen;
        status_banner_ = "RETORNADO AO LOGOTIPO DA REDE SISBACEN / JMONEY (PF12).";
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
        status_banner_ = "LINHA DE COMANDO CANCELADA.";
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

    // Direct Quick-Entry CLI execution if command has spaces (e.g. `DEB 1042 1200.00 "Aluguel"`, `CRED 1042 500`, `TRF 1042 3010 250`)
    if (cmd.starts_with("DEB ") || cmd.starts_with("DEBITO ") || cmd.starts_with("SAQ ") ||
        cmd.starts_with("CRED ") || cmd.starts_with("CREDITO ") || cmd.starts_with("DEP ") ||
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
        std::string msg;
        if (engine_.fetch_bacen_live_indicators(msg)) {
            status_banner_ = msg;
            status_is_error_ = false;
        } else {
            status_banner_ = msg;
            status_is_error_ = true;
        }
        return;
    }
    if (cmd == "CSV" || cmd == "EXPORT") {
        std::string err;
        auto csv_path = engine_.data_path().parent_path() / "extrato_export.csv";
        if (engine_.export_csv(filter_, csv_path, err)) {
            status_banner_ = "EXTRATO EXPORTADO PARA CSV: " + csv_path.generic_string();
            status_is_error_ = false;
        } else {
            status_banner_ = err;
            status_is_error_ = true;
        }
        return;
    }
    if (cmd == "QUICK" || cmd == "RAPIDO") {
        open_quick_entry_modal('C');
        return;
    }
    if (cmd == "SCAN" || cmd == "SCANLINES") {
        scanline_enabled_ = !scanline_enabled_;
        status_banner_ = std::string("EFEITO CRT SCANLINES: ") + (scanline_enabled_ ? "ATIVADO [ON]" : "DESATIVADO [OFF]");
        status_is_error_ = false;
        return;
    }
    if (cmd == "BR" || cmd == "BRL") {
        domain::LedgerEngine::set_display_usd_mode(false);
        domain::LedgerEngine::set_br_number_format(true);
        status_banner_ = "MOEDA CONFIGURADA PARA REAL BRASILEIRO (R$ 1.234,56).";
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
        oss << "EXIBICAO CONVERTIDA EM DOLAR (US$) // TAXA PTAX: " << std::fixed << std::setprecision(2) << domain::LedgerEngine::ptax_rate();
        status_banner_ = oss.str();
        status_is_error_ = false;
        return;
    }

    if (cmd == "PCAM240" || cmd == "PCAM260" || cmd == "DEP" || cmd == "DEPOSITO") {
        view_ = ViewMode::SisbacenForm;
        form_mode_ = FormSubMode::DepositCredit;
        reset_form_fields();
        if (cmd.starts_with("PCAM")) {
            form_values_[3] = cmd;
            form_values_[4] = "46";
            form_values_[5] = "TIR TIPO 2 (REMESSA) - CREDITO C/C EXTERIOR";
        }
        status_banner_ = "TRANSACAO " + cmd + " INICIADA.";
        status_is_error_ = false;
    } else if (cmd == "SAQ" || cmd == "DEBITO" || cmd == "DEB200") {
        view_ = ViewMode::SisbacenForm;
        form_mode_ = FormSubMode::WithdrawalDebit;
        reset_form_fields();
        status_banner_ = "TRANSACAO DE SAQUE / DEBITO INICIADA.";
        status_is_error_ = false;
    } else if (cmd == "TRF" || cmd == "TIR" || cmd == "TRF300") {
        view_ = ViewMode::SisbacenForm;
        form_mode_ = FormSubMode::TransferTir;
        reset_form_fields();
        status_banner_ = "TRANSACAO DE TRANSFERENCIA ENTRE CONTAS INICIADA.";
        status_is_error_ = false;
    } else if (cmd == "PESP580" || cmd == "CADASTRO" || cmd == "CLIENTE") {
        view_ = ViewMode::SisbacenForm;
        form_mode_ = FormSubMode::NewClientAccount;
        reset_form_fields();
        status_banner_ = "TRANSACAO PESP580 - CONFECCAO DE CADASTRO DE CLIENTE.";
        status_is_error_ = false;
    } else if (cmd == "LEDGER" || cmd == "EXTRATO" || cmd == "RAZAO") {
        view_ = ViewMode::MainLedger;
        status_banner_ = "MODULO ULTRA-LEDGER / EXTRATO ATIVO.";
        status_is_error_ = false;
    } else if (cmd == "STATUS" || cmd == "CRT" || cmd == "GRAFICO") {
        view_ = ViewMode::TelemetryCrt;
        status_banner_ = "MONITOR CRT DE TELEMETRIA E FLUXO FINANCEIRO ATIVO.";
        status_is_error_ = false;
    } else if (cmd == "GREEN") {
        theme_ = ThemeId::UltraLedgerGreen;
        status_banner_ = "TEMA ALTERADO: " + Terminal::get_palette(theme_).name;
        status_is_error_ = false;
    } else if (cmd == "BLUE" || cmd == "SISBACEN") {
        theme_ = ThemeId::SisbacenBlue;
        status_banner_ = "TEMA ALTERADO: " + Terminal::get_palette(theme_).name;
        status_is_error_ = false;
    } else if (cmd == "AMBER") {
        theme_ = ThemeId::CyberAmber;
        status_banner_ = "TEMA ALTERADO: " + Terminal::get_palette(theme_).name;
        status_is_error_ = false;
    } else if (cmd == "BLOOMBERG" || cmd == "BBG") {
        theme_ = ThemeId::BloombergTerminal;
        status_banner_ = "TEMA ALTERADO: " + Terminal::get_palette(theme_).name;
        status_is_error_ = false;
    } else if (cmd == "QUIT" || cmd == "EXIT" || cmd == "SAIR") {
        running_ = false;
    } else {
        status_banner_ = "TRANSACAO DESCONHECIDA: '" + cmd + "'. TENTE: PCAM240, PESP580, DEP, SAQ, TRF, EXTRATO, CRT.";
        status_is_error_ = true;
    }
}

void JMoneyApp::handle_modal_key(const KeyEvent& ev) {
    if (modal_ == ModalType::HelpOverlay || modal_ == ModalType::SecurityAlertModal) {
        if (ev.code == KeyCode::Escape || ev.code == KeyCode::Enter || ev.code == KeyCode::F1 ||
            ev.code == KeyCode::F9 || ev.code == KeyCode::Char) {
            modal_ = ModalType::None;
            status_banner_ = "OPERACAO RETOMADA.";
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
        if (ev.code == KeyCode::Char && (ev.ch == 'e' || ev.ch == 'E') && !rows_.empty()) {
            const auto& entry = rows_[static_cast<size_t>(selected_row_)].entry;
            std::string err;
            if (engine_.reverse_posted_entry(entry.id, domain::LedgerEngine::current_iso_date(), err)) {
                modal_ = ModalType::None;
                refresh_statement();
                status_banner_ = "ESTORNO CONTABIL REGISTRADO COM SUCESSO PARA O LANCAMENTO ID# " + std::to_string(entry.id) + ".";
                status_is_error_ = false;
            } else {
                modal_ = ModalType::None;
                open_security_modal("OPERACAO NEGADA PELO RAZAO", err, "VERIFIQUE O STATUS DO LANCAMENTO ANTES DE ESTORNAR");
            }
            return;
        }
        return;
    }

    if (modal_ == ModalType::AccountPickerModal) {
        int total_options = static_cast<int>(engine_.accounts().size()) + 1; // Option 0 = RAZAO CONSOLIDADO (TODAS AS CONTAS)
        if (ev.code == KeyCode::Escape) {
            modal_ = ModalType::None;
            return;
        }
        if (ev.code == KeyCode::Up || (ev.code == KeyCode::Char && (ev.ch == 'k' || ev.ch == 'K'))) {
            picker_idx_ = (picker_idx_ - 1 + total_options) % total_options;
            return;
        }
        if (ev.code == KeyCode::Down || (ev.code == KeyCode::Char && (ev.ch == 'j' || ev.ch == 'J'))) {
            picker_idx_ = (picker_idx_ + 1) % total_options;
            return;
        }
        if (ev.code == KeyCode::Enter) {
            if (picker_idx_ == 0) {
                filter_.account_number.clear();
                status_banner_ = "VISUALIZANDO LIVRO-RAZAO GERAL CONSOLIDADO (TODAS AS CONTAS).";
            } else {
                const auto& acc = engine_.accounts()[static_cast<size_t>(picker_idx_ - 1)];
                filter_.account_number = acc.account_number;
                status_banner_ = "CONTA SELECIONADA: C/C " + acc.account_number + " - " + acc.name;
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
            status_banner_ = "PREENCHA OS CAMPOS PARA CADASTRAR NOVO CLIENTE (PESP580).";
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
            status_banner_ = "FILTROS DE DATA, GRUPO BACEN E BUSCA LIMPOS (EXIBINDO PERIODO COMPLETO).";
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
                status_banner_ = "DATA INICIAL INVALIDA! USE DD/MM/AAAA OU AAAA-MM-DD.";
                status_is_error_ = true;
                return;
            }
            if (!norm_e) {
                status_banner_ = "DATA FINAL INVALIDA! USE DD/MM/AAAA OU AAAA-MM-DD.";
                status_is_error_ = true;
                return;
            }
            if (!norm_s->empty() && !norm_e->empty() && *norm_s > *norm_e) {
                status_banner_ = "DATA INICIAL NAO PODE SER MAIOR QUE A DATA FINAL!";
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
            status_banner_ = "EXTRATO FILTRADO COM SUCESSO. SALDO INICIAL DO PERIODO RECALCULADO.";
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
            case 0: // [1] LIVRO-RAZAO (ULTRA-LEDGER)
                view_ = ViewMode::MainLedger;
                status_banner_ = "LIVRO-RAZAO ULTRA-LEDGER ATIVO. USE SETAS/J/K, [F3] MOVIMENTAR, [F5] EXTRATO POR DATA.";
                status_is_error_ = false;
                break;
            case 1: // [2] NOVA MOVIMENTACAO / DEPOSITO / CAMBIO (SISBACEN PCAM240)
                view_ = ViewMode::SisbacenForm;
                form_mode_ = FormSubMode::DepositCredit;
                reset_form_fields();
                status_banner_ = "MODO TRANSACAO SISBACEN (DEP100 / PCAM240). USE [F6/F7] PARA ALTERNAR OPERACAO.";
                status_is_error_ = false;
                break;
            case 2: // [3] CONSULTAR EXTRATO POR DATA DE CLIENTE
                view_ = ViewMode::MainLedger;
                filter_field_idx_ = 0;
                filter_start_input_ = filter_.start_date.empty() ? "" : domain::LedgerEngine::format_date_br(filter_.start_date);
                filter_end_input_ = filter_.end_date.empty() ? "" : domain::LedgerEngine::format_date_br(filter_.end_date);
                filter_group_input_ = filter_.group_filter;
                filter_query_input_ = filter_.search_query;
                filter_posted_only_ = filter_.posted_only;
                modal_ = ModalType::DateFilterModal;
                status_banner_ = "INFORME A DATA INICIAL, DATA FINAL E GRUPO BACEN PARA GERAR O EXTRATO.";
                status_is_error_ = false;
                break;
            case 3: // [4] MONITOR GRAFICO CRT (DATA USAGE & TELEMETRIA)
                view_ = ViewMode::TelemetryCrt;
                status_banner_ = "MONITOR CRT DE TELEMETRIA E ANALISE DE FLUXO DE CAIXA ATIVO.";
                status_is_error_ = false;
                break;
            case 4: // [5] CADASTRO DE CLIENTES (SISBACEN PESP580)
                view_ = ViewMode::SisbacenForm;
                form_mode_ = FormSubMode::NewClientAccount;
                reset_form_fields();
                status_banner_ = "CONFECCAO DE CADASTRO PARA INICIO DE RELACIONAMENTO (PESP580).";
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
        std::string msg;
        status_is_error_ = !engine_.fetch_bacen_live_indicators(msg);
        status_banner_ = msg;
        return;
    }

    // ':' activates Sisbacen bottom command line `=>`
    if (ev.code == KeyCode::Char && ev.ch == ':') {
        command_bar_active_ = true;
        command_bar_input_.clear();
        status_banner_ = "DIGITE O CODIGO DA TRANSACAO (EX: PCAM240, PESP580, DEP, SAQ, TRF, CRT, QUIT) E TECLE ENTER.";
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

    if (ev.code == KeyCode::Up || (ev.code == KeyCode::Char && (ev.ch == 'k' || ev.ch == 'K'))) {
        if (count > 0) {
            selected_row_ = std::max(0, selected_row_ - 1);
        }
        return;
    }
    if (ev.code == KeyCode::Down || (ev.code == KeyCode::Char && (ev.ch == 'j' || ev.ch == 'J'))) {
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
            "MENU [FILE]: TECLE [M] PARA GRAVAR E EXPORTAR EXTRATO CSV EM DISCO",
            "MENU [EDIT]: TECLE [M] PARA ABRIR MODAL DE LANCAMENTO RAPIDO (CLI/FORM)",
            "MENU [VIEW]: TECLE [M] PARA ALTERNAR TEMA CRT E EFEITO SCANLINE",
            "MENU [REPORTS]: TECLE [M] PARA EXPORTAR RELATORIO CSV DO PERIODO FILTRADO",
            "MENU [TOOLS]: TECLE [M] PARA EXECUTAR AUDITORIA CRC32 & PARTIDAS DOBRADAS",
            "MENU [UTILITIES]: TECLE [M] PARA ALTERNAR MOEDA R$ (BR) <-> US$ (PTAX)",
            "MENU [HELP]: TECLE [M] OU [F1] PARA ABRIR O MANUAL COMPLETO DE ATALHOS"
        };
        status_banner_ = menu_hints[top_menu_index_];
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::Right) {
        top_menu_index_ = (top_menu_index_ + 1) % 7;
        const char* menu_hints[] = {
            "MENU [FILE]: TECLE [M] PARA GRAVAR E EXPORTAR EXTRATO CSV EM DISCO",
            "MENU [EDIT]: TECLE [M] PARA ABRIR MODAL DE LANCAMENTO RAPIDO (CLI/FORM)",
            "MENU [VIEW]: TECLE [M] PARA ALTERNAR TEMA CRT E EFEITO SCANLINE",
            "MENU [REPORTS]: TECLE [M] PARA EXPORTAR RELATORIO CSV DO PERIODO FILTRADO",
            "MENU [TOOLS]: TECLE [M] PARA EXECUTAR AUDITORIA CRC32 & PARTIDAS DOBRADAS",
            "MENU [UTILITIES]: TECLE [M] PARA ALTERNAR MOEDA R$ (BR) <-> US$ (PTAX)",
            "MENU [HELP]: TECLE [M] OU [F1] PARA ABRIR O MANUAL COMPLETO DE ATALHOS"
        };
        status_banner_ = menu_hints[top_menu_index_];
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::Char && (ev.ch == 'm' || ev.ch == 'M')) {
        switch (top_menu_index_) {
            case 0: // FILE
                engine_.save();
                status_banner_ = "ARQUIVOS GRAVADOS COM INTEGRIDADE CRC32 (0x" + std::to_string(engine_.last_crc32()) + ").";
                status_is_error_ = false;
                break;
            case 1: // EDIT
                open_quick_entry_modal('C');
                break;
            case 2: // VIEW
                scanline_enabled_ = !scanline_enabled_;
                status_banner_ = std::string("VIEW // EFEITO CRT SCANLINES: ") + (scanline_enabled_ ? "ON" : "OFF");
                status_is_error_ = false;
                break;
            case 3: { // REPORTS
                std::string err;
                auto csv_path = engine_.data_path().parent_path() / "extrato_export.csv";
                if (engine_.export_csv(filter_, csv_path, err)) {
                    status_banner_ = "RELATORIO CSV GERADO EM: " + csv_path.generic_string();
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
                oss << "AUDITORIA TOOLS // CRC32: 0x" << std::hex << std::uppercase << engine_.last_crc32()
                    << std::dec << " | LOTE ABERTO: " << audit.unposted_count << " LANC. (DIF: "
                    << domain::LedgerEngine::format_signed_currency(audit.discrepancy_cents, true) << ")";
                status_banner_ = oss.str();
                status_is_error_ = false;
                break;
            }
            case 5: { // UTILITIES
                bool next_br = !domain::LedgerEngine::is_br_number_format();
                domain::LedgerEngine::set_br_number_format(next_br);
                status_banner_ = std::string("UTILITIES // SEPARADOR MONETARIO: ") +
                                 (next_br ? "PADRAO BR (1.234,56)" : "PADRAO MAINFRAME (1,234.56)");
                status_is_error_ = false;
                break;
            }
            case 6: // HELP
                modal_ = ModalType::HelpOverlay;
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
        auto csv_path = engine_.data_path().parent_path() / "extrato_export.csv";
        if (engine_.export_csv(filter_, csv_path, err)) {
            status_banner_ = "EXTRATO EXPORTADO PARA CSV: " + csv_path.generic_string();
            status_is_error_ = false;
        } else {
            status_banner_ = err;
            status_is_error_ = true;
        }
        return;
    }
    if (ev.code == KeyCode::Char && (ev.ch == 'b' || ev.ch == 'B')) {
        std::string msg;
        status_is_error_ = !engine_.fetch_bacen_live_indicators(msg);
        status_banner_ = msg;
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
            status_banner_ = "ARQUIVO DO LIVRO-RAZAO GRAVADO COM SUCESSO EM: " + engine_.data_path().string();
            status_is_error_ = false;
        } else {
            open_security_modal("DISK WRITE ERROR", "FALHA AO GRAVAR ARQUIVO DO LIVRO-RAZAO", engine_.data_path().string());
        }
        return;
    }

    // [F3] or Insert or 'd'/'s'/'t'/'n': Open Transaction / Movement screen
    if (ev.code == KeyCode::F3 || ev.code == KeyCode::Insert ||
        (ev.code == KeyCode::Char && (ev.ch == 'd' || ev.ch == 'D'))) {
        view_ = ViewMode::SisbacenForm;
        form_mode_ = FormSubMode::DepositCredit;
        reset_form_fields();
        status_banner_ = "MODO INCLUSAO DE DEPOSITO / CREDITO (TECLE F6/F7 PARA ALTERNAR OPERACAO).";
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::Char && (ev.ch == 's' || ev.ch == 'S')) {
        view_ = ViewMode::SisbacenForm;
        form_mode_ = FormSubMode::WithdrawalDebit;
        reset_form_fields();
        status_banner_ = "MODO INCLUSAO DE SAQUE / DEBITO / PCAM240.";
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::Char && (ev.ch == 't' || ev.ch == 'T')) {
        view_ = ViewMode::SisbacenForm;
        form_mode_ = FormSubMode::TransferTir;
        reset_form_fields();
        status_banner_ = "MODO TRANSFERENCIA ENTRE CONTAS CORRENTES (PARTIDAS DOBRADAS).";
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::Char && (ev.ch == 'n' || ev.ch == 'N')) {
        view_ = ViewMode::SisbacenForm;
        form_mode_ = FormSubMode::NewClientAccount;
        reset_form_fields();
        status_banner_ = "MODO CADASTRO DE CLIENTE / CONTA CORRENTE (SISBACEN PESP580).";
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
            status_banner_ = "LANCAMENTO EM LOTE ID# " + std::to_string(entry.id) + " EXCLUIDO.";
            status_is_error_ = false;
        } else {
            open_security_modal(
                "SECURITY CRITICAL // AUDIT VIOLATION",
                err,
                "REGISTROS EFETIVADOS (POSTED) SAO IMUTAVEIS NO LIVRO-RAZAO!"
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
            status_banner_ = "EFETIVADOS (POSTED) " + std::to_string(posted) + " LANCAMENTO(S) NO LIVRO-RAZAO DEFINITIVO!";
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
                    status_banner_ = "EFETIVADOS (POSTED) " + std::to_string(posted) + " LANCAMENTO(S) NO LIVRO-RAZAO DEFINITIVO!";
                    status_is_error_ = false;
                } else {
                    open_security_modal("DOUBLE-ENTRY AUDIT VIOLATION", err, "PARTIDAS DOBRADAS EXIGEM DEBITOS == CREDITOS NO LOTE", true);
                }
            }
        }
        return;
    }

    // ':' activates Sisbacen bottom command line `=>`
    if (ev.code == KeyCode::Char && ev.ch == ':') {
        command_bar_active_ = true;
        command_bar_input_.clear();
        status_banner_ = "DIGITE O CODIGO DA TRANSACAO (EX: PCAM240, PESP580, DEP, SAQ, TRF, CRT, QUIT) E TECLE ENTER.";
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
        status_banner_ = "RETORNADO AO LIVRO-RAZAO (F3=RETORNA).";
        status_is_error_ = false;
        return;
    }

    // F6 / F7 (or PF7 / PF8 in Sisbacen): Previous / Next Service Tab
    if (ev.code == KeyCode::F6) {
        int prev = (static_cast<int>(form_mode_) + 3) % 4;
        form_mode_ = static_cast<FormSubMode>(prev);
        reset_form_fields();
        status_banner_ = "SERVICO ANTERIOR SELECIONADO.";
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::F7) {
        int next = (static_cast<int>(form_mode_) + 1) % 4;
        form_mode_ = static_cast<FormSubMode>(next);
        reset_form_fields();
        status_banner_ = "PROXIMO SERVICO SELECIONADO.";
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
            status_banner_ = "VALOR INVALIDO! INFORME UM VALOR POSITIVO (EX: 1500.00 OU 1500,50).";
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
            status_banner_ = "DEPOSITO/CREDITO ID# " + std::to_string(new_id) + " (" +
                             domain::LedgerEngine::format_currency(*cents, true) + ") REGISTRADO COM SUCESSO!";
            status_is_error_ = false;
        } else {
            open_security_modal("ERRO DE VALIDACAO BANCARIA", err, "VERIFIQUE OS CAMPOS DA TRANSACAO DE CREDITO");
        }
        return;
    }

    if (form_mode_ == FormSubMode::WithdrawalDebit) {
        auto cents = domain::LedgerEngine::parse_amount_input(form_values_[2]);
        if (!cents) {
            status_banner_ = "VALOR INVALIDO! INFORME UM VALOR POSITIVO (EX: 450.00).";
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
            status_banner_ = "SAQUE/DEBITO ID# " + std::to_string(new_id) + " (" +
                             domain::LedgerEngine::format_currency(*cents, true) + ") REGISTRADO NO LIVRO-RAZAO!";
            status_is_error_ = false;
        } else {
            open_security_modal("BLOQUEIO NORMATIVO BACEN / PCAM240", err, "COMUNICADO BACEN 7.485 - VINCULACAO OBRIGATORIA GRUPO 46");
        }
        return;
    }

    if (form_mode_ == FormSubMode::TransferTir) {
        auto cents = domain::LedgerEngine::parse_amount_input(form_values_[3]);
        if (!cents) {
            status_banner_ = "VALOR DA TRANSFERENCIA INVALIDO!";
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
            status_banner_ = "TRANSFERENCIA PARTIDAS DOBRADAS EFETUADA: DEBITO ID# " +
                             std::to_string(deb_id) + " / CREDITO ID# " + std::to_string(cred_id) + ".";
            status_is_error_ = false;
        } else {
            open_security_modal("FALHA NA TRANSFERENCIA ENTRE CONTAS", err, "VERIFIQUE CONTAS DE ORIGEM E DESTINO");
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
        acc.residence = (form_values_[4] == "2" || form_values_[4].find("EXT") != std::string::npos)
                            ? "DOMICILIADO EXTERIOR (PCAM240)"
                            : "RESIDENTE (BR)";
        acc.opening_balance_cents = open_cents;
        acc.created_date = domain::LedgerEngine::current_iso_date();
        acc.active = true;

        if (engine_.upsert_account(acc, err)) {
            filter_.account_number = acc.account_number;
            refresh_statement();
            view_ = ViewMode::MainLedger;
            status_banner_ = "CADASTRO PESP580 ATUALIZADO: C/C " + acc.account_number + " (" + acc.name + ").";
            status_is_error_ = false;
        } else {
            open_security_modal("ERRO NO CADASTRO PESP580", err, "PREENCHA CONTA E NOME DO TITULAR");
        }
    }
}

void JMoneyApp::handle_telemetry_key(const KeyEvent& ev) {
    if (ev.code == KeyCode::Escape || ev.code == KeyCode::F3) {
        view_ = ViewMode::MainLedger;
        status_banner_ = "RETORNADO AO LIVRO-RAZAO.";
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::Tab || ev.code == KeyCode::Right || ev.code == KeyCode::F7 ||
        (ev.code == KeyCode::Char && (ev.ch == 'l' || ev.ch == 'L'))) {
        telemetry_tab_idx_ = (telemetry_tab_idx_ + 1) % 3;
        status_banner_ = "ALTERNADA ABA DE METRICAS E GRAFICOS CRT.";
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::ShiftTab || ev.code == KeyCode::Left ||
        (ev.code == KeyCode::Char && (ev.ch == 'h' || ev.ch == 'H'))) {
        telemetry_tab_idx_ = (telemetry_tab_idx_ + 2) % 3;
        status_banner_ = "ALTERNADA ABA DE METRICAS E GRAFICOS CRT.";
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::Char && ev.ch >= '1' && ev.ch <= '3') {
        telemetry_tab_idx_ = ev.ch - '1';
        status_banner_ = "ABA DE TELEMETRIA [" + std::string(1, ev.ch) + "] SELECIONADA.";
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
        std::string msg;
        status_is_error_ = !engine_.fetch_bacen_live_indicators(msg);
        status_banner_ = msg;
        return;
    }
    if (ev.code == KeyCode::Char && ev.ch == ':') {
        command_bar_active_ = true;
        command_bar_input_.clear();
        status_banner_ = "DIGITE O CODIGO DA TRANSACAO (EX: PCAM240, PESP580, DEP, SAQ, TRF, LEDGER, QUIT).";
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

void JMoneyApp::render_splash_sisbacen(ScreenBuffer& buf, const ThemePalette& pal) {
    int w = buf.width();
    int h = buf.height();

    Style border_st{pal.fg_primary, pal.bg_primary, false};
    Style dim_st{pal.fg_dim, pal.bg_primary, false};
    Style norm_st{pal.fg_primary, pal.bg_primary, false};
    Style bright_st{pal.fg_bright, pal.bg_primary, true};
    Style accent_st{pal.fg_accent, pal.bg_primary, true};
    Style cred_st{pal.fg_credit, pal.bg_primary, true};
    Style deb_st{pal.fg_debit, pal.bg_primary, true};
    Style sel_st{pal.fg_highlight, pal.bg_highlight, true};

    // Outer double frame
    buf.draw_double_box(0, 0, w, h - 1, border_st, norm_st, true);

    // Row 1: Top System Header Bar
    std::string hdr_left = " JMONEY BANKING MAINFRAME OS v2.10.04 // TERMINAL: NVAS5106 // UPLINK: 9600 BAUD SYNC";
    std::string hdr_right = "[ " + domain::LedgerEngine::format_date_br(domain::LedgerEngine::current_iso_date()) + " ] ";
    buf.put_text(2, 1, hdr_left, bright_st, w - 20);
    buf.put_text_right(w - 3, 1, hdr_right, accent_st);
    buf.draw_hline_double(0, 2, w, border_st, true);

    // 3D ANSI Shadow Logo + Vault Coin Emblem (Option 2)
    static const char* kEmblem[] = {
        "  .═══════.  ",
        " ╔═════════╗ ",
        " ║ ██ $ ██ ║ ",
        " ║ ╚═════╝ ║ ",
        " ╚═════════╝ ",
        "  '═══════'  "
    };

    static const char* kLogo3D[] = {
        "     ██╗███╗   ███╗ ██████╗ ███╗   ██╗███████╗██╗   ██╗",
        "     ██║████╗ ████║██╔═══██╗████╗  ██║██╔════╝╚██╗ ██╔╝",
        "     ██║██╔████╔██║██║   ██║██╔██╗ ██║█████╗   ╚████╔╝ ",
        "██   ██║██║╚██╔╝██║██║   ██║██║╚██╗██║██╔══╝    ╚██╔╝  ",
        "╚█████╔╝██║ ╚═╝ ██║╚██████╔╝██║ ╚████║███████╗   ██║   ",
        " ╚════╝ ╚═╝     ╚═╝ ╚═════╝ ╚═╝  ╚═══╝╚══════╝   ╚═╝   "
    };

    int total_logo_w = 13 + 3 + 56; // 72 cols
    int start_x = std::max(3, (w - total_logo_w) / 2);
    int logo_y = 4;

    for (int i = 0; i < 6; ++i) {
        buf.put_text(start_x, logo_y + i, kEmblem[i], accent_st);
        buf.put_text(start_x + 15, logo_y + i, kLogo3D[i], bright_st);
    }

    std::string subtitle = "═══ BANCO JMONEY S.A. // SISTEMA INTEGRADO DE LIVRO-RAZAO, CONTA CORRENTE E CAMBIO ═══";
    int sub_x = std::max(3, (w - 86) / 2);
    buf.put_text(sub_x, logo_y + 7, subtitle, norm_st, w - 6);

    buf.draw_hline_single(0, logo_y + 8, w, border_st, true);

    // Calculate live Vault & Ledger Telemetry for the Boot Diagnostic Panel
    domain::StatementFilter all_filter{};
    auto [all_rows, all_sum] = engine_.query_statement(all_filter);
    size_t posted_cnt = all_sum.total_entries >= all_sum.unposted_entries
                            ? (all_sum.total_entries - all_sum.unposted_entries)
                            : 0;

    int content_y = logo_y + 9;
    int content_h = std::max(9, h - content_y - 5);
    int left_w = std::max(38, (w - 7) / 2);
    int right_x = 3 + left_w + 1;
    int right_w = std::max(38, w - right_x - 3);

    // Left Box: [ BOOT DIAGNOSTICS & VAULT STATUS ]
    buf.draw_single_box(2, content_y, left_w, content_h, dim_st, norm_st, true);
    buf.put_text(4, content_y, "[ BOOT DIAGNOSTICS & COFRE CENTRAL ]", bright_st);

    buf.put_text(4, content_y + 2, "> KERNEL C++23 DOUBLE-ENTRY ... [OK]", cred_st, left_w - 4);
    buf.put_text(4, content_y + 3, "> BACEN SISBACEN PCAM240/260 .. [ONLINE]", cred_st, left_w - 4);
    buf.put_text(4, content_y + 4, "> ARQUIVO: " + engine_.data_path().string(), norm_st, left_w - 4);
    buf.put_text(4, content_y + 5, "  CONTAS ATIVAS NO CADASTRO ..: " + std::to_string(engine_.accounts().size()), bright_st, left_w - 4);
    buf.put_text(4, content_y + 6, "  LANCAMENTOS EFETIVADOS .....: " + std::to_string(posted_cnt) + " [POSTED]", cred_st, left_w - 4);
    buf.put_text(4, content_y + 7, "  LANCAMENTOS EM LOTE ........: " + std::to_string(all_sum.unposted_entries) + " [UNPOSTED]",
        all_sum.unposted_entries > 0 ? accent_st : norm_st, left_w - 4);
    if (content_h >= 10) {
        buf.put_text(4, content_y + 8, "  PATRIMONIO LIQUIDO CUSTODIA : R$ " +
            domain::LedgerEngine::format_currency(all_sum.closing_balance_cents, false), bright_st, left_w - 4);
    }
    if (content_h >= 11) {
        const auto& bc = engine_.bacen_indicators();
        std::ostringstream bss;
        bss << "  BACEN SGS: USD R$ " << std::fixed << std::setprecision(4) << bc.usd_ptax
            << " | SELIC " << std::setprecision(2) << bc.selic_meta_aa << "% | IPCA " << bc.ipca_mensal << "%"
            << (bc.live_synced ? " [LIVE]" : " [B=SYNC]");
        buf.put_text(4, content_y + 9, bss.str(), bc.live_synced ? cred_st : accent_st, left_w - 4);
    }

    // Right Box: [ MENU RAPIDO KEYBOARD-FIRST ]
    buf.draw_single_box(right_x, content_y, right_w, content_h, border_st, norm_st, true);
    buf.put_text(right_x + 2, content_y, "[ TERMINAL // PARTIDA RAPIDA ]", bright_st);

    static const char* kMenuItems[] = {
        "[1] ACESSAR LIVRO-RAZAO (ULTRA-LEDGER)",
        "[2] NOVA MOVIMENTACAO / DEPOSITO (PCAM240)",
        "[3] CONSULTAR EXTRATO POR DATA DE CLIENTE",
        "[4] MONITOR GRAFICO CRT (DATA USAGE)",
        "[5] CADASTRO DE CLIENTES (SISBACEN PESP580)"
    };

    for (int i = 0; i < 5; ++i) {
        int my = content_y + 2 + i;
        if (my >= content_y + content_h - 1) break;
        bool is_sel = (splash_menu_idx_ == i);
        std::string item_text = std::string(is_sel ? " > " : "   ") + kMenuItems[i];
        item_text = pad_or_trunc(item_text, static_cast<size_t>(std::max(10, right_w - 4)));
        buf.put_text(right_x + 2, my, item_text, is_sel ? sel_st : bright_st);
    }

    if (content_h >= 10) {
        buf.put_text(right_x + 3, content_y + 8, "OPERADOR: " + splash_operador_ + " | TEMA [F8]: " + pal.name.substr(0, 18), accent_st, right_w - 5);
    }

    // Footer Function Bar
    int fk_sep_y = h - 4;
    buf.draw_hline_double(0, fk_sep_y, w, border_st, true);
    std::string fk_bar = "[ENTER]ACESSAR  [1..5]ATALHO  [B]SYNC BACEN API  [F1]HELP  [F6]CONTA  [F8]TEMA  [F9]LOCKDOWN  [:]CMD  [ESC]SAIR";
    buf.put_text(2, fk_sep_y + 1, fk_bar, bright_st, w - 4);

    if (!command_bar_active_) {
        buf.put_text(2, h - 2, "=> " + status_banner_, status_is_error_ ? deb_st : accent_st, w - 4);
    }
    render_sisbacen_status_line(buf, pal, "BOOT-CRT");
}

void JMoneyApp::render_main_ledger(ScreenBuffer& buf, const ThemePalette& pal) {
    int w = buf.width();
    int h = buf.height();

    Style border_st{pal.fg_primary, pal.bg_primary, false};
    Style dim_st{pal.fg_dim, pal.bg_primary, false};
    Style norm_st{pal.fg_primary, pal.bg_primary, false};
    Style bright_st{pal.fg_bright, pal.bg_primary, true};
    Style accent_st{pal.fg_accent, pal.bg_primary, true};
    Style cred_st{pal.fg_credit, pal.bg_primary, true};
    Style deb_st{pal.fg_debit, pal.bg_primary, true};
    Style sel_st{pal.fg_highlight, pal.bg_highlight, true};

    // Outer double frame (Image 1: ULTRA-LEDGER Professional v2.1)
    buf.draw_double_box(0, 0, w, h - 1, border_st, norm_st, true);

    // Row 1: Title Bar
    std::string today_retro = domain::LedgerEngine::format_date_br(domain::LedgerEngine::current_iso_date());
    std::string title_left = " JMONEY ULTRA-LEDGER Professional v2.1 (C) 1988-2026 JMONEY-CORP [V2.10.04]";
    std::string title_right = "[ " + today_retro + " ] ";
    buf.put_text(2, 1, title_left, bright_st, w - 20);
    buf.put_text_right(w - 3, 1, title_right, bright_st);

    // Row 2: Double horizontal separator
    buf.draw_hline_double(0, 2, w, border_st, true);

    // Row 3: Menu Bar (FILE EDIT VIEW REPORTS TOOLS UTILITIES HELP)
    static const char* kMenus[] = {"FILE", "EDIT", "VIEW", "REPORTS", "TOOLS", "UTILITIES", "HELP"};
    int mx = 3;
    for (int i = 0; i < 7; ++i) {
        std::string m_item = std::string(" ") + kMenus[i] + " ";
        buf.put_text(mx, 3, m_item, (i == top_menu_index_) ? sel_st : norm_st);
        mx += static_cast<int>(m_item.size()) + 2;
    }
    buf.put_text_right(w - 4, 3, "[V2.10.04 // KEYBOARD-FIRST]", accent_st);

    // Row 4: Double horizontal separator
    buf.draw_hline_double(0, 4, w, border_st, true);

    // Row 5: PATH / ACCOUNT / FILTER Metadata Bar
    std::string acc_label = "CONSOLIDADO (TODAS AS CONTAS)";
    std::string acc_doc = "CNPJ: 00.000.000/0001-91";
    if (!filter_.account_number.empty()) {
        if (auto acc = engine_.find_account(filter_.account_number)) {
            acc_label = "C/C " + acc->account_number + " (" + acc->name + ")";
            acc_doc = acc->document + " [" + acc->residence.substr(0, 12) + "]";
        }
    }
    std::string bin_path_str = engine_.binary_path().generic_string();
    std::string path_line = "PATH: " + bin_path_str + "   CLIENTE: " + acc_label;
    buf.put_text(3, 5, path_line, norm_st, w - 34);
    buf.put_text_right(w - 4, 5, acc_doc, accent_st);

    // Row 6: Double horizontal separator
    buf.draw_hline_double(0, 6, w, border_st, true);

    // Table Layout Coordinates
    int col_id = 3;
    int col_date = 11;
    int col_tx = 22;
    int col_desc = 31;
    int right_balance = w - 6;
    int right_credit = right_balance - 15;
    int right_debit = right_credit - 15;
    int desc_max_w = std::max(14, right_debit - 14 - col_desc);

    // Row 7: Table Column Headers
    buf.put_text(col_id, 7, "ID#", bright_st);
    buf.put_text(col_date, 7, "DATE", bright_st);
    buf.put_text(col_tx, 7, "TX/GRP", bright_st);
    buf.put_text(col_desc, 7, "DESCRIPTION / HISTORICO", bright_st);
    buf.put_text_right(right_debit, 7, "DEBIT", bright_st);
    buf.put_text_right(right_credit, 7, "CREDIT", bright_st);
    buf.put_text_right(right_balance, 7, "BALANCE", bright_st);

    // Row 8: Column underlines (matching Image 1)
    buf.put_text(col_id, 8, "──────", dim_st);
    buf.put_text(col_date, 8, "──────────", dim_st);
    buf.put_text(col_tx, 8, "────────", dim_st);
    std::string desc_line;
    for (int i = 0; i < desc_max_w; ++i) desc_line.append("\xE2\x94\x80");
    buf.put_text(col_desc, 8, desc_line, dim_st);
    buf.put_text_right(right_debit, 8, "────────────", dim_st);
    buf.put_text_right(right_credit, 8, "────────────", dim_st);
    buf.put_text_right(right_balance, 8, "─────────────", dim_st);

    // Rows 9 .. (h - 9): Ledger Entries List + Right Scrollbar
    int table_top = 9;
    int table_bottom = h - 9;
    int visible_rows = std::max(1, table_bottom - table_top + 1);

    if (selected_row_ < scroll_offset_) {
        scroll_offset_ = selected_row_;
    } else if (selected_row_ >= scroll_offset_ + visible_rows) {
        scroll_offset_ = selected_row_ - visible_rows + 1;
    }

    int total_rows = static_cast<int>(rows_.size());
    if (total_rows == 0) {
        buf.put_text(col_desc, table_top + 2, "[ NENHUM LANCAMENTO ENCONTRADO PARA O PERIODO / FILTRO SELECIONADO ]", accent_st);
        buf.put_text(col_desc, table_top + 4, "Pressione [F5] para alterar o filtro de datas ou [F3] para novo lancamento.", norm_st);
    } else {
        for (int i = 0; i < visible_rows; ++i) {
            int row_idx = scroll_offset_ + i;
            if (row_idx >= total_rows) break;

            int y = table_top + i;
            const auto& row = rows_[static_cast<size_t>(row_idx)];
            const auto& e = row.entry;
            bool is_sel = (row_idx == selected_row_);

            if (is_sel) {
                buf.fill_rect(2, y, w - 6, 1, " ", sel_st);
            }

            Style row_base = is_sel ? sel_st : norm_st;
            Style row_deb = is_sel ? sel_st : (e.debit_cents > 0 ? deb_st : dim_st);
            Style row_cred = is_sel ? sel_st : (e.credit_cents > 0 ? cred_st : dim_st);
            Style row_bal = is_sel ? sel_st : (row.running_balance_cents >= 0 ? bright_st : deb_st);

            std::string prefix = is_sel ? ">" : (e.status == domain::EntryStatus::Unposted ? "*" : " ");
            buf.put_text(col_id - 1, y, prefix + std::to_string(e.id), row_base);
            buf.put_text(col_date, y, domain::LedgerEngine::format_date_br(e.date), row_base);
            buf.put_text(col_tx, y, e.transaction_code.substr(0, 5) + "/" + e.group_code.substr(0, 2), row_base);

            std::string desc_text = e.description;
            if (filter_.account_number.empty()) {
                desc_text = "[" + e.account_number + "] " + desc_text;
            }
            buf.put_text(col_desc, y, desc_text, row_base, desc_max_w);

            buf.put_text_right(right_debit, y, domain::LedgerEngine::format_currency(e.debit_cents, false), row_deb);
            buf.put_text_right(right_credit, y, domain::LedgerEngine::format_currency(e.credit_cents, false), row_cred);
            buf.put_text_right(right_balance, y, domain::LedgerEngine::format_currency(row.running_balance_cents, false), row_bal);
        }
    }

    // Draw vertical retro scrollbar on column `w - 3` (matching Image 1)
    int sb_x = w - 3;
    buf.put_glyph(sb_x, table_top - 1, "\xE2\x96\xB2", bright_st);     // ▲
    buf.put_glyph(sb_x, table_bottom, "\xE2\x96\xBC", bright_st);      // ▼
    int track_h = std::max(1, table_bottom - table_top);
    int thumb_pos = 0;
    if (total_rows > 1) {
        thumb_pos = (selected_row_ * (track_h - 1)) / (total_rows - 1);
    }
    for (int i = 0; i < track_h; ++i) {
        int sy = table_top + i;
        if (i == thumb_pos) {
            buf.put_glyph(sb_x, sy, "\xE2\x96\x88", bright_st); // █
        } else {
            buf.put_glyph(sb_x, sy, "\xE2\x96\x91", dim_st);    // ░
        }
    }

    // Summary section (matching Image 1: [ SUMMARY ])
    int sum_sep_y = h - 8;
    buf.draw_hline_double(0, sum_sep_y, w, border_st, true);

    std::string period_tag = "[ SUMMARY // EXTRATO: ";
    if (filter_.start_date.empty() && filter_.end_date.empty()) {
        period_tag += "PERIODO COMPLETO";
    } else {
        period_tag += (filter_.start_date.empty() ? "INICIO" : domain::LedgerEngine::format_date_br(filter_.start_date)) +
                      " A " +
                      (filter_.end_date.empty() ? "HOJE" : domain::LedgerEngine::format_date_br(filter_.end_date));
    }
    if (!filter_.search_query.empty()) {
        period_tag += " | BUSCA: '" + filter_.search_query + "'";
    }
    period_tag += " ]";
    buf.put_text(3, sum_sep_y + 1, period_tag, bright_st);
    buf.put_text_right(w - 4, sum_sep_y + 1,
        "SALDO ANTERIOR: R$ " + domain::LedgerEngine::format_currency(summary_.opening_balance_cents, false), accent_st);

    // Row sum_sep_y + 2: DEBITS TOT / ENTRIES / STATUS
    buf.put_text(3, sum_sep_y + 2,
        "DEBITS TOT : R$ " + pad_or_trunc(domain::LedgerEngine::format_currency(summary_.total_debits_cents, false), 14), deb_st);
    buf.put_text(36, sum_sep_y + 2,
        "ENTRIES: " + std::to_string(summary_.total_entries), norm_st);
    std::string post_status = (summary_.unposted_entries > 0)
                                  ? ("UNPOSTED (" + std::to_string(summary_.unposted_entries) + " PENDENTES)")
                                  : "POSTED (CONCILIADO)";
    buf.put_text_right(w - 4, sum_sep_y + 2, "STATUS: " + post_status,
        summary_.unposted_entries > 0 ? accent_st : cred_st);

    // Row sum_sep_y + 3: CREDITS TOT / DIFF / SALDO FINAL
    buf.put_text(3, sum_sep_y + 3,
        "CREDITS TOT: R$ " + pad_or_trunc(domain::LedgerEngine::format_currency(summary_.total_credits_cents, false), 14), cred_st);
    buf.put_text(36, sum_sep_y + 3,
        "DIFF   : R$ " + domain::LedgerEngine::format_signed_currency(summary_.net_diff_cents, false),
        summary_.net_diff_cents >= 0 ? cred_st : deb_st);
    buf.put_text_right(w - 4, sum_sep_y + 3,
        "SALDO FINAL: R$ " + domain::LedgerEngine::format_currency(summary_.closing_balance_cents, false), bright_st);

    // Bottom Function Key Bar (matching Image 1)
    int fk_sep_y = h - 4;
    buf.draw_hline_double(0, fk_sep_y, w, border_st, true);

    std::string fk_bar = "[F1]HELP [F2]SAVE [F3]MOVIM [F4]DEL [F5]EXTRATO [F6]CONTA [F7]POST [B]BACEN API [F8]TEMA [F10]CRT [Q]SAIR";
    buf.put_text(2, fk_sep_y + 1, fk_bar, bright_st, w - 4);

    // Status message or command bar on row h - 2 (inside/below frame)
    if (!command_bar_active_) {
        buf.put_text(2, h - 2, "=> " + status_banner_, status_is_error_ ? deb_st : accent_st, w - 4);
    }
    render_sisbacen_status_line(buf, pal, "LEDGER");
}

void JMoneyApp::render_sisbacen_form(ScreenBuffer& buf, const ThemePalette& pal) {
    int w = buf.width();
    int h = buf.height();

    Style border_st{pal.fg_dim, pal.bg_primary, false};
    Style cyan_st{pal.fg_primary, pal.bg_primary, false};
    Style white_st{pal.fg_bright, pal.bg_primary, true};
    Style accent_st{pal.fg_accent, pal.bg_primary, true};
    Style sel_st{pal.fg_highlight, pal.bg_highlight, true};

    buf.draw_double_box(0, 0, w, h - 1, border_st, cyan_st, true);

    // Top 2 lines modeled directly after Image 4 (SISBACEN PESP580 / PCAM240)
    std::string dt_hdr = domain::LedgerEngine::format_date_br(domain::LedgerEngine::current_iso_date()) + " " +
                         domain::LedgerEngine::current_time_str().substr(0, 5);
    buf.put_text(2, 1, "HOMOLOGA DEINF/JMONEY       REMESSA DE INFORMACOES FINANCEIRAS", cyan_st);
    buf.put_text_right(w - 3, 1, dt_hdr, cyan_st);

    std::string tx_title;
    std::string sub_header;
    std::string group_service;
    switch (form_mode_) {
        case FormSubMode::DepositCredit:
            tx_title = "TRANSACAO DEP100/PCAM240  CREDITO EM CONTA CORRENTE / REMESSA - INST.  MCAM262";
            sub_header = "INCLUSAO DE DEPOSITO / INGRESSO";
            group_service = "01.01 Deposito em Conta Corrente / Remessa Internacional (Tipo 2) - CREDITO";
            break;
        case FormSubMode::WithdrawalDebit:
            tx_title = "TRANSACAO DEB200/PCAM240  SAQUE E MOVIMENTACAO A DEBITO / RDE-ROF    CAM262A2";
            sub_header = "INCLUSAO DE SAQUE / DEBITO";
            group_service = "02.01 Saque / Debito em C/C ou Conversao em Investimento (Tipo 1) - DEBITO";
            break;
        case FormSubMode::TransferTir:
            tx_title = "TRANSACAO TRF300/PCAM260  TRANSFERENCIA ENTRE CONTAS (PARTIDAS DOBRADAS)  TIR";
            sub_header = "TRANSFERENCIA INTERNA / TIR";
            group_service = "03.46 Transferencia Internacional em Reais (TIR) / Entre Clientes JMoney";
            break;
        case FormSubMode::NewClientAccount:
            tx_title = "TRANSACAO PESP580   CADASTRO E TARIFAS BANCARIAS - ATUALIZACAO/CONSULTA MESP481D";
            sub_header = "INCLUSAO/ALTERACAO";
            group_service = "11.01 Confeccao de cadastro para inicio de relacionamento - CADASTRO";
            break;
    }

    buf.put_text(2, 2, tx_title, cyan_st, w - 4);

    // Dashed separator line: -------------------INCLUSAO/ALTERACAO-----------------------------------
    std::string dash_line(static_cast<size_t>(w - 4), '-');
    size_t mid = (dash_line.size() > sub_header.size() + 10) ? 18 : 2;
    dash_line.replace(mid, sub_header.size(), sub_header);
    buf.put_text(2, 3, dash_line, cyan_st);

    buf.put_text(3, 4, "CGC/Instituicao: 00.000.000 BANCO JMONEY S.A. (SISTEMA LIVRO-RAZAO)", cyan_st);
    buf.put_text(3, 5, "Grupo/Servico:   MOVIMENTACAO & CADASTRO BANCARIO", cyan_st);
    buf.put_text(5, 6, group_service, white_st, w - 8);
    const auto& bc_form = engine_.bacen_indicators();
    std::ostringstream fx_ref;
    fx_ref << "Unidade: Por lancamento | PTAX BACEN (SGS): USD R$ " << std::fixed << std::setprecision(4) << bc_form.usd_ptax
           << " (" << bc_form.usd_date << ") | EUR R$ " << bc_form.eur_ptax << " | SELIC "
           << std::setprecision(2) << bc_form.selic_meta_aa << "% a.a.";
    buf.put_text(5, 7, fx_ref.str(), cyan_st, w - 8);

    // Service selector tabs
    const char* tab_names[] = {
        "[1] DEPOSITO/CREDITO",
        "[2] SAQUE/DEBITO (PCAM240)",
        "[3] TRANSFERENCIA (TIR)",
        "[4] CADASTRO CLIENTE (PESP580)"
    };
    int tx = 5;
    for (int i = 0; i < 4; ++i) {
        bool is_active_tab = (static_cast<int>(form_mode_) == i);
        std::string t_str = std::string(" ") + tab_names[i] + " ";
        buf.put_text(tx, 9, t_str, is_active_tab ? sel_st : accent_st);
        tx += static_cast<int>(t_str.size()) + 2;
    }

    // Form Fields rendering (Sisbacen underscores + markers (*), (**), (***))
    struct FieldSpec {
        const char* label;
        const char* suffix;
        int width;
    };

    std::vector<FieldSpec> specs;
    if (form_mode_ == FormSubMode::DepositCredit) {
        specs = {
            {"Conta Corrente do Cliente ..:", "(*)   [F5=LISTAR CONTAS]", 14},
            {"Data do Lancamento .........:", "      (DD/MM/AAAA)", 12},
            {"Valor do Deposito (Moeda) ..:", "(**)  (R$ Ex: 1250.00)", 16},
            {"Codigo da Transacao ........:", "      (DEP100 / PCAM240)", 12},
            {"Codigo de Grupo BACEN ......:", "(*)   (01=Caixa, 46=TIR Exterior)", 6},
            {"Historico / Descricao ......:", "      (Razao Contabil)", 38}
        };
    } else if (form_mode_ == FormSubMode::WithdrawalDebit) {
        specs = {
            {"Conta Corrente do Cliente ..:", "(*)   [F5=LISTAR CONTAS]", 14},
            {"Data do Lancamento .........:", "      (DD/MM/AAAA)", 12},
            {"Valor do Debito/Saque ......:", "(**)  (R$ Ex: 450.25)", 16},
            {"Codigo da Transacao ........:", "      (DEB200 / PCAM240 / PESP580)", 12},
            {"Codigo de Grupo BACEN ......:", "(*)   (01=Normal, 46=Exige #ID Tipo 2)", 6},
            {"Historico (Use #ID p/ Grp46):", "(***) (Ex: CONV RDE/ROF #1049)", 38}
        };
    } else if (form_mode_ == FormSubMode::TransferTir) {
        specs = {
            {"Conta Origem (Debito) ......:", "(*)   [F5=LISTAR CONTAS]", 14},
            {"Conta Destino (Credito) ....:", "(*)   (Conta Contrapartida)", 14},
            {"Data da Transferencia ......:", "      (DD/MM/AAAA)", 12},
            {"Valor da Transferencia .....:", "(**)  (R$ Partidas Dobradas)", 16},
            {"Codigo da Transacao ........:", "      (TRF300 / PCAM260)", 12},
            {"Historico / Finalidade .....:", "      (Descricao no Extrato)", 38}
        };
    } else {
        specs = {
            {"Numero da Conta Corrente ...:", "(*)   (Ex: 5020-7)", 14},
            {"Agencia / Dependencia ......:", "      (Ex: 0001)", 10},
            {"Nome / Razao Social ........:", "      (Titular da Conta)", 36},
            {"CPF / CNPJ / RDE-ROF .......:", "      (Documento Oficial)", 22},
            {"Tipo Domicilio (1=BR, 2=EXT):", "(*)   (1-Residente 2-Nao Residente)", 6},
            {"Saldo Inicial Abertura (R$).:", "(**)  (Ex: 1000.00)", 16}
        };
    }

    int fy = 11;
    for (int i = 0; i < static_cast<int>(specs.size()); ++i) {
        bool active = (form_field_idx_ == i);
        buf.put_text(7, fy + i, specs[static_cast<size_t>(i)].label, cyan_st);

        std::string val = form_values_[static_cast<size_t>(i)];
        if (active) val.push_back('_');
        int fw = specs[static_cast<size_t>(i)].width;
        if (static_cast<int>(val.size()) < fw) {
            val.append(static_cast<size_t>(fw - static_cast<int>(val.size())), '_');
        }

        buf.put_text(38, fy + i, val, active ? sel_st : white_st);
        buf.put_text(38 + fw + 2, fy + i, specs[static_cast<size_t>(i)].suffix, cyan_st);
    }

    // Footnotes modeled directly after Image 4 & BCB URL (PCAM240/260 rules)
    int fn_y = h - 9;
    buf.put_text(3, fn_y,     "(*)   Valores para Codigo de Grupo / Domicilio:", cyan_st);
    buf.put_text(3, fn_y + 1, "      01-Movimento Caixa/C.Corrente  46-TIR Conta Nao-Residente (PCAM240)  11-Tarifa PESP580", cyan_st);
    buf.put_text(3, fn_y + 2, "(**)  Valor monetario em Reais (R$) com dois decimais. Ex: 1250.50 ou 1250,50", cyan_st);
    buf.put_text(3, fn_y + 3, "(***) BACEN PCAM240 (Grupo 46): Lancamento de Debito (Tipo 1 - Ingresso) exige informar #ID do Credito (Tipo 2).", accent_st);

    std::string page_dash(static_cast<size_t>(w - 14), '-');
    buf.put_text(2, h - 5, page_dash + " pag.  1", cyan_st);

    buf.put_text(2, h - 4, "ENTRA/F2=CONFIRMA LANCAMENTO      F6=SERV.ANT.      F7=PROX.SERV.      F3/ESC=RETORNA", white_st);
    buf.put_text(2, h - 2, "=> " + status_banner_, status_is_error_ ? Style{pal.fg_debit, pal.bg_primary, true} : accent_st, w - 4);
    render_sisbacen_status_line(buf, pal, "PCAM240");
}

void JMoneyApp::render_telemetry_crt(ScreenBuffer& buf, const ThemePalette& pal) {
    int w = buf.width();
    int h = buf.height();

    Style border_st{pal.fg_primary, pal.bg_primary, true};
    Style norm_st{pal.fg_primary, pal.bg_primary, false};
    Style bright_st{pal.fg_bright, pal.bg_primary, true};
    Style accent_st{pal.fg_accent, pal.bg_primary, true};
    Style deb_st{pal.fg_debit, pal.bg_primary, true};
    Style sel_st{pal.fg_highlight, pal.bg_highlight, true};

    // Outer CRT monitor frame (Image 3 aesthetic)
    buf.draw_double_box(0, 0, w, h - 1, border_st, norm_st, true);

    // Row 1: Top Header + Active Account / Period Filter
    std::string scope = filter_.account_number.empty()
                            ? "CONSOLIDADO (TODAS AS CONTAS)"
                            : ("CONTA C/C " + filter_.account_number);
    buf.put_text(2, 1, " JMONEY CRT ANALYTICS & TELEMETRY ENGINE v2.10.04 // ESCOPO: " + scope, bright_st, w - 4);

    // Row 2: 3 Sub-Tabs for Complete Metrics & Charts
    const char* tabs[] = {
        "[1] OSCILOSCOPIO CRT & FLUXO DIVERGENTE",
        "[2] LIQUIDEZ, SELIC BACEN & HEATMAP MENSAL",
        "[3] AUDITORIA BACEN, API SGS/PTAX & CUSTODIA"
    };
    int tx = 3;
    for (int i = 0; i < 3; ++i) {
        bool act = (telemetry_tab_idx_ == i);
        std::string t_str = std::string(" ") + tabs[i] + " ";
        buf.put_text(tx, 2, t_str, act ? sel_st : accent_st);
        tx += static_cast<int>(t_str.size()) + 2;
    }
    buf.draw_hline_double(0, 3, w, border_st, true);

    int top_y = 4;
    int bot_y = h - 5;

    if (telemetry_tab_idx_ == 0) {
        render_telemetry_tab_oscilloscope(buf, pal, top_y, bot_y);
    } else if (telemetry_tab_idx_ == 1) {
        render_telemetry_tab_liquidity(buf, pal, top_y, bot_y);
    } else {
        render_telemetry_tab_bacen_audit(buf, pal, top_y, bot_y);
    }

    int fk_sep_y = h - 4;
    buf.draw_hline_double(0, fk_sep_y, w, border_st, true);
    buf.put_text(2, fk_sep_y + 1,
        "[1..3/TAB] ABA  [B/CTRL+R] SYNC API BACEN  [F5] FILTRAR DATA  [F6] CONTA  [F8] TEMA  [F10/ESC] RAZAO",
        bright_st, w - 4);

    if (!command_bar_active_) {
        buf.put_text(2, h - 2, "=> " + status_banner_, status_is_error_ ? deb_st : accent_st, w - 4);
    }
    render_sisbacen_status_line(buf, pal, "CRT-MON");
}

void JMoneyApp::render_telemetry_tab_oscilloscope(ScreenBuffer& buf, const ThemePalette& pal, int top_y, int bot_y) {
    int w = buf.width();
    int split_x = w / 2;

    Style border_st{pal.fg_primary, pal.bg_primary, true};
    Style dim_st{pal.fg_dim, pal.bg_primary, false};
    Style norm_st{pal.fg_primary, pal.bg_primary, false};
    Style bright_st{pal.fg_bright, pal.bg_primary, true};
    Style accent_st{pal.fg_accent, pal.bg_primary, true};
    Style cred_st{pal.fg_credit, pal.bg_primary, true};
    Style deb_st{pal.fg_debit, pal.bg_primary, true};

    // Left Section: DIVERGENT CASHFLOW HISTOGRAM BY DATE (Credits █ vs Debits ▓)
    buf.put_text(4, top_y, "DATA USAGE // HISTOGRAMA DIVERGENTE (CREDITO \xE2\x96\x88 vs DEBITO \xE2\x96\x93)", bright_st, split_x - 6);
    buf.draw_hline_single(4, top_y + 1, split_x - 6, border_st, false);

    // Group rows by date to show daily Credits vs Debits
    struct DailyBucket {
        std::string date;
        int64_t cred = 0;
        int64_t deb = 0;
    };
    std::vector<DailyBucket> buckets;
    for (const auto& r : rows_) {
        if (!buckets.empty() && buckets.back().date == r.entry.date) {
            buckets.back().cred += r.entry.credit_cents;
            buckets.back().deb += r.entry.debit_cents;
        } else {
            buckets.push_back(DailyBucket{r.entry.date, r.entry.credit_cents, r.entry.debit_cents});
        }
    }

    int chart_x = 5;
    int chart_y = top_y + 2;
    int chart_w = std::max(20, split_x - 8);
    int chart_h = std::max(6, bot_y - chart_y - 7);

    for (int r = 0; r < chart_h; ++r) {
        for (int c = 1; c < chart_w; ++c) {
            if (r % 3 == 0) buf.put_glyph(chart_x + c, chart_y + r, "\xC2\xB7", dim_st); // ·
        }
        buf.put_glyph(chart_x, chart_y + r, "\xE2\x94\x82", border_st); // │
    }
    buf.draw_hline_single(chart_x, chart_y + chart_h, chart_w, border_st, false);

    int max_buckets = std::max(1, (chart_w - 3) / 6);
    int num_b = std::min(max_buckets, static_cast<int>(buckets.size()));
    int b_start = std::max(0, static_cast<int>(buckets.size()) - num_b);

    int64_t max_daily = 10000;
    for (int i = 0; i < num_b; ++i) {
        const auto& b = buckets[static_cast<size_t>(b_start + i)];
        max_daily = std::max({max_daily, b.cred, b.deb});
    }

    int pitch = std::max(5, (chart_w - 3) / std::max(1, num_b));
    for (int i = 0; i < num_b; ++i) {
        const auto& b = buckets[static_cast<size_t>(b_start + i)];
        int bx = chart_x + 2 + i * pitch;
        if (bx + 3 >= chart_x + chart_w) break;

        if (b.cred > 0) {
            int ch_h = std::clamp(static_cast<int>((b.cred * (chart_h - 1)) / max_daily), 1, chart_h - 1);
            for (int r = 0; r < ch_h; ++r) {
                int by = chart_y + chart_h - 1 - r;
                buf.put_glyph(bx, by, "\xE2\x96\x88", cred_st);
                buf.put_glyph(bx + 1, by, "\xE2\x96\x88", cred_st);
            }
        }
        if (b.deb > 0) {
            int dh_h = std::clamp(static_cast<int>((b.deb * (chart_h - 1)) / max_daily), 1, chart_h - 1);
            for (int r = 0; r < dh_h; ++r) {
                int by = chart_y + chart_h - 1 - r;
                buf.put_glyph(bx + 2, by, "\xE2\x96\x93", deb_st);
                buf.put_glyph(bx + 3, by, "\xE2\x96\x93", deb_st);
            }
        }
        if (b.date.size() >= 10) {
            buf.put_text(bx, chart_y + chart_h + 1, b.date.substr(8, 2) + "/" + b.date.substr(5, 2), norm_st);
        }
    }

    // Bottom-Left: Retro CRT Vector Cursor Arrow + Peak/Drawdown Summary (Image 3)
    int cur_y = chart_y + chart_h + 2;
    if (cur_y + 5 <= bot_y) {
        buf.put_text(6, cur_y,     "|\\", bright_st);
        buf.put_text(6, cur_y + 1, "| \\", bright_st);
        buf.put_text(6, cur_y + 2, "|  \\", bright_st);
        buf.put_text(6, cur_y + 3, "|  _ \\", bright_st);
        buf.put_text(6, cur_y + 4, "|_| \\_\\", bright_st);

        buf.put_text(16, cur_y + 1, "PICO DIARIO MAX : R$ " + domain::LedgerEngine::format_currency(max_daily, false), bright_st);
        buf.put_text(16, cur_y + 2, "SALDO ABERTURA  : R$ " + domain::LedgerEngine::format_currency(summary_.opening_balance_cents, false), norm_st);
        buf.put_text(16, cur_y + 3, "SALDO FECHAMENTO: R$ " + domain::LedgerEngine::format_currency(summary_.closing_balance_cents, false), accent_st);
        buf.put_text(16, cur_y + 4, "RESULTADO LIQ.  : R$ " + domain::LedgerEngine::format_signed_currency(summary_.net_diff_cents, false),
            summary_.net_diff_cents >= 0 ? cred_st : deb_st);
    }

    // Right Section Top: SYSTEM STATUS + ASCII Pie Chart (Image 3)
    int rx = split_x + 2;
    buf.put_text(rx, top_y, "SYSTEM STATUS // PROPORCAO CREDITO vs DEBITO", bright_st, w - rx - 3);
    buf.draw_hline_single(rx, top_y + 1, w - rx - 4, border_st, false);

    double total_vol = static_cast<double>(summary_.total_credits_cents + summary_.total_debits_cents);
    int cred_pct = (total_vol > 0.0) ? static_cast<int>(std::round((summary_.total_credits_cents * 100.0) / total_vol)) : 50;
    int deb_pct = 100 - cred_pct;

    buf.put_text(rx, top_y + 2, "CPU TEMP  : 45\xC2\xB0" "C (CRT SYNC OK)", bright_st);
    buf.put_text(rx, top_y + 3, "VOLUME TOT: R$ " + domain::LedgerEngine::format_currency(summary_.total_credits_cents + summary_.total_debits_cents, false), norm_st);
    buf.put_text(rx, top_y + 4, "CREDITOS  : " + std::to_string(cred_pct) + "% (\xE2\x96\x88\xE2\x96\x88) R$ " + domain::LedgerEngine::format_currency(summary_.total_credits_cents, false), cred_st);
    buf.put_text(rx, top_y + 5, "DEBITOS   : " + std::to_string(deb_pct) + "% (\xE2\x96\x93\xE2\x96\x93) R$ " + domain::LedgerEngine::format_currency(summary_.total_debits_cents, false), deb_st);

    int pie_x = w - 20;
    if (pie_x > rx + 30) {
        static const char* kPie[] = {
            "    \xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x94\x82\xE2\x96\x92\xE2\x96\x92\xE2\x96\x92    ",
            "  \xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x94\x82\xE2\x96\x92\xE2\x96\x92\xE2\x96\x92\xE2\x96\x92\xE2\x96\x92  ",
            " \xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x94\x94\xE2\x94\x80\xE2\x94\x80\xE2\x96\x91\xE2\x96\x91\xE2\x96\x91\xE2\x96\x91 ",
            " \xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x93\xE2\x96\x93\xE2\x96\x93\xE2\x96\x93 ",
            "  \xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x93\xE2\x96\x93  ",
            "    \xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88\xE2\x96\x88    "
        };
        for (int i = 0; i < 6; ++i) {
            buf.put_text(pie_x, top_y + 2 + i, kPie[i], bright_st);
        }
    }

    // Right Section Bottom: OSCILLOSCOPE BALANCE CURVE WITH [MAX], [MIN] AND AVERAGE LINE
    int net_y = top_y + 8;
    buf.put_text(rx, net_y, "NETWORK ACTIVITY // OSCILOSCOPIO DE SALDO ([MAX]/[MIN]/MEDIA)", bright_st, w - rx - 3);
    int gw = w - rx - 5;
    int gh = std::max(4, bot_y - net_y - 2);

    for (int r = 0; r < gh; ++r) {
        buf.put_glyph(rx, net_y + 1 + r, "\xE2\x94\x82", border_st);
    }
    buf.draw_hline_single(rx, net_y + 1 + gh, gw, border_st, false);

    if (!rows_.empty() && gw >= 14) {
        int64_t min_b = rows_.front().running_balance_cents;
        int64_t max_b = min_b;
        int64_t sum_b = 0;
        for (const auto& r : rows_) {
            min_b = std::min(min_b, r.running_balance_cents);
            max_b = std::max(max_b, r.running_balance_cents);
            sum_b += r.running_balance_cents;
        }
        int64_t avg_b = sum_b / static_cast<int64_t>(rows_.size());
        int64_t span = std::max<int64_t>(100, max_b - min_b);

        // Dashed average balance line
        int avg_y = net_y + gh - static_cast<int>(((avg_b - min_b) * (gh - 1)) / span);
        avg_y = std::clamp(avg_y, net_y + 1, net_y + gh);
        for (int c = 1; c < gw - 1; ++c) {
            if (c % 2 == 0) buf.put_glyph(rx + c, avg_y, "-", dim_st);
        }

        int pts = std::min(gw - 4, static_cast<int>(rows_.size()));
        int prev_py = -1;
        int max_px = rx + 2, max_py = net_y + 1;
        int min_px = rx + 2, min_py = net_y + gh;

        for (int i = 0; i < pts; ++i) {
            const auto& r = rows_[static_cast<size_t>((i * static_cast<int>(rows_.size())) / pts)];
            int py = net_y + gh - static_cast<int>(((r.running_balance_cents - min_b) * (gh - 1)) / span);
            py = std::clamp(py, net_y + 1, net_y + gh);
            int px = rx + 2 + i * std::max(1, (gw - 4) / std::max(1, pts));

            if (prev_py != -1 && std::abs(py - prev_py) > 1) {
                int step = (py > prev_py) ? 1 : -1;
                for (int sy = prev_py + step; sy != py; sy += step) {
                    buf.put_glyph(px, sy, "\xE2\x94\x82", dim_st); // │ vertical trace connector
                }
            }
            buf.put_glyph(px, py, "\xE2\x97\x8F", accent_st); // ●
            prev_py = py;

            if (r.running_balance_cents == max_b) { max_px = px; max_py = py; }
            if (r.running_balance_cents == min_b) { min_px = px; min_py = py; }
        }

        buf.put_text(std::min(w - 24, max_px + 1), max_py, "[MAX R$" + domain::LedgerEngine::format_currency(max_b, false) + "]", cred_st);
        if (min_py != max_py) {
            buf.put_text(std::min(w - 24, min_px + 1), min_py, "[MIN R$" + domain::LedgerEngine::format_currency(min_b, false) + "]", deb_st);
        }
        buf.put_text(rx + 2, net_y + gh + 1,
            "MEDIA: R$ " + domain::LedgerEngine::format_currency(avg_b, false) +
            "  |  AMPLITUDE (DRAWDOWN/SPREAD): R$ " + domain::LedgerEngine::format_currency(max_b - min_b, false), norm_st, gw);
    }
}

void JMoneyApp::render_telemetry_tab_liquidity(ScreenBuffer& buf, const ThemePalette& pal, int top_y, int bot_y) {
    int w = buf.width();
    int split_x = w / 2;

    Style border_st{pal.fg_primary, pal.bg_primary, true};
    Style dim_st{pal.fg_dim, pal.bg_primary, false};
    Style norm_st{pal.fg_primary, pal.bg_primary, false};
    Style bright_st{pal.fg_bright, pal.bg_primary, true};
    Style accent_st{pal.fg_accent, pal.bg_primary, true};
    Style cred_st{pal.fg_credit, pal.bg_primary, true};
    Style deb_st{pal.fg_debit, pal.bg_primary, true};

    // Compute Financial & Liquidity KPIs
    size_t cred_count = 0;
    size_t deb_count = 0;
    int64_t sum_running = 0;
    int64_t max_cred = 0;
    int64_t max_deb = 0;
    int day_counts[32] = {0};

    for (const auto& r : rows_) {
        sum_running += r.running_balance_cents;
        if (r.entry.credit_cents > 0) {
            ++cred_count;
            max_cred = std::max(max_cred, r.entry.credit_cents);
        }
        if (r.entry.debit_cents > 0) {
            ++deb_count;
            max_deb = std::max(max_deb, r.entry.debit_cents);
        }
        if (r.entry.date.size() >= 10) {
            try {
                int d = std::stoi(r.entry.date.substr(8, 2));
                if (d >= 1 && d <= 31) day_counts[d]++;
            } catch (...) {}
        }
    }

    int64_t smd_cents = rows_.empty() ? summary_.opening_balance_cents : (sum_running / static_cast<int64_t>(rows_.size()));
    int64_t avg_ticket_cred = cred_count > 0 ? (summary_.total_credits_cents / static_cast<int64_t>(cred_count)) : 0;
    int64_t avg_ticket_deb = deb_count > 0 ? (summary_.total_debits_cents / static_cast<int64_t>(deb_count)) : 0;
    double coverage_ratio = summary_.total_debits_cents > 0
                                ? (static_cast<double>(summary_.total_credits_cents) / static_cast<double>(summary_.total_debits_cents))
                                : (summary_.total_credits_cents > 0 ? 99.99 : 1.00);
    double turnover = smd_cents > 0
                          ? (static_cast<double>(summary_.total_credits_cents + summary_.total_debits_cents) / static_cast<double>(smd_cents))
                          : 0.0;

    std::ostringstream cov_ss, turn_ss;
    cov_ss << std::fixed << std::setprecision(2) << coverage_ratio << "x";
    turn_ss << std::fixed << std::setprecision(2) << turnover << "x";

    // Left Box: Liquidity & Cashflow KPIs
    int panel_h = std::max(10, bot_y - top_y + 1);
    buf.draw_single_box(2, top_y, split_x - 3, panel_h, border_st, norm_st, true);
    buf.put_text(4, top_y, "[ INDICADORES DE LIQUIDEZ E EXTRATO (KPIs) ]", bright_st);

    buf.put_text(4, top_y + 2, "SALDO MEDIO DIARIO (SMD) ....: R$ " + domain::LedgerEngine::format_currency(smd_cents, false), bright_st);
    buf.put_text(4, top_y + 3, "INDICE COBERTURA (CRED/DEB) .: " + cov_ss.str() + (coverage_ratio >= 1.0 ? " [SUPERAVITARIO]" : " [DEFICITARIO]"),
        coverage_ratio >= 1.0 ? cred_st : deb_st);
    buf.put_text(4, top_y + 4, "VELOCIDADE DE GIRO (TURNOVER): " + turn_ss.str() + " DO SALDO MEDIO", accent_st);

    buf.draw_hline_single(3, top_y + 6, split_x - 5, dim_st, false);
    buf.put_text(4, top_y + 7, "TICKET MEDIO CREDITO (" + std::to_string(cred_count) + "x) ..: R$ " + domain::LedgerEngine::format_currency(avg_ticket_cred, false), cred_st);
    buf.put_text(4, top_y + 8, "TICKET MEDIO DEBITO  (" + std::to_string(deb_count) + "x) ..: R$ " + domain::LedgerEngine::format_currency(avg_ticket_deb, false), deb_st);
    buf.put_text(4, top_y + 9, "MAIOR DEPOSITO INDIVIDUAL ...: R$ " + domain::LedgerEngine::format_currency(max_cred, false), cred_st);
    buf.put_text(4, top_y + 10, "MAIOR SAQUE/DEBITO INDIVIDUAL: R$ " + domain::LedgerEngine::format_currency(max_deb, false), deb_st);

    // Visual Gauge Bar for Liquidity Coverage + BACEN SELIC Daily Yield & PTAX Valuation
    if (top_y + 13 < bot_y) {
        const auto& bc = engine_.bacen_indicators();
        double daily_factor = std::pow(1.0 + (bc.selic_meta_aa / 100.0), 1.0 / 252.0) - 1.0;
        int64_t daily_selic_cents = static_cast<int64_t>(std::llround(static_cast<double>(std::max<int64_t>(0, summary_.closing_balance_cents)) * daily_factor));
        int64_t usd_equiv_cents = static_cast<int64_t>(std::llround(static_cast<double>(summary_.closing_balance_cents) / std::max(0.01, bc.usd_ptax)));

        std::ostringstream selic_ss, usd_ss;
        selic_ss << "SELIC META (SGS 432): " << std::fixed << std::setprecision(2) << bc.selic_meta_aa
                 << "% a.a. | REND. DIARIO (252 DU): +R$ " << domain::LedgerEngine::format_currency(daily_selic_cents, false);
        usd_ss << "EQUIV. CAMBIAL PTAX (SGS 1 @ R$ " << std::fixed << std::setprecision(4) << bc.usd_ptax
               << "): US$ " << domain::LedgerEngine::format_currency(usd_equiv_cents, false);

        buf.draw_hline_single(3, top_y + 11, split_x - 5, dim_st, false);
        buf.put_text(4, top_y + 12, selic_ss.str(), cred_st, split_x - 6);
        buf.put_text(4, top_y + 13, usd_ss.str(), accent_st, split_x - 6);
    }

    // Right Box: Calendar Activity Heatmap (Days 01..31) + Conciliation Gauge
    int rx = split_x + 1;
    int rw = w - rx - 3;
    buf.draw_single_box(rx, top_y, rw, panel_h, border_st, norm_st, true);
    buf.put_text(rx + 2, top_y, "[ MAPA DE CALOR (HEATMAP) POR DIA DO MES ]", bright_st);

    buf.put_text(rx + 3, top_y + 2, "DENSIDADE DE MOVIMENTACOES (DIAS 01 A 31):", norm_st);
    for (int row_d = 0; row_d < 5; ++row_d) {
        int hy = top_y + 4 + row_d;
        for (int col_d = 0; col_d < 7; ++col_d) {
            int day = row_d * 7 + col_d + 1;
            if (day > 31) break;
            int cnt = day_counts[day];
            std::string block = "\xE2\x96\x91"; // ░
            Style bst = dim_st;
            if (cnt == 1) { block = "\xE2\x96\x92"; bst = norm_st; }      // ▒
            else if (cnt == 2) { block = "\xE2\x96\x93"; bst = accent_st; } // ▓
            else if (cnt >= 3) { block = "\xE2\x96\x88"; bst = cred_st; }   // █

            char d_buf[16];
            std::snprintf(d_buf, sizeof(d_buf), "%02d:", day);
            int hx = rx + 3 + col_d * 6;
            if (hx + 5 < rx + rw - 1) {
                buf.put_text(hx, hy, d_buf, norm_st);
                buf.put_text(hx + 3, hy, block + block, bst);
            }
        }
    }
    buf.put_text(rx + 3, top_y + 10, "LEGENDA: \xE2\x96\x91\xE2\x96\x91=0   \xE2\x96\x92\xE2\x96\x92=1   \xE2\x96\x93\xE2\x96\x93=2   \xE2\x96\x88\xE2\x96\x88=3+ LANCAMENTOS", accent_st);

    // Conciliation Status (POSTED vs UNPOSTED)
    if (top_y + 14 <= bot_y) {
        buf.draw_hline_single(rx + 1, top_y + 11, rw - 2, dim_st, false);
        size_t posted_n = summary_.total_entries >= summary_.unposted_entries
                              ? (summary_.total_entries - summary_.unposted_entries)
                              : 0;
        int post_pct = summary_.total_entries > 0
                           ? static_cast<int>((posted_n * 100) / summary_.total_entries)
                           : 100;
        buf.put_text(rx + 3, top_y + 12, "TAXA DE CONCILIACAO DO RAZAO (POSTED): " + std::to_string(post_pct) + "%", bright_st);
        buf.put_text(rx + 3, top_y + 13,
            "EFETIVADOS: " + std::to_string(posted_n) + "  |  EM LOTE ABERTO (UNPOSTED): " + std::to_string(summary_.unposted_entries),
            summary_.unposted_entries == 0 ? cred_st : accent_st);
    }
}

void JMoneyApp::render_telemetry_tab_bacen_audit(ScreenBuffer& buf, const ThemePalette& pal, int top_y, int bot_y) {
    int w = buf.width();
    int split_x = w / 2;

    Style border_st{pal.fg_primary, pal.bg_primary, true};
    Style dim_st{pal.fg_dim, pal.bg_primary, false};
    Style norm_st{pal.fg_primary, pal.bg_primary, false};
    Style bright_st{pal.fg_bright, pal.bg_primary, true};
    Style accent_st{pal.fg_accent, pal.bg_primary, true};
    Style cred_st{pal.fg_credit, pal.bg_primary, true};
    Style deb_st{pal.fg_debit, pal.bg_primary, true};

    int panel_h = std::max(10, bot_y - top_y + 1);

    // Compute BACEN Group Breakdown (01, 46, 11), PCAM240 Linkage & Double-Entry Checksum
    int64_t vol_grp01 = 0, vol_grp46 = 0, vol_grp11 = 0;
    int64_t trf_debits = 0, trf_credits = 0;
    size_t tir_tipo2_remessas = 0;
    size_t tir_tipo1_vinculados = 0;

    for (const auto& e : engine_.entries()) {
        int64_t v = e.credit_cents + e.debit_cents;
        if (e.group_code == "46") {
            vol_grp46 += v;
            if (e.credit_cents > 0) ++tir_tipo2_remessas;
            if (e.debit_cents > 0 && e.linked_entry_id > 0) ++tir_tipo1_vinculados;
        } else if (e.group_code == "11") {
            vol_grp11 += v;
        } else {
            vol_grp01 += v;
        }

        if (e.type == domain::EntryType::Transfer) {
            trf_debits += e.debit_cents;
            trf_credits += e.credit_cents;
        }
    }

    int64_t total_grp_vol = std::max<int64_t>(1, vol_grp01 + vol_grp46 + vol_grp11);
    int pct01 = static_cast<int>((vol_grp01 * 100) / total_grp_vol);
    int pct46 = static_cast<int>((vol_grp46 * 100) / total_grp_vol);
    int pct11 = std::max(0, 100 - pct01 - pct46);

    // Left Box: BACEN Group Composition & PCAM240/260 Audit
    buf.draw_single_box(2, top_y, split_x - 3, panel_h, border_st, norm_st, true);
    buf.put_text(4, top_y, "[ COMPOSICAO POR GRUPO BACEN & AUDITORIA PCAM240 ]", bright_st);

    auto draw_bar_row = [&](int y, const char* label, int pct, int64_t vol, const Style& st) {
        buf.put_text(4, y, label, norm_st);
        int bw = 16;
        int fill = std::clamp((pct * bw) / 100, 0, bw);
        std::string b;
        for (int i = 0; i < bw; ++i) b.append(i < fill ? "\xE2\x96\x88" : "\xE2\x96\x91");
        std::ostringstream oss;
        oss << "[" << b << "] " << std::setw(3) << pct << "% R$" << domain::LedgerEngine::format_currency(vol, false);
        buf.put_text(4, y + 1, oss.str(), st, split_x - 7);
    };

    draw_bar_row(top_y + 2, "GRUPO 01 (CAIXA / C.CORRENTE NACIONAL):", pct01, vol_grp01, cred_st);
    draw_bar_row(top_y + 4, "GRUPO 46 (TIR / CAMBIO PCAM240 EXTERIOR):", pct46, vol_grp46, accent_st);
    draw_bar_row(top_y + 6, "GRUPO 11 (TARIFAS BANCARIAS PESP580):", pct11, vol_grp11, deb_st);

    buf.draw_hline_single(3, top_y + 8, split_x - 5, dim_st, false);
    buf.put_text(4, top_y + 9,  "AUDITORIA PARTIDAS DOBRADAS (TRF300):", bright_st);
    int64_t trf_diff = trf_credits - trf_debits;
    buf.put_text(4, top_y + 10, "  CHECKSUM DEBITO vs CREDITO: " +
        std::string(trf_diff == 0 ? "R$ 0.00 [INTEGRIDADE 100% OK]" : "DIVERGENCIA DETECTADA!"),
        trf_diff == 0 ? cred_st : deb_st);

    if (top_y + 13 <= bot_y) {
        const auto& bc = engine_.bacen_indicators();
        buf.draw_hline_single(3, top_y + 11, split_x - 5, dim_st, false);
        std::string api_hdr = std::string("API REST BACEN (API.BCB.GOV.BR) ") +
                              (bc.live_synced ? "[ONLINE SYNC @ " + bc.last_sync_time + "]" : "[CACHE LOCAL - TECLE B P/ SYNC]");
        buf.put_text(4, top_y + 12, api_hdr, bc.live_synced ? cred_st : accent_st, split_x - 6);

        std::ostringstream l1, l2;
        l1 << "  [1] DOLAR PTAX (SGS 1): R$ " << std::fixed << std::setprecision(4) << bc.usd_ptax
           << " (" << bc.usd_date << ") | EURO (21619): R$ " << bc.eur_ptax;
        l2 << "  [2] SELIC META (432)  : " << std::fixed << std::setprecision(2) << bc.selic_meta_aa
           << "% a.a. | [3] IPCA MENSAL (433): " << bc.ipca_mensal << "% (" << bc.ipca_date << ")";
        buf.put_text(4, top_y + 13, l1.str(), bright_st, split_x - 6);
        if (top_y + 14 < bot_y) {
            buf.put_text(4, top_y + 14, l2.str(), accent_st, split_x - 6);
        }
    }

    // Right Box: Client Custody Ranking & Resident vs Non-Resident Exposure
    int rx = split_x + 1;
    int rw = w - rx - 3;
    buf.draw_single_box(rx, top_y, rw, panel_h, border_st, norm_st, true);
    buf.put_text(rx + 2, top_y, "[ RANKING DE CUSTODIA POR CLIENTE (SHARE DO COFRE) ]", bright_st);

    struct AccBal {
        domain::ClientAccount acc;
        int64_t bal = 0;
    };
    std::vector<AccBal> ranking;
    int64_t total_positive_custody = 0;
    int64_t resident_custody = 0;
    int64_t non_resident_custody = 0;

    for (const auto& a : engine_.accounts()) {
        domain::StatementFilter af{};
        af.account_number = a.account_number;
        auto [arows, asum] = engine_.query_statement(af);
        ranking.push_back(AccBal{a, asum.closing_balance_cents});
        if (asum.closing_balance_cents > 0) {
            total_positive_custody += asum.closing_balance_cents;
        }
        if (a.residence.find("EXTERIOR") != std::string::npos) {
            non_resident_custody += asum.closing_balance_cents;
        } else {
            resident_custody += asum.closing_balance_cents;
        }
    }

    std::sort(ranking.begin(), ranking.end(), [](const AccBal& x, const AccBal& y) {
        return x.bal > y.bal;
    });

    int ry = top_y + 2;
    for (size_t i = 0; i < ranking.size() && ry + 1 < top_y + panel_h - 4; ++i) {
        const auto& item = ranking[i];
        int share_pct = (total_positive_custody > 0 && item.bal > 0)
                            ? static_cast<int>((item.bal * 100) / total_positive_custody)
                            : 0;
        std::string title = std::to_string(i + 1) + ". C/C " + item.acc.account_number + " " + item.acc.name.substr(0, 22);
        buf.put_text(rx + 3, ry, title, bright_st, rw - 5);

        int bar_w = 14;
        int fill = std::clamp((share_pct * bar_w) / 100, 0, bar_w);
        std::string b;
        for (int k = 0; k < bar_w; ++k) b.append(k < fill ? "\xE2\x96\x88" : "\xE2\x96\x91");

        std::string line2 = "   [" + b + "] " + std::to_string(share_pct) + "% | R$ " +
                            domain::LedgerEngine::format_currency(item.bal, false);
        buf.put_text(rx + 3, ry + 1, line2, item.bal >= 0 ? cred_st : deb_st, rw - 5);
        ry += 2;
    }

    if (top_y + panel_h - 3 > ry) {
        int exp_y = top_y + panel_h - 3;
        buf.draw_hline_single(rx + 1, exp_y - 1, rw - 2, dim_st, false);
        buf.put_text(rx + 3, exp_y,
            "CUSTODIA RESIDENTE (BR)     : R$ " + domain::LedgerEngine::format_currency(resident_custody, false), norm_st, rw - 5);
        buf.put_text(rx + 3, exp_y + 1,
            "CUSTODIA EXTERIOR (PCAM240) : R$ " + domain::LedgerEngine::format_currency(non_resident_custody, false), accent_st, rw - 5);
    }
}

void JMoneyApp::render_active_modal(ScreenBuffer& buf, const ThemePalette& pal) {
    int w = buf.width();
    int h = buf.height();

    // 1. Cyber-Amber Security Alert Modal (Exact homage to Image 2!)
    if (modal_ == ModalType::SecurityAlertModal) {
        int mw = std::min(72, w - 6);
        int mh = 15;
        int mx = (w - mw) / 2;
        int my = (h - mh) / 2;

        Style m_fill{pal.modal_fg, pal.modal_bg, false};
        Style m_bold{pal.modal_fg, pal.modal_bg, true};
        buf.draw_ascii_box(mx, my, mw, mh, m_bold, m_fill, true);

        std::string hdr = "| !!!!!!!!!!!!!!!!!!! " + alert_title_ + " !!!!!!!!!!!!!!!!!!! |";
        buf.put_text(mx + 2, my + 1, hdr, m_bold, mw - 4);

        buf.put_text(mx + 3, my + 3, alert_line1_, m_bold, mw - 6);
        buf.put_text(mx + 3, my + 4, "TRACING LEDGER INTEGRITY SIGNAL... DONE.", m_fill, mw - 6);
        buf.put_text(mx + 3, my + 5, "LOCATION: JMONEY CORE ENGINE (PROXY LAYER 4)", m_fill, mw - 6);

        buf.put_text(mx + 3, my + 7, alert_line2_, m_bold, mw - 6);
        buf.put_text(mx + 3, my + 8, "[ EMERGENCY AUDIT LOCKDOWN: ACTIVE ]", m_bold, mw - 6);

        buf.put_text(mx + 3, my + 10, "COUNTERMEASURES:", m_bold);
        buf.put_text(mx + 3, my + 11, "> ROLLING BACK UNAUTHORIZED MUTATION... [OK]", m_fill, mw - 6);
        buf.put_text(mx + 3, my + 12, "> PRESERVING DOUBLE-ENTRY CHECKSUM...   [VERIFIED]", m_fill, mw - 6);

        buf.put_text(mx + (mw - 26) / 2, my + 13, "[ PRESS ANY KEY TO ABORT ]", m_bold);
        return;
    }

    // 2. Date, Group & Search Statement Filter Modal ([F5])
    if (modal_ == ModalType::DateFilterModal) {
        int mw = std::min(76, w - 6);
        int mh = 17;
        int mx = (w - mw) / 2;
        int my = (h - mh) / 2;

        Style box_st{pal.fg_bright, pal.bg_panel, true};
        Style txt_st{pal.fg_primary, pal.bg_panel, false};
        Style sel_st{pal.fg_highlight, pal.bg_highlight, true};

        buf.draw_double_box(mx, my, mw, mh, box_st, txt_st, true);
        buf.put_text(mx + 3, my + 1, "[F5] CONSULTA DE EXTRATO POR PERIODO, GRUPO BACEN E BUSCA NO RAZAO", box_st);
        buf.draw_hline_single(mx, my + 2, mw, box_st, true);

        auto draw_f = [&](int idx, int y, const char* lbl, const std::string& val, const char* hint) {
            bool act = (filter_field_idx_ == idx);
            buf.put_text(mx + 3, y, lbl, txt_st);
            std::string v = val + (act ? "_" : "");
            v = pad_or_trunc(v, 18);
            buf.put_text(mx + 30, y, v, act ? sel_st : box_st);
            buf.put_text(mx + 50, y, hint, txt_st);
        };

        draw_f(0, my + 4,  "Data Inicial (Inicio) ...:", filter_start_input_, "(DD/MM/AAAA ou vazio)");
        draw_f(1, my + 6,  "Data Final (Termino) ....:", filter_end_input_, "(DD/MM/AAAA ou vazio)");
        draw_f(2, my + 8,  "Grupo BACEN / C.Custo ...:", filter_group_input_, "(01=Caixa, 46=TIR, 11=Tarifa)");
        draw_f(3, my + 10, "Filtro Texto / Codigo ...:", filter_query_input_, "(Ex: PCAM240, RENT)");

        bool act4 = (filter_field_idx_ == 4);
        buf.put_text(mx + 3, my + 12, "Somente Efetivados ......:", txt_st);
        std::string chk = filter_posted_only_ ? "[X] POSTED ONLY" : "[ ] TODOS (INCLUI LOTE)";
        buf.put_text(mx + 30, my + 12, chk, act4 ? sel_st : box_st);

        buf.draw_hline_single(mx, my + 14, mw, box_st, true);
        buf.put_text(mx + 3, my + 15, "[ENTER] APLICAR EXTRATO    [F4] LIMPAR FILTROS    [ESC] CANCELAR", box_st);
        return;
    }

    // 2b. Quick-Entry Floating Modal ([Ctrl+N] or [I] or `:QUICK`)
    if (modal_ == ModalType::QuickEntryModal) {
        int mw = std::min(78, w - 6);
        int mh = 18;
        int mx = (w - mw) / 2;
        int my = (h - mh) / 2;

        Style box_st{pal.fg_bright, pal.bg_panel, true};
        Style txt_st{pal.fg_primary, pal.bg_panel, false};
        Style sel_st{pal.fg_highlight, pal.bg_highlight, true};

        buf.draw_double_box(mx, my, mw, mh, box_st, txt_st, true);
        buf.put_text(mx + 3, my + 1, "[I / CTRL+N] LANCAMENTO RAPIDO EM TEMPO REAL (CLI OU FORMULARIO)", box_st);
        buf.draw_hline_single(mx, my + 2, mw, box_st, true);

        auto draw_qf = [&](int idx, int y, const char* lbl, const std::string& val, size_t fwidth, const char* hint) {
            bool act = (quick_field_idx_ == idx);
            buf.put_text(mx + 3, y, lbl, txt_st);
            std::string v = val + (act ? "_" : "");
            v = pad_or_trunc(v, fwidth);
            buf.put_text(mx + 29, y, v, act ? sel_st : box_st);
            if (hint && hint[0] != '\0') {
                buf.put_text(mx + 30 + static_cast<int>(fwidth), y, hint, txt_st);
            }
        };

        draw_qf(0, my + 4, "Comando CLI Direto ......:", quick_prompt_line_, 42, "");
        buf.put_text(mx + 5, my + 5, "Ex: DEB 1042 1200.00 \"ALUGUEL\"  ou  TRF 1042 3010 500.00 \"PIX\"", txt_st);

        bool act_t = (quick_field_idx_ == 1);
        buf.put_text(mx + 3, my + 7, "Operacao (Espaco alterna):", txt_st);
        std::string t_str = (quick_type_ == "DEB") ? "[ DEBITO / SAQUE (DEB200) ]" : "[ CREDITO / DEPOSITO (DEP100) ]";
        buf.put_text(mx + 29, my + 7, t_str, act_t ? sel_st : box_st);

        draw_qf(2, my + 9,  "Conta Corrente ..........:", quick_account_, 14, "(Ex: 1042-0, 2400-8)");
        draw_qf(3, my + 10, "Valor Monetario .........:", quick_amount_, 14, "(Ex: 1500.00 ou 1500,50)");
        draw_qf(4, my + 11, "Grupo BACEN .............:", quick_group_, 6, "(01=Caixa, 46=TIR, 11=Tarifa)");
        draw_qf(5, my + 12, "Historico ...............:", quick_desc_, 36, "");

        bool act_cp = (quick_field_idx_ == 6);
        buf.put_text(mx + 3, my + 14, "Contrapartida 0001-X ....:", txt_st);
        std::string cp_str = quick_auto_counterpart_ ? "[X] AUTO-EQUILIBRAR LOTE (PARTIDAS DOBRADAS)" : "[ ] MANTER LOTE ABERTO";
        buf.put_text(mx + 29, my + 14, cp_str, act_cp ? sel_st : box_st);

        buf.draw_hline_single(mx, my + 15, mw, box_st, true);
        buf.put_text(mx + 3, my + 16, "[ENTER/F2] EXECUTAR LANCAMENTO       [TAB/SETAS] NAVEGAR       [ESC] FECHAR", box_st);
        return;
    }

    // 3. Client Account Picker Modal ([F6])
    if (modal_ == ModalType::AccountPickerModal) {
        int mw = std::min(78, w - 6);
        int mh = std::min(18, h - 4);
        int mx = (w - mw) / 2;
        int my = (h - mh) / 2;

        Style box_st{pal.fg_bright, pal.bg_panel, true};
        Style txt_st{pal.fg_primary, pal.bg_panel, false};
        Style sel_st{pal.fg_highlight, pal.bg_highlight, true};

        buf.draw_double_box(mx, my, mw, mh, box_st, txt_st, true);
        buf.put_text(mx + 3, my + 1, "[F6] SELECIONAR CONTA CORRENTE DE CLIENTE OU RAZAO GERAL", box_st);
        buf.draw_hline_single(mx, my + 2, mw, box_st, true);

        bool sel0 = (picker_idx_ == 0);
        buf.put_text(mx + 3, my + 3,
            pad_or_trunc(" [0] * LIVRO-RAZAO CONSOLIDADO (TODAS AS CONTAS DO BANCO JMONEY)", static_cast<size_t>(mw - 6)),
            sel0 ? sel_st : box_st);

        const auto& accs = engine_.accounts();
        for (size_t i = 0; i < accs.size() && static_cast<int>(i) + 5 < mh - 2; ++i) {
            bool is_sel = (picker_idx_ == static_cast<int>(i + 1));
            const auto& a = accs[i];
            std::string line = " [" + std::to_string(i + 1) + "] C/C " + pad_or_trunc(a.account_number, 8) +
                               " | " + pad_or_trunc(a.name, 30) + " | " + a.residence.substr(0, 18);
            buf.put_text(mx + 3, my + 4 + static_cast<int>(i),
                pad_or_trunc(line, static_cast<size_t>(mw - 6)), is_sel ? sel_st : txt_st);
        }

        buf.draw_hline_single(mx, mh + my - 3, mw, box_st, true);
        buf.put_text(mx + 3, mh + my - 2, "[ENTER] SELECIONAR CONTA   [F3/N] CADASTRAR NOVO CLIENTE   [ESC] FECHAR", box_st);
        return;
    }

    // 4. Entry Detail & Audit / Reversal Modal ([ENTER])
    if (modal_ == ModalType::EntryDetailModal && !rows_.empty()) {
        const auto& row = rows_[static_cast<size_t>(selected_row_)];
        const auto& e = row.entry;

        int mw = std::min(76, w - 6);
        int mh = 16;
        int mx = (w - mw) / 2;
        int my = (h - mh) / 2;

        Style box_st{pal.fg_bright, pal.bg_panel, true};
        Style txt_st{pal.fg_primary, pal.bg_panel, false};

        buf.draw_double_box(mx, my, mw, mh, box_st, txt_st, true);
        buf.put_text(mx + 3, my + 1, "INSPECAO AUDITORIA DE LANCAMENTO CONTABIL // ID# " + std::to_string(e.id), box_st);
        buf.draw_hline_single(mx, my + 2, mw, box_st, true);

        buf.put_text(mx + 3, my + 3, "DATA / HORA ......: " + domain::LedgerEngine::format_date_br(e.date) + " AS " + e.time, txt_st);
        buf.put_text(mx + 3, my + 4, "CONTA CORRENTE ...: " + e.account_number +
            (e.counterpart_account.empty() ? "" : ("  <-> CONTRAPARTIDA: " + e.counterpart_account)), box_st);
        buf.put_text(mx + 3, my + 5, "TRANSACAO / GRUPO : " + e.transaction_code + " / GRUPO BACEN " + e.group_code, txt_st);
        buf.put_text(mx + 3, my + 6, "HISTORICO ........: " + e.description, box_st, mw - 6);
        buf.put_text(mx + 3, my + 8, "VALOR A DEBITO ...: R$ " + domain::LedgerEngine::format_currency(e.debit_cents, false), txt_st);
        buf.put_text(mx + 3, my + 9, "VALOR A CREDITO ..: R$ " + domain::LedgerEngine::format_currency(e.credit_cents, false), txt_st);
        buf.put_text(mx + 3, my + 10, "SALDO APOS LANC. .: R$ " + domain::LedgerEngine::format_currency(row.running_balance_cents, false), box_st);
        buf.put_text(mx + 3, my + 11, "VINCULO (PCAM240) : " + (e.linked_entry_id > 0 ? ("VINCULADO AO LANCAMENTO ID# " + std::to_string(e.linked_entry_id)) : "NENHUM"), txt_st);
        buf.put_text(mx + 3, my + 12, "STATUS NO RAZAO ..: " + std::string(e.status == domain::EntryStatus::Posted ? "POSTED (EFETIVADO / IMUTAVEL)" : "UNPOSTED (EM LOTE ABERTO)"), box_st);

        buf.draw_hline_single(mx, my + 13, mw, box_st, true);
        buf.put_text(mx + 3, my + 14, "[E] GERAR LANCAMENTO DE ESTORNO (CONTRAPARTIDA)    [ENTER/ESC] FECHAR", box_st);
        return;
    }

    // 5. Help Overlay Modal ([F1])
    if (modal_ == ModalType::HelpOverlay) {
        int mw = std::min(80, w - 4);
        int mh = std::min(22, h - 2);
        int mx = (w - mw) / 2;
        int my = (h - mh) / 2;

        Style box_st{pal.fg_bright, pal.bg_panel, true};
        Style txt_st{pal.fg_primary, pal.bg_panel, false};

        buf.draw_double_box(mx, my, mw, mh, box_st, txt_st, true);
        buf.put_text(mx + 3, my + 1, "JMONEY v2.10.04 - MANUAL DE OPERACAO KEYBOARD-FIRST (ULTRA-LEDGER & SISBACEN)", box_st);
        buf.draw_hline_single(mx, my + 2, mw, box_st, true);

        const char* lines[] = {
            "NAVEGACAO E MENUS NO LIVRO-RAZAO (ULTRA-LEDGER):",
            "  [Setas Cima/Baixo] ou [J/K] : Move o cursor pelos lancamentos do extrato",
            "  [Setas Esq/Dir] + [M]       : Seleciona e executa item da Barra de Menu Superior",
            "  [ENTER]                     : Inspeciona auditoria do lancamento / Estorno [E]",
            "",
            "OPERACOES BANCARIAS, LANCAMENTO RAPIDO E EXTRATO:",
            "  [F3] ou [D] / [S] / [T] / [N]: Abre tela SISBACEN (Deposito, Saque, Transf, Cliente)",
            "  [I] ou [Ctrl+N]             : Abre Modal Flutuante de Lancamento Rapido (CLI/Form)",
            "  [F5] ou [/]                 : Filtra Extrato por Datas, Grupo BACEN e Texto",
            "  [F6] ou [C]                 : Seleciona Cliente/Conta ou Livro-Razao Consolidado",
            "  [F7] ou [P]                 : Efetiva (POST) os lancamentos pendentes no Livro-Razao",
            "  [X] ou [Ctrl+E] ou :CSV     : Exporta o extrato atual para 'data/extrato_export.csv'",
            "",
            "ESTETICA CRT, MOEDA & API REST DO BANCO CENTRAL (SGS / PTAX):",
            "  [B] ou [Ctrl+R] ou :BACEN   : Sincroniza PTAX USD/EUR, SELIC e IPCA na API do BACEN",
            "  [F8] / [Ctrl+B] / [Ctrl+U]  : Tema CRT / Formato BR (1.234,56) / Moeda R$ <-> US$ PTAX",
            "  [:] (Com Historico Cima/Bxo): Linha de comando '=>' (Ex: BACEN, DEB 1042 500, CSV, QUIT)"
        };

        for (int i = 0; i < 18 && (my + 3 + i) < (my + mh - 2); ++i) {
            buf.put_text(mx + 3, my + 3 + i, lines[i], (lines[i][0] != ' ' ? box_st : txt_st), mw - 6);
        }
        buf.put_text(mx + 3, my + mh - 2, "[ PRESSIONE QUALQUER TECLA OU ESC PARA RETORNAR ]", box_st);
    }
}

} // namespace jmoney::tui
