#include "tui/app.hpp"
#include "tui/view_helpers.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iomanip>
#include <sstream>

namespace jmoney::tui {

using internal::pad_or_trunc;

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
                            ? "CONSOLIDATED (ALL ACCOUNTS)"
                            : ("ACCOUNT " + filter_.account_number);
    buf.put_text(2, 1, " JMONEY CRT ANALYTICS & TELEMETRY ENGINE v2.10.04 // SCOPE: " + scope, bright_st, w - 4);

    // Row 2: 3 Sub-Tabs for Complete Metrics & Charts
    const char* tabs[] = {
        "[1] CRT OSCILLOSCOPE & DIVERGENT FLOW",
        "[2] LIQUIDITY, BACEN SELIC & MONTHLY HEATMAP",
        "[3] BACEN AUDIT, SGS/PTAX API & CUSTODY"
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
        "[1..3/TAB] TAB  [B/CTRL+R] SYNC BACEN API  [F5] FILTER DATE  [F6] ACCTS  [F8] THEME  [F10/ESC] LEDGER",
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
    buf.put_text(4, top_y, "DATA USAGE // DIVERGENT HISTOGRAM (CREDIT \xE2\x96\x88 vs DEBIT \xE2\x96\x93)", bright_st, split_x - 6);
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

        buf.put_text(16, cur_y + 1, "DAILY PEAK MAX  : R$ " + domain::LedgerEngine::format_currency(max_daily, false), bright_st);
        buf.put_text(16, cur_y + 2, "OPENING BALANCE : R$ " + domain::LedgerEngine::format_currency(summary_.opening_balance_cents, false), norm_st);
        buf.put_text(16, cur_y + 3, "CLOSING BALANCE : R$ " + domain::LedgerEngine::format_currency(summary_.closing_balance_cents, false), accent_st);
        buf.put_text(16, cur_y + 4, "NET RESULT      : R$ " + domain::LedgerEngine::format_signed_currency(summary_.net_diff_cents, false),
            summary_.net_diff_cents >= 0 ? cred_st : deb_st);
    }

    // Right Section Top: SYSTEM STATUS + ASCII Pie Chart (Image 3)
    int rx = split_x + 2;
    buf.put_text(rx, top_y, "SYSTEM STATUS // CREDIT vs DEBIT RATIO", bright_st, w - rx - 3);
    buf.draw_hline_single(rx, top_y + 1, w - rx - 4, border_st, false);

    double total_vol = static_cast<double>(summary_.total_credits_cents + summary_.total_debits_cents);
    int cred_pct = (total_vol > 0.0) ? static_cast<int>(std::round((summary_.total_credits_cents * 100.0) / total_vol)) : 50;
    int deb_pct = 100 - cred_pct;

