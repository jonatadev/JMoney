#include "tui/app.hpp"
#include "tui/view_helpers.hpp"

#include <algorithm>

namespace jmoney::tui {

using internal::pad_or_trunc;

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
    std::string acc_label = "CONSOLIDATED (ALL ACCOUNTS)";
    std::string acc_doc = "TAX ID: 00.000.000/0001-91";
    if (!filter_.account_number.empty()) {
        if (auto acc = engine_.find_account(filter_.account_number)) {
            acc_label = "ACCT " + acc->account_number + " (" + acc->name + ")";
            acc_doc = acc->document + " [" + acc->residence.substr(0, 12) + "]";
        }
    }
    std::string bin_path_str = engine_.binary_path().generic_string();
    std::string path_line = "PATH: " + bin_path_str + "   CLIENT: " + acc_label;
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
    buf.put_text(col_desc, 7, "DESCRIPTION / MEMO", bright_st);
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
        buf.put_text(col_desc, table_top + 2, "[ NO ENTRIES FOUND FOR THE SELECTED PERIOD / FILTER ]", accent_st);
        buf.put_text(col_desc, table_top + 4, "Press [F5] to change the date filter or [F3] for a new entry.", norm_st);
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

            std::string desc_text;
            if (filter_.account_number.empty()) {
                desc_text.reserve(e.account_number.size() + 3 + e.description.size());
                desc_text.push_back('[');
                desc_text.append(e.account_number);
                desc_text.append("] ");
                desc_text.append(e.description);
            } else {
                desc_text = e.description;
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

    std::string period_tag = "[ SUMMARY // STATEMENT: ";
    if (filter_.start_date.empty() && filter_.end_date.empty()) {
        period_tag += "FULL PERIOD";
    } else {
        period_tag += (filter_.start_date.empty() ? "START" : domain::LedgerEngine::format_date_br(filter_.start_date)) +
                      " TO " +
                      (filter_.end_date.empty() ? "TODAY" : domain::LedgerEngine::format_date_br(filter_.end_date));
    }
    if (!filter_.search_query.empty()) {
        period_tag += " | SEARCH: '" + filter_.search_query + "'";
    }
    period_tag += " ]";
    buf.put_text(3, sum_sep_y + 1, period_tag, bright_st);
    buf.put_text_right(w - 4, sum_sep_y + 1,
        "OPENING BAL: R$ " + domain::LedgerEngine::format_currency(summary_.opening_balance_cents, false), accent_st);

    // Row sum_sep_y + 2: DEBITS TOT / ENTRIES / STATUS
    buf.put_text(3, sum_sep_y + 2,
        "DEBITS TOT : R$ " + pad_or_trunc(domain::LedgerEngine::format_currency(summary_.total_debits_cents, false), 14), deb_st);
    buf.put_text(36, sum_sep_y + 2,
        "ENTRIES: " + std::to_string(summary_.total_entries), norm_st);
    std::string post_status = (summary_.unposted_entries > 0)
                                  ? ("UNPOSTED (" + std::to_string(summary_.unposted_entries) + " PENDING)")
                                  : "POSTED (RECONCILED)";
    buf.put_text_right(w - 4, sum_sep_y + 2, "STATUS: " + post_status,
        summary_.unposted_entries > 0 ? accent_st : cred_st);

    // Row sum_sep_y + 3: CREDITS TOT / DIFF / CLOSING BALANCE
    buf.put_text(3, sum_sep_y + 3,
        "CREDITS TOT: R$ " + pad_or_trunc(domain::LedgerEngine::format_currency(summary_.total_credits_cents, false), 14), cred_st);
    buf.put_text(36, sum_sep_y + 3,
        "DIFF   : R$ " + domain::LedgerEngine::format_signed_currency(summary_.net_diff_cents, false),
        summary_.net_diff_cents >= 0 ? cred_st : deb_st);
    buf.put_text_right(w - 4, sum_sep_y + 3,
        "CLOSING BAL: R$ " + domain::LedgerEngine::format_currency(summary_.closing_balance_cents, false), bright_st);

    // Bottom Function Key Bar (matching Image 1)
    int fk_sep_y = h - 4;
    buf.draw_hline_double(0, fk_sep_y, w, border_st, true);

    std::string fk_bar = "[F1]HELP [F2]SAVE [F3]NEW [F4]DEL [F5]FILTER [F6]ACCTS [F7]POST [B]BACEN API [F8]THEME [F10]CRT [Q]QUIT";
    buf.put_text(2, fk_sep_y + 1, fk_bar, bright_st, w - 4);

    // Status message or command bar on row h - 2 (inside/below frame)
    if (!command_bar_active_) {
        buf.put_text(2, h - 2, "=> " + status_banner_, status_is_error_ ? deb_st : accent_st, w - 4);
    }
    render_sisbacen_status_line(buf, pal, "LEDGER");
}

} // namespace jmoney::tui
