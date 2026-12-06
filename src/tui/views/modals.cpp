#include "tui/app.hpp"
#include "tui/view_helpers.hpp"

#include <algorithm>

namespace jmoney::tui {

using internal::pad_or_trunc;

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

        std::string hdr = "| !!!!!!!!!!!!!!!!!!! " + alert_.title + " !!!!!!!!!!!!!!!!!!! |";
        buf.put_text(mx + 2, my + 1, hdr, m_bold, mw - 4);

        buf.put_text(mx + 3, my + 3, alert_.line1, m_bold, mw - 6);
        buf.put_text(mx + 3, my + 4, "TRACING LEDGER INTEGRITY SIGNAL... DONE.", m_fill, mw - 6);
        buf.put_text(mx + 3, my + 5, "LOCATION: JMONEY CORE ENGINE (PROXY LAYER 4)", m_fill, mw - 6);

        buf.put_text(mx + 3, my + 7, alert_.line2, m_bold, mw - 6);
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
        buf.put_text(mx + 3, my + 1, "[F5] STATEMENT FILTER BY DATE RANGE, BACEN GROUP & SEARCH", box_st);
        buf.draw_hline_single(mx, my + 2, mw, box_st, true);

        auto draw_f = [&](int idx, int y, const char* lbl, const std::string& val, const char* hint) {
            bool act = (filter_modal_.field_idx == idx);
            buf.put_text(mx + 3, y, lbl, txt_st);
            std::string v = val + (act ? "_" : "");
            v = pad_or_trunc(v, 18);
            buf.put_text(mx + 30, y, v, act ? sel_st : box_st);
            buf.put_text(mx + 50, y, hint, txt_st);
        };

        draw_f(0, my + 4,  "Start Date (From) ........:", filter_modal_.start_input, "(DD/MM/YYYY or blank)");
        draw_f(1, my + 6,  "End Date (To) ............:", filter_modal_.end_input, "(DD/MM/YYYY or blank)");
        draw_f(2, my + 8,  "BACEN Group / Cost Ctr ...:", filter_modal_.group_input, "(01=Cash, 46=TIR, 11=Fee)");
        draw_f(3, my + 10, "Text / Code Search .......:", filter_modal_.query_input, "(E.g.: PCAM240, RENT)");

        bool act4 = (filter_modal_.field_idx == 4);
        buf.put_text(mx + 3, my + 12, "Posted Entries Only ......:", txt_st);
        std::string chk = filter_modal_.posted_only ? "[X] POSTED ONLY" : "[ ] ALL (INCLUDES BATCH)";
        buf.put_text(mx + 30, my + 12, chk, act4 ? sel_st : box_st);

        buf.draw_hline_single(mx, my + 14, mw, box_st, true);
        buf.put_text(mx + 3, my + 15, "[ENTER] APPLY FILTER       [F4] CLEAR FILTERS      [ESC] CANCEL", box_st);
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
        buf.put_text(mx + 3, my + 1, "[I / CTRL+N] REAL-TIME QUICK ENTRY (CLI COMMAND OR FORM)", box_st);
        buf.draw_hline_single(mx, my + 2, mw, box_st, true);

        auto draw_qf = [&](int idx, int y, const char* lbl, const std::string& val, size_t fwidth, const char* hint) {
            bool act = (quick_.field_idx == idx);
            buf.put_text(mx + 3, y, lbl, txt_st);
            std::string v = val + (act ? "_" : "");
            v = pad_or_trunc(v, fwidth);
            buf.put_text(mx + 29, y, v, act ? sel_st : box_st);
            if (hint && hint[0] != '\0') {
                buf.put_text(mx + 30 + static_cast<int>(fwidth), y, hint, txt_st);
            }
        };

        draw_qf(0, my + 4, "Direct CLI Command ......:", quick_.prompt_line, 42, "");
        buf.put_text(mx + 5, my + 5, "E.g.: DEB 1042 1200.00 \"RENT\"  or  TRF 1042 3010 500.00 \"WIRE\"", txt_st);

        bool act_t = (quick_.field_idx == 1);
        buf.put_text(mx + 3, my + 7, "Operation (Space toggles):", txt_st);
        std::string t_str = (quick_.type == "DEB") ? "[ DEBIT / WITHDRAWAL (DEB200) ]" : "[ CREDIT / DEPOSIT (DEP100) ]";
        buf.put_text(mx + 29, my + 7, t_str, act_t ? sel_st : box_st);

        draw_qf(2, my + 9,  "Checking Account ........:", quick_.account, 14, "(E.g.: 1042-0, 2400-8)");
        draw_qf(3, my + 10, "Monetary Amount .........:", quick_.amount, 14, "(E.g.: 1500.00 or 1500,50)");
        draw_qf(4, my + 11, "BACEN Group .............:", quick_.group, 6, "(01=Cash, 46=TIR, 11=Fee)");
        draw_qf(5, my + 12, "Description .............:", quick_.desc, 36, "");

