#include "tui/app.hpp"

#include <cctype>

namespace jmoney::tui {

void JMoneyApp::open_quick_entry_modal(char initial_type) {
    modal_ = ModalType::QuickEntryModal;
    quick_.field_idx = 0;
    quick_.prompt_line.clear();
    quick_.type = (initial_type == 'D' || initial_type == 'S') ? "DEB" : "CRED";
    if (!filter_.account_number.empty() && !filter_.account_number.starts_with("@")) {
        quick_.account = filter_.account_number;
    } else if (!engine_.accounts().empty()) {
        quick_.account = engine_.accounts().front().account_number;
    }
    quick_.amount.clear();
    quick_.group = "01";
    quick_.desc = (quick_.type == "DEB") ? "QUICK WITHDRAWAL / DEBIT" : "QUICK DEPOSIT / CREDIT";
}

void JMoneyApp::open_date_filter_modal() {
    filter_modal_.field_idx = 0;
    filter_modal_.start_input = filter_.start_date.empty() ? "" : domain::LedgerEngine::format_date_br(filter_.start_date);
    filter_modal_.end_input = filter_.end_date.empty() ? "" : domain::LedgerEngine::format_date_br(filter_.end_date);
    filter_modal_.group_input = filter_.group_filter;
    filter_modal_.query_input = filter_.search_query;
    filter_modal_.posted_only = filter_.posted_only;
    modal_ = ModalType::DateFilterModal;
}

void JMoneyApp::submit_quick_entry_modal() {
    std::string msg;
    int64_t created_id = 0;
    std::string default_acc = (!filter_.account_number.empty() && !filter_.account_number.starts_with("@"))
                                  ? filter_.account_number
                                  : quick_.account;

    if (!quick_.prompt_line.empty()) {
        if (engine_.execute_quick_entry_command(quick_.prompt_line, default_acc, msg, &created_id)) {
            if (quick_.auto_counterpart) {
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

    auto cents = domain::LedgerEngine::parse_amount_input(quick_.amount);
    if (!cents) {
        status_banner_ = "ENTER A CLI COMMAND ON LINE 1 OR A VALID AMOUNT IN THE AMOUNT FIELD (E.G.: 1200.00)!";
        status_is_error_ = true;
        return;
    }

    std::string today = domain::LedgerEngine::current_iso_date();
    bool ok = false;
    if (quick_.type == "DEB") {
        ok = engine_.record_withdrawal(quick_.account, today, *cents, quick_.desc, "DEB200", quick_.group, 0, msg, &created_id);
    } else {
        ok = engine_.record_deposit(quick_.account, today, *cents, quick_.desc, "DEP100", quick_.group, 0, msg, &created_id);
    }

    if (ok) {
        if (quick_.auto_counterpart) {
            std::string bal_msg;
            engine_.create_balancing_counterpart_entry("", bal_msg);
        }
        modal_ = ModalType::None;
        refresh_statement();
        status_banner_ = (quick_.type == "DEB" ? "QUICK DEBIT" : "QUICK CREDIT") + std::string(" ID# ") +
                         std::to_string(created_id) + " (" + domain::LedgerEngine::format_currency(*cents, true) + ") RECORDED!";
        status_is_error_ = false;
    } else {
        status_banner_ = msg;
        status_is_error_ = true;
    }
}

void JMoneyApp::handle_modal_key(const KeyEvent& ev) {
    switch (modal_) {
        case ModalType::TrialBalanceModal:
            handle_trial_balance_modal_key(ev);
            break;
        case ModalType::HelpOverlay:
        case ModalType::SecurityAlertModal:
            if (ev.code == KeyCode::Escape || ev.code == KeyCode::Enter || ev.code == KeyCode::F1 ||
                ev.code == KeyCode::F9 || ev.code == KeyCode::Char) {
                modal_ = ModalType::None;
                status_banner_ = "OPERATION RESUMED.";
                status_is_error_ = false;
            }
            break;
        case ModalType::QuickEntryModal:
            handle_quick_entry_modal_key(ev);
            break;
        case ModalType::EntryDetailModal:
            handle_entry_detail_modal_key(ev);
            break;
        case ModalType::AccountPickerModal:
            handle_account_picker_modal_key(ev);
            break;
        case ModalType::DateFilterModal:
            handle_date_filter_modal_key(ev);
            break;
        case ModalType::None:
            break;
    }
}

void JMoneyApp::handle_trial_balance_modal_key(const KeyEvent& ev) {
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
    }
}

void JMoneyApp::handle_quick_entry_modal_key(const KeyEvent& ev) {
    if (ev.code == KeyCode::Escape) {
        modal_ = ModalType::None;
        return;
    }
    if (ev.code == KeyCode::Tab || ev.code == KeyCode::Down) {
        quick_.field_idx = (quick_.field_idx + 1) % 7;
        return;
    }
    if (ev.code == KeyCode::ShiftTab || ev.code == KeyCode::Up) {
        quick_.field_idx = (quick_.field_idx + 6) % 7;
        return;
    }
    if (ev.code == KeyCode::Enter || ev.code == KeyCode::F2) {
        submit_quick_entry_modal();
        return;
    }
    if (quick_.field_idx == 1) {
        if (ev.code == KeyCode::Char && (ev.ch == ' ' || ev.ch == 'd' || ev.ch == 'D' || ev.ch == 'c' || ev.ch == 'C')) {
            quick_.type = (quick_.type == "CRED") ? "DEB" : "CRED";
        }
        return;
    }
    if (quick_.field_idx == 6) {
        if (ev.code == KeyCode::Char && (ev.ch == ' ' || ev.ch == 'x' || ev.ch == 'X')) {
            quick_.auto_counterpart = !quick_.auto_counterpart;
        }
        return;
    }

    std::string* qtarget = nullptr;
    size_t max_len = 36;
    if (quick_.field_idx == 0) { qtarget = &quick_.prompt_line; max_len = 52; }
    else if (quick_.field_idx == 2) { qtarget = &quick_.account; max_len = 14; }
    else if (quick_.field_idx == 3) { qtarget = &quick_.amount; max_len = 16; }
    else if (quick_.field_idx == 4) { qtarget = &quick_.group; max_len = 4; }
    else if (quick_.field_idx == 5) { qtarget = &quick_.desc; max_len = 38; }

    if (qtarget) {
        if (ev.code == KeyCode::Backspace && !qtarget->empty()) {
            qtarget->pop_back();
        } else if (ev.code == KeyCode::Char && ev.ch >= 32 && qtarget->size() < max_len) {
            qtarget->push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(ev.ch))));
        }
    }
}