    buf.put_text(rx, top_y + 2, "CPU TEMP  : 45\xC2\xB0" "C (CRT SYNC OK)", bright_st);
    buf.put_text(rx, top_y + 3, "TOTAL VOL : R$ " + domain::LedgerEngine::format_currency(summary_.total_credits_cents + summary_.total_debits_cents, false), norm_st);
    buf.put_text(rx, top_y + 4, "CREDITS   : " + std::to_string(cred_pct) + "% (\xE2\x96\x88\xE2\x96\x88) R$ " + domain::LedgerEngine::format_currency(summary_.total_credits_cents, false), cred_st);
    buf.put_text(rx, top_y + 5, "DEBITS    : " + std::to_string(deb_pct) + "% (\xE2\x96\x93\xE2\x96\x93) R$ " + domain::LedgerEngine::format_currency(summary_.total_debits_cents, false), deb_st);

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
    buf.put_text(rx, net_y, "NETWORK ACTIVITY // BALANCE OSCILLOSCOPE ([MAX]/[MIN]/AVG)", bright_st, w - rx - 3);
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
            "AVG: R$ " + domain::LedgerEngine::format_currency(avg_b, false) +
            "  |  SPREAD (DRAWDOWN/RANGE): R$ " + domain::LedgerEngine::format_currency(max_b - min_b, false), norm_st, gw);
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
    buf.put_text(4, top_y, "[ LIQUIDITY & STATEMENT INDICATORS (KPIs) ]", bright_st);

    buf.put_text(4, top_y + 2, "AVG DAILY BALANCE (ADB) .....: R$ " + domain::LedgerEngine::format_currency(smd_cents, false), bright_st);
    buf.put_text(4, top_y + 3, "COVERAGE RATIO (CRED/DEB) ...: " + cov_ss.str() + (coverage_ratio >= 1.0 ? " [SURPLUS]" : " [DEFICIT]"),
        coverage_ratio >= 1.0 ? cred_st : deb_st);
    buf.put_text(4, top_y + 4, "TURNOVER VELOCITY ...........: " + turn_ss.str() + " OF AVG BALANCE", accent_st);

    buf.draw_hline_single(3, top_y + 6, split_x - 5, dim_st, false);
    buf.put_text(4, top_y + 7, "AVG CREDIT TICKET (" + std::to_string(cred_count) + "x) .....: R$ " + domain::LedgerEngine::format_currency(avg_ticket_cred, false), cred_st);
    buf.put_text(4, top_y + 8, "AVG DEBIT TICKET  (" + std::to_string(deb_count) + "x) .....: R$ " + domain::LedgerEngine::format_currency(avg_ticket_deb, false), deb_st);
    buf.put_text(4, top_y + 9, "LARGEST SINGLE DEPOSIT ......: R$ " + domain::LedgerEngine::format_currency(max_cred, false), cred_st);
    buf.put_text(4, top_y + 10, "LARGEST SINGLE WITHDRAWAL ...: R$ " + domain::LedgerEngine::format_currency(max_deb, false), deb_st);

    // Visual Gauge Bar for Liquidity Coverage + BACEN SELIC Daily Yield & PTAX Valuation
    if (top_y + 13 < bot_y) {
        const auto& bc = engine_.bacen_indicators();
        double daily_factor = std::pow(1.0 + (bc.selic_meta_aa / 100.0), 1.0 / 252.0) - 1.0;
        int64_t daily_selic_cents = static_cast<int64_t>(std::llround(static_cast<double>(std::max<int64_t>(0, summary_.closing_balance_cents)) * daily_factor));
        int64_t usd_equiv_cents = static_cast<int64_t>(std::llround(static_cast<double>(summary_.closing_balance_cents) / std::max(0.01, bc.usd_ptax)));

        std::ostringstream selic_ss, usd_ss;
        selic_ss << "SELIC TARGET (SGS 432): " << std::fixed << std::setprecision(2) << bc.selic_meta_aa
                 << "% p.a. | DAILY YIELD (252 BD): +R$ " << domain::LedgerEngine::format_currency(daily_selic_cents, false);
        usd_ss << "PTAX FX EQUIV (SGS 1 @ R$ " << std::fixed << std::setprecision(4) << bc.usd_ptax
               << "): US$ " << domain::LedgerEngine::format_currency(usd_equiv_cents, false);

        buf.draw_hline_single(3, top_y + 11, split_x - 5, dim_st, false);
        buf.put_text(4, top_y + 12, selic_ss.str(), cred_st, split_x - 6);
        buf.put_text(4, top_y + 13, usd_ss.str(), accent_st, split_x - 6);
    }

    // Right Box: Calendar Activity Heatmap (Days 01..31) + Conciliation Gauge
    int rx = split_x + 1;
    int rw = w - rx - 3;
    buf.draw_single_box(rx, top_y, rw, panel_h, border_st, norm_st, true);
    buf.put_text(rx + 2, top_y, "[ MONTHLY ACTIVITY HEATMAP (DAYS 01-31) ]", bright_st);

    buf.put_text(rx + 3, top_y + 2, "TRANSACTION DENSITY (DAYS 01 TO 31):", norm_st);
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
    buf.put_text(rx + 3, top_y + 10, "LEGEND: \xE2\x96\x91\xE2\x96\x91=0   \xE2\x96\x92\xE2\x96\x92=1   \xE2\x96\x93\xE2\x96\x93=2   \xE2\x96\x88\xE2\x96\x88=3+ ENTRIES", accent_st);

    // Reconciliation Status (POSTED vs UNPOSTED)
    if (top_y + 14 <= bot_y) {
        buf.draw_hline_single(rx + 1, top_y + 11, rw - 2, dim_st, false);
        size_t posted_n = summary_.total_entries >= summary_.unposted_entries
                              ? (summary_.total_entries - summary_.unposted_entries)
                              : 0;
        int post_pct = summary_.total_entries > 0
                           ? static_cast<int>((posted_n * 100) / summary_.total_entries)
                           : 100;
        buf.put_text(rx + 3, top_y + 12, "LEDGER RECONCILIATION RATE (POSTED): " + std::to_string(post_pct) + "%", bright_st);
        buf.put_text(rx + 3, top_y + 13,
            "POSTED: " + std::to_string(posted_n) + "  |  OPEN BATCH (UNPOSTED): " + std::to_string(summary_.unposted_entries),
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
    buf.put_text(4, top_y, "[ BACEN GROUP BREAKDOWN & PCAM240 AUDIT ]", bright_st);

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

    draw_bar_row(top_y + 2, "GROUP 01 (DOMESTIC CASH / CHECKING):", pct01, vol_grp01, cred_st);
    draw_bar_row(top_y + 4, "GROUP 46 (FOREIGN TIR / PCAM240 FX):", pct46, vol_grp46, accent_st);
    draw_bar_row(top_y + 6, "GROUP 11 (PESP580 BANKING FEES):", pct11, vol_grp11, deb_st);

    buf.draw_hline_single(3, top_y + 8, split_x - 5, dim_st, false);
    buf.put_text(4, top_y + 9,  "DOUBLE-ENTRY TRANSFER AUDIT (TRF300):", bright_st);
    int64_t trf_diff = trf_credits - trf_debits;
    buf.put_text(4, top_y + 10, "  DEBIT vs CREDIT CHECKSUM: " +
        std::string(trf_diff == 0 ? "R$ 0.00 [100% INTEGRITY OK]" : "DISCREPANCY DETECTED!"),
        trf_diff == 0 ? cred_st : deb_st);

    if (top_y + 13 <= bot_y) {
        const auto& bc = engine_.bacen_indicators();
        buf.draw_hline_single(3, top_y + 11, split_x - 5, dim_st, false);
        std::string api_hdr = std::string("BACEN REST API (API.BCB.GOV.BR) ") +
                              (bc.live_synced ? "[ONLINE SYNC @ " + bc.last_sync_time + "]" : "[LOCAL CACHE - PRESS B TO SYNC]");
        buf.put_text(4, top_y + 12, api_hdr, bc.live_synced ? cred_st : accent_st, split_x - 6);

        std::ostringstream l1, l2;
        l1 << "  [1] USD PTAX (SGS 1)  : R$ " << std::fixed << std::setprecision(4) << bc.usd_ptax
           << " (" << bc.usd_date << ") | EUR (21619): R$ " << bc.eur_ptax;
        l2 << "  [2] SELIC TARGET (432): " << std::fixed << std::setprecision(2) << bc.selic_meta_aa
           << "% p.a. | [3] MONTHLY IPCA (433): " << bc.ipca_mensal << "% (" << bc.ipca_date << ")";
        buf.put_text(4, top_y + 13, l1.str(), bright_st, split_x - 6);
        if (top_y + 14 < bot_y) {
            buf.put_text(4, top_y + 14, l2.str(), accent_st, split_x - 6);
        }
    }

    // Right Box: Client Custody Ranking & Resident vs Non-Resident Exposure (O(1) cached)
    int rx = split_x + 1;
    int rw = w - rx - 3;
    buf.draw_single_box(rx, top_y, rw, panel_h, border_st, norm_st, true);
    buf.put_text(rx + 2, top_y, "[ CLIENT CUSTODY RANKING (VAULT SHARE) ]", bright_st);

    ensure_analytics_cache();
    const auto& ranking = cached_custody_ranking_;
    const int64_t total_positive_custody = cached_total_positive_custody_;
    const int64_t resident_custody = cached_resident_custody_;
    const int64_t non_resident_custody = cached_non_resident_custody_;

    int ry = top_y + 2;
    for (size_t i = 0; i < ranking.size() && ry + 1 < top_y + panel_h - 4; ++i) {
        const auto& item = ranking[i];
        int share_pct = (total_positive_custody > 0 && item.bal > 0)
                            ? static_cast<int>((item.bal * 100) / total_positive_custody)
                            : 0;
        std::string title = std::to_string(i + 1) + ". ACCT " + item.acc.account_number + " " + item.acc.name.substr(0, 22);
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
            "RESIDENT CUSTODY (BR)        : R$ " + domain::LedgerEngine::format_currency(resident_custody, false), norm_st, rw - 5);
        buf.put_text(rx + 3, exp_y + 1,
            "FOREIGN CUSTODY (PCAM240)    : R$ " + domain::LedgerEngine::format_currency(non_resident_custody, false), accent_st, rw - 5);
    }
}

} // namespace jmoney::tui
