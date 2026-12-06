#include "tui/app.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <sstream>

namespace jmoney::tui {

namespace {

constexpr std::array<const char*, 7> kTopMenuHints = {
    "MENU [FILE]: PRESS [M] TO SAVE LEDGER AND CRC32 SNAPSHOT TO DISK",
    "MENU [EDIT]: PRESS [M] TO OPEN QUICK-ENTRY MODAL (CLI/FORM)",
    "MENU [VIEW]: PRESS [M] TO TOGGLE CRT SCANLINE EFFECT",
    "MENU [REPORTS]: PRESS [M] TO EXPORT FILTERED STATEMENT TO CSV",
    "MENU [TOOLS]: PRESS [M] TO RUN CRC32 & DOUBLE-ENTRY BATCH AUDIT",
    "MENU [UTILITIES]: PRESS [M] TO TOGGLE NUMBER FORMAT (BR <-> MAINFRAME)",
    "MENU [HELP]: PRESS [M] OR [F1] TO OPEN THE FULL KEYBOARD MANUAL"
};

} // namespace

void JMoneyApp::open_sisbacen_form(FormSubMode mode, std::string banner) {
    view_ = ViewMode::SisbacenForm;
    form_mode_ = mode;
    reset_form_fields();
    status_banner_ = std::move(banner);
    status_is_error_ = false;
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
            form_values_[0] = default_acc;
            form_values_[1] = today_br;
            form_values_[2] = "";
            form_values_[3] = "DEP100";
            form_values_[4] = "01";
            form_values_[5] = "CHECKING ACCOUNT DEPOSIT";
            break;
        case FormSubMode::WithdrawalDebit:
            form_values_[0] = default_acc;
            form_values_[1] = today_br;
            form_values_[2] = "";
            form_values_[3] = "DEB200";
            form_values_[4] = "01";
            form_values_[5] = "AUTHORIZED WITHDRAWAL / PAYMENT";
            break;
        case FormSubMode::TransferTir:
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
            form_values_[0] = "5020-7";
            form_values_[1] = "0001";
            form_values_[2] = "";
            form_values_[3] = "";
            form_values_[4] = "1";
            form_values_[5] = "0.00";
            break;
    }
}