        bool act_cp = (quick_.field_idx == 6);
        buf.put_text(mx + 3, my + 14, "Counterpart 0001-X ......:", txt_st);
        std::string cp_str = quick_.auto_counterpart ? "[X] AUTO-BALANCE BATCH (DOUBLE-ENTRY)" : "[ ] KEEP BATCH OPEN";
        buf.put_text(mx + 29, my + 14, cp_str, act_cp ? sel_st : box_st);

        buf.draw_hline_single(mx, my + 15, mw, box_st, true);
        buf.put_text(mx + 3, my + 16, "[ENTER/F2] EXECUTE ENTRY            [TAB/ARROWS] NAVIGATE       [ESC] CLOSE", box_st);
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
        buf.put_text(mx + 3, my + 1, "[F6] SELECT CLIENT CHECKING ACCOUNT OR CONSOLIDATED LEDGER", box_st);
        buf.draw_hline_single(mx, my + 2, mw, box_st, true);

        bool sel0 = (picker_idx_ == 0);
        buf.put_text(mx + 3, my + 3,
            pad_or_trunc(" [0] * CONSOLIDATED GENERAL LEDGER (ALL JMONEY BANK ACCOUNTS)", static_cast<size_t>(mw - 6)),
            sel0 ? sel_st : box_st);

        const auto& accs = engine_.accounts();
        for (size_t i = 0; i < accs.size() && static_cast<int>(i) + 5 < mh - 2; ++i) {
            bool is_sel = (picker_idx_ == static_cast<int>(i + 1));
            const auto& a = accs[i];
            std::string line = " [" + std::to_string(i + 1) + "] ACCT " + pad_or_trunc(a.account_number, 8) +
                               " | " + pad_or_trunc(a.name, 30) + " | " + a.residence.substr(0, 18);
            buf.put_text(mx + 3, my + 4 + static_cast<int>(i),
                pad_or_trunc(line, static_cast<size_t>(mw - 6)), is_sel ? sel_st : txt_st);
        }

        buf.draw_hline_single(mx, mh + my - 3, mw, box_st, true);
        buf.put_text(mx + 3, mh + my - 2, "[ENTER] SELECT ACCOUNT     [F3/N] REGISTER NEW CLIENT      [ESC] CLOSE", box_st);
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
        buf.put_text(mx + 3, my + 1, "ACCOUNTING ENTRY AUDIT INSPECTION // ID# " + std::to_string(e.id), box_st);
        buf.draw_hline_single(mx, my + 2, mw, box_st, true);

        buf.put_text(mx + 3, my + 3, "DATE / TIME ......: " + domain::LedgerEngine::format_date_br(e.date) + " AT " + e.time, txt_st);
        buf.put_text(mx + 3, my + 4, "CHECKING ACCOUNT .: " + e.account_number +
            (e.counterpart_account.empty() ? "" : ("  <-> COUNTERPART: " + e.counterpart_account)), box_st);
        buf.put_text(mx + 3, my + 5, "TX CODE / GROUP ..: " + e.transaction_code + " / BACEN GROUP " + e.group_code, txt_st);
        buf.put_text(mx + 3, my + 6, "DESCRIPTION ......: " + e.description, box_st, mw - 6);
        buf.put_text(mx + 3, my + 8, "DEBIT AMOUNT .....: R$ " + domain::LedgerEngine::format_currency(e.debit_cents, false), txt_st);
        buf.put_text(mx + 3, my + 9, "CREDIT AMOUNT ....: R$ " + domain::LedgerEngine::format_currency(e.credit_cents, false), txt_st);
        buf.put_text(mx + 3, my + 10, "BALANCE AFTER ....: R$ " + domain::LedgerEngine::format_currency(row.running_balance_cents, false), box_st);
        buf.put_text(mx + 3, my + 11, "LINKAGE (PCAM240) : " + (e.linked_entry_id > 0 ? ("LINKED TO ENTRY ID# " + std::to_string(e.linked_entry_id)) : "NONE"), txt_st);
        buf.put_text(mx + 3, my + 12, "LEDGER STATUS ....: " + std::string(e.status == domain::EntryStatus::Posted ? "POSTED (FINAL / IMMUTABLE)" : "UNPOSTED (OPEN BATCH)"), box_st);

        buf.draw_hline_single(mx, my + 13, mw, box_st, true);
        buf.put_text(mx + 3, my + 14, "[R/E] CREATE REVERSAL ENTRY (COUNTERPART)          [ENTER/ESC] CLOSE", box_st);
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
        buf.put_text(mx + 3, my + 1, "JMONEY v2.10.04 - KEYBOARD-FIRST OPERATION MANUAL (ULTRA-LEDGER & SISBACEN)", box_st);
        buf.draw_hline_single(mx, my + 2, mw, box_st, true);