void JMoneyApp::handle_entry_detail_modal_key(const KeyEvent& ev) {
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
    }
}

void JMoneyApp::handle_account_picker_modal_key(const KeyEvent& ev) {
    int total_options = static_cast<int>(engine_.accounts().size()) + 1; // Option 0 = CONSOLIDATED LEDGER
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
        open_sisbacen_form(FormSubMode::NewClientAccount, "FILL IN THE FIELDS TO REGISTER A NEW CLIENT (PESP580).");
    }
}

void JMoneyApp::handle_date_filter_modal_key(const KeyEvent& ev) {
    if (ev.code == KeyCode::Escape) {
        modal_ = ModalType::None;
        return;
    }
    if (ev.code == KeyCode::F4 || (ev.ctrl && (ev.ch == 'L' || ev.ch == 'l'))) {
        filter_modal_.start_input.clear();
        filter_modal_.end_input.clear();
        filter_modal_.group_input.clear();
        filter_modal_.query_input.clear();
        filter_modal_.posted_only = false;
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
        filter_modal_.field_idx = (filter_modal_.field_idx + 1) % 5;
        return;
    }
    if (ev.code == KeyCode::ShiftTab || ev.code == KeyCode::Up) {
        filter_modal_.field_idx = (filter_modal_.field_idx + 4) % 5;
        return;
    }
    if (ev.code == KeyCode::Enter) {
        auto norm_s = domain::LedgerEngine::normalize_date(filter_modal_.start_input);
        auto norm_e = domain::LedgerEngine::normalize_date(filter_modal_.end_input);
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
        filter_.group_filter = filter_modal_.group_input;
        filter_.search_query = filter_modal_.query_input;
        filter_.posted_only = filter_modal_.posted_only;
        modal_ = ModalType::None;
        selected_row_ = 0;
        scroll_offset_ = 0;
        refresh_statement();
        status_banner_ = "STATEMENT FILTERED SUCCESSFULLY. PERIOD OPENING BALANCE RECALCULATED.";
        status_is_error_ = false;
        return;
    }

    if (filter_modal_.field_idx == 4) {
        if (ev.code == KeyCode::Char && (ev.ch == ' ' || ev.ch == 'x' || ev.ch == 'X')) {
            filter_modal_.posted_only = !filter_modal_.posted_only;
        }
        return;
    }

    std::string* target = nullptr;
    size_t max_len = 28;
    if (filter_modal_.field_idx == 0) { target = &filter_modal_.start_input; max_len = 10; }
    else if (filter_modal_.field_idx == 1) { target = &filter_modal_.end_input; max_len = 10; }
    else if (filter_modal_.field_idx == 2) { target = &filter_modal_.group_input; max_len = 4; }
    else if (filter_modal_.field_idx == 3) { target = &filter_modal_.query_input; max_len = 28; }

    if (target) {
        if (ev.code == KeyCode::Backspace && !target->empty()) {
            target->pop_back();
        } else if (ev.code == KeyCode::Char && ev.ch >= 32 && target->size() < max_len) {
            target->push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(ev.ch))));
        }
    }
}

} // namespace jmoney::tui