void JMoneyApp::handle_splash_key(const KeyEvent& ev) {
    auto activate_menu_item = [&](int idx) {
        switch (idx) {
            case 0:
                view_ = ViewMode::MainLedger;
                status_banner_ = "ULTRA-LEDGER ACTIVE. USE ARROWS/J/K, [F3] TRANSACTIONS, [F5] STATEMENT BY DATE.";
                status_is_error_ = false;
                break;
            case 1:
                open_sisbacen_form(FormSubMode::DepositCredit,
                                   "SISBACEN TRANSACTION MODE (DEP100 / PCAM240). USE [F6/F7] TO SWITCH OPERATION.");
                break;
            case 2:
                view_ = ViewMode::MainLedger;
                open_date_filter_modal();
                status_banner_ = "ENTER START DATE, END DATE, AND BACEN GROUP TO GENERATE STATEMENT.";
                status_is_error_ = false;
                break;
            case 3:
                view_ = ViewMode::TelemetryCrt;
                status_banner_ = "CRT TELEMETRY & CASHFLOW ANALYTICS MONITOR ACTIVE.";
                status_is_error_ = false;
                break;
            case 4:
                open_sisbacen_form(FormSubMode::NewClientAccount,
                                   "CLIENT ACCOUNT REGISTRATION FOR ONBOARDING (PESP580).");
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
    if (ev.code == KeyCode::Home) { splash_menu_idx_ = 0; return; }
    if (ev.code == KeyCode::End) { splash_menu_idx_ = 4; return; }
    if (ev.code == KeyCode::Enter) { activate_menu_item(splash_menu_idx_); return; }

    if (ev.code == KeyCode::Char && ev.ch >= '1' && ev.ch <= '5') {
        splash_menu_idx_ = ev.ch - '1';
        activate_menu_item(splash_menu_idx_);
        return;
    }
    if (ev.code == KeyCode::F3) { activate_menu_item(1); return; }
    if (ev.code == KeyCode::F5) { activate_menu_item(2); return; }
    if (ev.code == KeyCode::F6) {
        view_ = ViewMode::MainLedger;
        modal_ = ModalType::AccountPickerModal;
        return;
    }
    if (ev.code == KeyCode::Char && (ev.ch == 'b' || ev.ch == 'B')) {
        trigger_bacen_sync_async();
        return;
    }
    if (ev.code == KeyCode::Char && ev.ch == ':') {
        open_command_bar("TYPE TRANSACTION CODE (E.G.: PCAM240, PESP580, DEP, WDR, TRF, CRT, QUIT) AND PRESS ENTER.");
        return;
    }
    if (ev.code == KeyCode::Escape || (ev.code == KeyCode::Char && (ev.ch == 'q' || ev.ch == 'Q'))) {
        running_ = false;
    }
}

bool JMoneyApp::handle_ledger_navigation_key(const KeyEvent& ev, int count) {
    if (ev.code == KeyCode::Up || ev.code == KeyCode::WheelUp || (ev.code == KeyCode::Char && (ev.ch == 'k' || ev.ch == 'K'))) {
        if (count > 0) selected_row_ = std::max(0, selected_row_ - 1);
        return true;
    }
    if (ev.code == KeyCode::Down || ev.code == KeyCode::WheelDown || (ev.code == KeyCode::Char && (ev.ch == 'j' || ev.ch == 'J'))) {
        if (count > 0) selected_row_ = std::min(count - 1, selected_row_ + 1);
        return true;
    }
    if (ev.code == KeyCode::PageUp) {
        if (count > 0) selected_row_ = std::max(0, selected_row_ - 10);
        return true;
    }
    if (ev.code == KeyCode::PageDown) {
        if (count > 0) selected_row_ = std::min(count - 1, selected_row_ + 10);
        return true;
    }
    if (ev.code == KeyCode::Home || (ev.code == KeyCode::Char && ev.ch == 'g')) {
        selected_row_ = 0;
        return true;
    }
    if (ev.code == KeyCode::End || (ev.code == KeyCode::Char && ev.ch == 'G')) {
        if (count > 0) selected_row_ = count - 1;
        return true;
    }
    if (ev.code == KeyCode::Left) {
        top_menu_index_ = (top_menu_index_ + 6) % 7;
        status_banner_ = kTopMenuHints[static_cast<size_t>(top_menu_index_)];
        status_is_error_ = false;
        return true;
    }
    if (ev.code == KeyCode::Right) {
        top_menu_index_ = (top_menu_index_ + 1) % 7;
        status_banner_ = kTopMenuHints[static_cast<size_t>(top_menu_index_)];
        status_is_error_ = false;
        return true;
    }
    return false;
}

void JMoneyApp::execute_top_menu_action() {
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
}

void JMoneyApp::handle_ledger_post_batch() {
    size_t posted = 0;
    std::string err;
    if (engine_.post_all_unposted_strict(filter_.account_number, posted, err)) {
        refresh_statement();
        status_banner_ = "POSTED " + std::to_string(posted) + " ENTRY(IES) TO THE IMMUTABLE GENERAL LEDGER!";
        status_is_error_ = false;
        return;
    }

    auto audit = engine_.audit_unposted_batch(filter_.account_number);
    if (audit.unposted_count == 0) {
        status_banner_ = err;
        status_is_error_ = false;
        return;
    }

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

void JMoneyApp::handle_ledger_key(const KeyEvent& ev) {
    if (handle_ledger_navigation_key(ev, static_cast<int>(rows_.size()))) return;

    if (ev.code == KeyCode::Char && (ev.ch == 'm' || ev.ch == 'M')) { execute_top_menu_action(); return; }
    if (ev.code == KeyCode::Char && (ev.ch == 'i' || ev.ch == 'I')) { open_quick_entry_modal('C'); return; }
    if (ev.code == KeyCode::Char && (ev.ch == 'b' || ev.ch == 'B')) { trigger_bacen_sync_async(); return; }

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
    if (ev.code == KeyCode::Enter) {
        if (!rows_.empty()) modal_ = ModalType::EntryDetailModal;
        return;
    }
    if (ev.code == KeyCode::F2) {
        if (engine_.save()) {
            status_banner_ = "GENERAL LEDGER FILE SAVED SUCCESSFULLY TO: " + engine_.data_path().string();
            status_is_error_ = false;
        } else {
            open_security_modal("DISK WRITE ERROR", "FAILED TO WRITE GENERAL LEDGER FILE", engine_.data_path().string());
        }
        return;
    }
    if (ev.code == KeyCode::F3 || ev.code == KeyCode::Insert || (ev.code == KeyCode::Char && (ev.ch == 'd' || ev.ch == 'D'))) {
        open_sisbacen_form(FormSubMode::DepositCredit, "DEPOSIT / CREDIT ENTRY MODE (PRESS F6/F7 TO SWITCH OPERATION).");
        return;
    }
    if (ev.code == KeyCode::Char && (ev.ch == 's' || ev.ch == 'S' || ev.ch == 'w' || ev.ch == 'W')) {
        open_sisbacen_form(FormSubMode::WithdrawalDebit, "WITHDRAWAL / DEBIT / PCAM240 ENTRY MODE.");
        return;
    }
    if (ev.code == KeyCode::Char && (ev.ch == 't' || ev.ch == 'T')) {
        open_sisbacen_form(FormSubMode::TransferTir, "INTER-ACCOUNT TRANSFER MODE (DOUBLE-ENTRY).");
        return;
    }
    if (ev.code == KeyCode::Char && (ev.ch == 'n' || ev.ch == 'N')) {
        open_sisbacen_form(FormSubMode::NewClientAccount, "CLIENT / CHECKING ACCOUNT REGISTRATION MODE (SISBACEN PESP580).");
        return;
    }
    if (ev.code == KeyCode::F4 || ev.code == KeyCode::Delete) {
        if (rows_.empty()) return;
        const auto& entry = rows_[static_cast<size_t>(selected_row_)].entry;
        std::string err;
        if (engine_.delete_unposted_entry(entry.id, err)) {
            refresh_statement();
            status_banner_ = "UNPOSTED BATCH ENTRY ID# " + std::to_string(entry.id) + " DELETED.";
            status_is_error_ = false;
        } else {
            open_security_modal("SECURITY CRITICAL // AUDIT VIOLATION", err,
                                "POSTED RECORDS ARE IMMUTABLE IN THE GENERAL LEDGER!");
        }
        return;
    }
    if (ev.code == KeyCode::F5 || (ev.code == KeyCode::Char && ev.ch == '/')) {
        open_date_filter_modal();
        return;
    }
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
    if (ev.code == KeyCode::F7 || (ev.code == KeyCode::Char && (ev.ch == 'p' || ev.ch == 'P'))) {
        handle_ledger_post_batch();
        return;
    }
    if (ev.code == KeyCode::Char && ev.ch == ':') {
        open_command_bar("TYPE TRANSACTION CODE (E.G.: PCAM240, PESP580, DEP, WDR, TRF, CRT, QUIT) AND PRESS ENTER.");
        return;
    }
    if (ev.code == KeyCode::Escape || (ev.code == KeyCode::Char && (ev.ch == 'q' || ev.ch == 'Q'))) {
        running_ = false;
    }
}

void JMoneyApp::handle_form_key(const KeyEvent& ev) {
    if (ev.code == KeyCode::Escape || ev.code == KeyCode::F3) {
        view_ = ViewMode::MainLedger;
        status_banner_ = "RETURNED TO GENERAL LEDGER (F3=BACK).";
        status_is_error_ = false;
        return;
    }
    if (ev.code == KeyCode::F6) {
        int prev = (static_cast<int>(form_mode_) + 3) % 4;
        open_sisbacen_form(static_cast<FormSubMode>(prev), "PREVIOUS SERVICE SELECTED.");
        return;
    }
    if (ev.code == KeyCode::F7) {
        int next = (static_cast<int>(form_mode_) + 1) % 4;
        open_sisbacen_form(static_cast<FormSubMode>(next), "NEXT SERVICE SELECTED.");
        return;
    }
    if (ev.code == KeyCode::F5) { modal_ = ModalType::AccountPickerModal; return; }
    if (ev.code == KeyCode::Tab || ev.code == KeyCode::Down) { form_field_idx_ = (form_field_idx_ + 1) % 6; return; }
    if (ev.code == KeyCode::ShiftTab || ev.code == KeyCode::Up) { form_field_idx_ = (form_field_idx_ + 5) % 6; return; }
    if (ev.code == KeyCode::F2 || ev.code == KeyCode::Enter) { submit_current_form(); return; }

    std::string& field = form_values_[static_cast<size_t>(form_field_idx_)];
    if (ev.code == KeyCode::Backspace) {
        if (!field.empty()) field.pop_back();
        return;
    }
    if (ev.code == KeyCode::Char && ev.ch >= 32 && field.size() < 42) {
        field.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(ev.ch))));
    }
}