        const char* lines[] = {
            "NAVIGATION & MENUS IN GENERAL LEDGER (ULTRA-LEDGER):",
            "  [Up/Down Arrows] or [J/K]   : Move cursor through statement entries",
            "  [Left/Right Arrows] + [M]   : Select and run Top Menu Bar item",
            "  [ENTER]                     : Inspect entry audit details / Reversal [R]",
            "",
            "BANKING OPERATIONS, QUICK ENTRY & STATEMENT:",
            "  [F3] or [D] / [W] / [T] / [N]: Open SISBACEN form (Deposit, Withdraw, Trf, Client)",
            "  [I] or [Ctrl+N]             : Open Quick-Entry Floating Modal (CLI/Form)",
            "  [F5] or [/]                 : Filter Statement by Date Range, BACEN Group & Text",
            "  [F6] or [C]                 : Select Client Account or Consolidated Ledger",
            "  [F7] or [P]                 : POST pending entries to the immutable Ledger",
            "  [X] or [Ctrl+E] or :CSV     : Export current statement to 'data/statement_export.csv'",
            "",
            "CRT THEMES, CURRENCY & CENTRAL BANK REST API (BACEN SGS / PTAX):",
            "  [B] or [Ctrl+R] or :BACEN   : Sync live USD/EUR PTAX, SELIC & IPCA from BACEN API",
            "  [F8] / [Ctrl+B] / [Ctrl+U]  : CRT Theme / BR Format (1.234,56) / BRL <-> USD PTAX",
            "  [:] (With Up/Down History)  : Command line '=>' (E.g.: BACEN, DEB 1042 500, CSV, QUIT)"
        };

        for (int i = 0; i < 18 && (my + 3 + i) < (my + mh - 2); ++i) {
            buf.put_text(mx + 3, my + 3 + i, lines[i], (lines[i][0] != ' ' ? box_st : txt_st), mw - 6);
        }
        buf.put_text(mx + 3, my + mh - 2, "[ PRESS ANY KEY OR ESC TO RETURN ]", box_st);
        return;
    }

    // 6. Consolidated Trial Balance Modal (`:TRIAL`)
    if (modal_ == ModalType::TrialBalanceModal) {
        auto report = engine_.compute_trial_balance(false);
        int mw = std::min(88, w - 4);
        int mh = std::min(20, h - 2);
        int mx = (w - mw) / 2;
        int my = (h - mh) / 2;

        Style box_st{pal.fg_bright, pal.bg_panel, true};
        Style txt_st{pal.fg_primary, pal.bg_panel, false};
        Style cred_st{pal.fg_credit, pal.bg_panel, true};
        Style deb_st{pal.fg_debit, pal.bg_panel, true};

        buf.draw_double_box(mx, my, mw, mh, box_st, txt_st, true);
        buf.put_text(mx + 3, my + 1, "CONSOLIDATED TRIAL BALANCE (ALL ACCOUNTS) // DOUBLE-ENTRY SUMMARY", box_st, mw - 6);
        buf.draw_hline_single(mx, my + 2, mw, box_st, true);

        buf.put_text(mx + 3, my + 3, "ACCOUNT  ACCOUNT NAME", box_st);
        buf.put_text_right(mx + mw - 30, my + 3, "DEBITS", box_st);
        buf.put_text_right(mx + mw - 17, my + 3, "CREDITS", box_st);
        buf.put_text_right(mx + mw - 3, my + 3, "CLOSING BAL", box_st);
        buf.draw_hline_single(mx, my + 4, mw, txt_st, true);

        int max_rows = std::max(1, mh - 10);
        for (size_t i = 0; i < report.rows.size() && static_cast<int>(i) < max_rows; ++i) {
            const auto& r = report.rows[i];
            int y = my + 5 + static_cast<int>(i);
            std::string left = pad_or_trunc(r.account_number, 8) + " " + pad_or_trunc(r.name, 26);
            buf.put_text(mx + 3, y, left, txt_st, mw - 42);
            buf.put_text_right(mx + mw - 30, y, domain::LedgerEngine::format_currency(r.total_debits_cents, false), deb_st);
            buf.put_text_right(mx + mw - 17, y, domain::LedgerEngine::format_currency(r.total_credits_cents, false), cred_st);
            buf.put_text_right(mx + mw - 3, y, domain::LedgerEngine::format_currency(r.closing_balance_cents, false), box_st);
        }

        int tot_y = my + mh - 4;
        buf.draw_hline_single(mx, tot_y - 1, mw, box_st, true);
        std::string bal_tag = report.is_balanced() ? "TOTAL [BALANCED]" : "TOTAL [OPEN DIFF]";
        buf.put_text(mx + 3, tot_y, bal_tag, report.is_balanced() ? cred_st : deb_st);
        buf.put_text_right(mx + mw - 30, tot_y, domain::LedgerEngine::format_currency(report.sum_debits_cents, false), deb_st);
        buf.put_text_right(mx + mw - 17, tot_y, domain::LedgerEngine::format_currency(report.sum_credits_cents, false), cred_st);
        buf.put_text_right(mx + mw - 3, tot_y, domain::LedgerEngine::format_currency(report.sum_closing_cents, false), box_st);

        buf.draw_hline_single(mx, my + mh - 3, mw, box_st, true);
        buf.put_text(mx + 3, my + mh - 2, "[X] EXPORT TRIAL BALANCE CSV (data/trial_balance.csv)      [ENTER/ESC] CLOSE", box_st, mw - 6);
    }
}

} // namespace jmoney::tui
