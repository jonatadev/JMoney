#include "tui/app.hpp"
#include "tui/view_helpers.hpp"

#include <algorithm>
#include <iomanip>
#include <sstream>

namespace jmoney::tui {

using internal::pad_or_trunc;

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

    std::string subtitle = "═══ JMONEY BANK S.A. // INTEGRATED GENERAL LEDGER, CHECKING & FX SYSTEM ═══";
    int sub_x = std::max(3, (w - 76) / 2);
    buf.put_text(sub_x, logo_y + 7, subtitle, norm_st, w - 6);

    buf.draw_hline_single(0, logo_y + 8, w, border_st, true);

    // Use revision-cached Vault & Ledger Telemetry (O(1) per frame)
    ensure_analytics_cache();
    const auto& all_sum = cached_vault_summary_;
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
    buf.put_text(4, content_y, "[ BOOT DIAGNOSTICS & CENTRAL VAULT ]", bright_st);

    buf.put_text(4, content_y + 2, "> KERNEL C++23 DOUBLE-ENTRY ... [OK]", cred_st, left_w - 4);
    buf.put_text(4, content_y + 3, "> BACEN SISBACEN PCAM240/260 .. [ONLINE]", cred_st, left_w - 4);
    buf.put_text(4, content_y + 4, "> DATA FILE: " + engine_.data_path().string(), norm_st, left_w - 4);
    buf.put_text(4, content_y + 5, "  ACTIVE ACCOUNTS IN REGISTRY : " + std::to_string(engine_.accounts().size()), bright_st, left_w - 4);
    buf.put_text(4, content_y + 6, "  POSTED LEDGER ENTRIES ......: " + std::to_string(posted_cnt) + " [POSTED]", cred_st, left_w - 4);
    buf.put_text(4, content_y + 7, "  OPEN BATCH ENTRIES .........: " + std::to_string(all_sum.unposted_entries) + " [UNPOSTED]",
        all_sum.unposted_entries > 0 ? accent_st : norm_st, left_w - 4);
    if (content_h >= 10) {
        buf.put_text(4, content_y + 8, "  NET CUSTODY BALANCE ........: R$ " +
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

    // Right Box: [ KEYBOARD-FIRST QUICK MENU ]
    buf.draw_single_box(right_x, content_y, right_w, content_h, border_st, norm_st, true);
    buf.put_text(right_x + 2, content_y, "[ TERMINAL // QUICK START ]", bright_st);

    static const char* kMenuItems[] = {
        "[1] OPEN GENERAL LEDGER (ULTRA-LEDGER)",
        "[2] NEW TRANSACTION / DEPOSIT (PCAM240)",
        "[3] QUERY CLIENT STATEMENT BY DATE",
        "[4] CRT ANALYTICS MONITOR (DATA USAGE)",
        "[5] CLIENT REGISTRATION (SISBACEN PESP580)"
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
        buf.put_text(right_x + 3, content_y + 8, "OPERATOR: " + splash_operador_ + " | THEME [F8]: " + pal.name.substr(0, 18), accent_st, right_w - 5);
    }

    // Footer Function Bar
    int fk_sep_y = h - 4;
    buf.draw_hline_double(0, fk_sep_y, w, border_st, true);
    std::string fk_bar = "[ENTER]OPEN  [1..5]SHORTCUT  [B]SYNC BACEN API  [F1]HELP  [F6]ACCTS  [F8]THEME  [F9]LOCKDOWN  [:]CMD  [ESC]EXIT";
    buf.put_text(2, fk_sep_y + 1, fk_bar, bright_st, w - 4);

    if (!command_bar_active_) {
        buf.put_text(2, h - 2, "=> " + status_banner_, status_is_error_ ? deb_st : accent_st, w - 4);
    }
    render_sisbacen_status_line(buf, pal, "BOOT-CRT");
}

} // namespace jmoney::tui