void JMoneyApp::submit_deposit_form() {
    auto cents = domain::LedgerEngine::parse_amount_input(form_values_[2]);
    if (!cents) {
        status_banner_ = "INVALID AMOUNT! ENTER A POSITIVE AMOUNT (E.G.: 1500.00 OR 1500,50).";
        status_is_error_ = true;
        return;
    }
    std::string err;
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
}

void JMoneyApp::submit_withdrawal_form() {
    auto cents = domain::LedgerEngine::parse_amount_input(form_values_[2]);
    if (!cents) {
        status_banner_ = "INVALID AMOUNT! ENTER A POSITIVE AMOUNT (E.G.: 450.00).";
        status_is_error_ = true;
        return;
    }
    int64_t linked_id = 0;
    const std::string& desc = form_values_[5];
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
    std::string err;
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
}

void JMoneyApp::submit_transfer_form() {
    auto cents = domain::LedgerEngine::parse_amount_input(form_values_[3]);
    if (!cents) {
        status_banner_ = "INVALID TRANSFER AMOUNT!";
        status_is_error_ = true;
        return;
    }
    std::string err;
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
}

void JMoneyApp::submit_new_account_form() {
    int64_t open_cents = 0;
    if (!form_values_[5].empty() && form_values_[5] != "0" && form_values_[5] != "0.00" && form_values_[5] != "0,00") {
        if (auto parsed = domain::LedgerEngine::parse_amount_input(form_values_[5])) {
            open_cents = *parsed;
        }
    }
    domain::ClientAccount acc;
    acc.account_number = form_values_[0];
    acc.agency = form_values_[1];
    acc.name = form_values_[2];
    acc.document = form_values_[3];
    acc.residence = (form_values_[4] == "2" || form_values_[4].find("EXT") != std::string::npos ||
                     form_values_[4].find("FOR") != std::string::npos)
                        ? "NON-RESIDENT FOREIGN (PCAM240)"
                        : "RESIDENT (BR)";
    acc.opening_balance_cents = open_cents;
    acc.created_date = domain::LedgerEngine::current_iso_date();
    acc.active = true;

    std::string err;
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

void JMoneyApp::submit_current_form() {
    switch (form_mode_) {
        case FormSubMode::DepositCredit:
            submit_deposit_form();
            break;
        case FormSubMode::WithdrawalDebit:
            submit_withdrawal_form();
            break;
        case FormSubMode::TransferTir:
            submit_transfer_form();
            break;
        case FormSubMode::NewClientAccount:
            submit_new_account_form();
            break;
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
        open_date_filter_modal();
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
        open_command_bar("TYPE TRANSACTION CODE (E.G.: PCAM240, PESP580, DEP, WDR, TRF, LEDGER, QUIT).");
    }
}

} // namespace jmoney::tui
