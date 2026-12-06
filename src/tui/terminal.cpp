#include "tui/terminal.hpp"

#include <algorithm>
#include <cstdio>
#include <iostream>
#include <sstream>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <conio.h>
#elif !defined(__EMSCRIPTEN__)
#include <csignal>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace jmoney::tui {

namespace {

// Extracts next UTF-8 codepoint sequence from string_view and advances index
std::string_view next_utf8_glyph(std::string_view sv, size_t& idx) {
    if (idx >= sv.size()) return {};
    unsigned char c = static_cast<unsigned char>(sv[idx]);
    size_t len = 1;
    if ((c & 0x80) == 0x00) len = 1;
    else if ((c & 0xE0) == 0xC0) len = 2;
    else if ((c & 0xF0) == 0xE0) len = 3;
    else if ((c & 0xF8) == 0xF0) len = 4;

    if (idx + len > sv.size()) len = 1;
    std::string_view out = sv.substr(idx, len);
    idx += len;
    return out;
}

size_t utf8_col_length(std::string_view sv) {
    size_t idx = 0;
    size_t cols = 0;
    while (idx < sv.size()) {
        next_utf8_glyph(sv, idx);
        ++cols;
    }
    return cols;
}

} // namespace

ScreenBuffer::ScreenBuffer(int width, int height)
    : width_(std::max(40, width)), height_(std::max(15, height)),
      cells_(static_cast<size_t>(width_) * static_cast<size_t>(height_)) {}

void ScreenBuffer::resize(int width, int height) {
    width_ = std::max(40, width);
    height_ = std::max(15, height);
    cells_.assign(static_cast<size_t>(width_) * static_cast<size_t>(height_), Cell{});
    prev_cells_.clear();
}

void ScreenBuffer::clear(const Style& default_style) {
    Cell blank{};
    blank.style = default_style;
    std::fill(cells_.begin(), cells_.end(), blank);
}

void ScreenBuffer::put_glyph(int x, int y, std::string_view utf8_glyph, const Style& style) {
    if (x < 0 || x >= width_ || y < 0 || y >= height_) return;
    auto& cell = cells_[static_cast<size_t>(y) * static_cast<size_t>(width_) + static_cast<size_t>(x)];
    cell.glyph.assign(utf8_glyph);
    cell.style = style;
}

void ScreenBuffer::put_text(int x, int y, std::string_view ascii_or_utf8, const Style& style, int max_cols) {
    if (y < 0 || y >= height_) return;
    size_t idx = 0;
    int col = 0;
    while (idx < ascii_or_utf8.size()) {
        if (max_cols >= 0 && col >= max_cols) break;
        auto glyph = next_utf8_glyph(ascii_or_utf8, idx);
        int cx = x + col;
        if (cx >= width_) break;
        if (cx >= 0) {
            put_glyph(cx, y, glyph, style);
        }
        ++col;
    }
}

void ScreenBuffer::put_text_right(int right_x, int y, std::string_view text, const Style& style) {
    int len = static_cast<int>(utf8_col_length(text));
    put_text(right_x - len + 1, y, text, style);
}

void ScreenBuffer::fill_rect(int x, int y, int w, int h, std::string_view glyph, const Style& style) {
    for (int row = y; row < y + h; ++row) {
        if (row < 0 || row >= height_) continue;
        for (int col = x; col < x + w; ++col) {
            if (col < 0 || col >= width_) continue;
            put_glyph(col, row, glyph, style);
        }
    }
}

void ScreenBuffer::draw_double_box(int x, int y, int w, int h, const Style& border_style, const Style& fill_style, bool clear_inside) {
    if (w < 2 || h < 2) return;
    if (clear_inside) {
        fill_rect(x + 1, y + 1, w - 2, h - 2, " ", fill_style);
    }
    // UTF-8 double box characters: ╔ ╗ ╚ ╝ ═ ║
    put_glyph(x, y, "\xE2\x95\x94", border_style);
    put_glyph(x + w - 1, y, "\xE2\x95\x97", border_style);
    put_glyph(x, y + h - 1, "\xE2\x95\x9A", border_style);
    put_glyph(x + w - 1, y + h - 1, "\xE2\x95\x9D", border_style);

    for (int cx = x + 1; cx < x + w - 1; ++cx) {
        put_glyph(cx, y, "\xE2\x95\x90", border_style);
        put_glyph(cx, y + h - 1, "\xE2\x95\x90", border_style);
    }
    for (int cy = y + 1; cy < y + h - 1; ++cy) {
        put_glyph(x, cy, "\xE2\x95\x91", border_style);
        put_glyph(x + w - 1, cy, "\xE2\x95\x91", border_style);
    }
}

void ScreenBuffer::draw_single_box(int x, int y, int w, int h, const Style& border_style, const Style& fill_style, bool clear_inside) {
    if (w < 2 || h < 2) return;
    if (clear_inside) {
        fill_rect(x + 1, y + 1, w - 2, h - 2, " ", fill_style);
    }
    // UTF-8 single box characters: ┌ ┐ └ ┘ ─ │
    put_glyph(x, y, "\xE2\x94\x8C", border_style);
    put_glyph(x + w - 1, y, "\xE2\x94\x90", border_style);
    put_glyph(x, y + h - 1, "\xE2\x94\x94", border_style);
    put_glyph(x + w - 1, y + h - 1, "\xE2\x94\x98", border_style);

    for (int cx = x + 1; cx < x + w - 1; ++cx) {
        put_glyph(cx, y, "\xE2\x94\x80", border_style);
        put_glyph(cx, y + h - 1, "\xE2\x94\x80", border_style);
    }
    for (int cy = y + 1; cy < y + h - 1; ++cy) {
        put_glyph(x, cy, "\xE2\x94\x82", border_style);
        put_glyph(x + w - 1, cy, "\xE2\x94\x82", border_style);
    }
}

void ScreenBuffer::draw_ascii_box(int x, int y, int w, int h, const Style& border_style, const Style& fill_style, bool clear_inside) {
    if (w < 2 || h < 2) return;
    if (clear_inside) {
        fill_rect(x + 1, y + 1, w - 2, h - 2, " ", fill_style);
    }
    put_glyph(x, y, "+", border_style);
    put_glyph(x + w - 1, y, "+", border_style);
    put_glyph(x, y + h - 1, "+", border_style);
    put_glyph(x + w - 1, y + h - 1, "+", border_style);

    for (int cx = x + 1; cx < x + w - 1; ++cx) {
        put_glyph(cx, y, "-", border_style);
        put_glyph(cx, y + h - 1, "-", border_style);
    }
    for (int cy = y + 1; cy < y + h - 1; ++cy) {
        put_glyph(x, cy, "|", border_style);
        put_glyph(x + w - 1, cy, "|", border_style);
    }
}

void ScreenBuffer::draw_hline_double(int x, int y, int w, const Style& border_style, bool connect_edges) {
    if (w < 2) return;
    if (connect_edges) {
        // ╠ and ╣
        put_glyph(x, y, "\xE2\x95\xA0", border_style);
        put_glyph(x + w - 1, y, "\xE2\x95\xA3", border_style);
        for (int cx = x + 1; cx < x + w - 1; ++cx) {
            put_glyph(cx, y, "\xE2\x95\x90", border_style);
        }
    } else {
        for (int cx = x; cx < x + w; ++cx) {
            put_glyph(cx, y, "\xE2\x95\x90", border_style);
        }
    }
}

void ScreenBuffer::draw_hline_single(int x, int y, int w, const Style& border_style, bool connect_edges) {
    if (w < 2) return;
    if (connect_edges) {
        // ╟ and ╢
        put_glyph(x, y, "\xE2\x95\x9F", border_style);
        put_glyph(x + w - 1, y, "\xE2\x95\xA2", border_style);
        for (int cx = x + 1; cx < x + w - 1; ++cx) {
            put_glyph(cx, y, "\xE2\x94\x80", border_style);
        }
    } else {
        for (int cx = x; cx < x + w; ++cx) {
            put_glyph(cx, y, "\xE2\x94\x80", border_style);
        }
    }
}

void ScreenBuffer::apply_scanlines(const Rgb& primary_bg, const Rgb& scanline_bg, int sweep_row) {
    for (int y = 0; y < height_ - 1; ++y) {
        bool is_scan = (y % 2 == 1);
        bool is_sweep = (y == sweep_row);
        if (!is_scan && !is_sweep) continue;

        for (int x = 0; x < width_; ++x) {
            auto& cell = cells_[static_cast<size_t>(y) * static_cast<size_t>(width_) + static_cast<size_t>(x)];
            if (cell.style.bg == primary_bg) {
                if (is_sweep) {
                    cell.style.bg = Rgb{
                        static_cast<uint8_t>(std::min(255, static_cast<int>(scanline_bg.r) + 6)),
                        static_cast<uint8_t>(std::min(255, static_cast<int>(scanline_bg.g) + 14)),
                        static_cast<uint8_t>(std::min(255, static_cast<int>(scanline_bg.b) + 6))
                    };
                } else {
                    cell.style.bg = scanline_bg;
                }
            }
        }
    }
}

std::string ScreenBuffer::render_ansi() const {
    std::string out;
    out.reserve(static_cast<size_t>(width_) * static_cast<size_t>(height_) * 12);
    // Re-assert window title + icon via OSC 0 on full render
    out.append("\x1b]0;\xF0\x9F\x8F\xA6 JMONEY // JMONEY BANK S.A. [ULTRA-LEDGER & SISBACEN v2.10.04]\x07");
    out.append("\x1b[H"); // Cursor home (top-left)

    Style current_style{};
    bool first = true;

    for (int y = 0; y < height_; ++y) {
        for (int x = 0; x < width_; ++x) {
            const auto& cell = cells_[static_cast<size_t>(y) * static_cast<size_t>(width_) + static_cast<size_t>(x)];
            if (first || !(cell.style == current_style)) {
                current_style = cell.style;
                first = false;
                char buf[64];
                std::snprintf(
                    buf, sizeof(buf),
                    "\x1b[%s38;2;%u;%u;%um\x1b[48;2;%u;%u;%um",
                    current_style.bold ? "1;" : "22;",
                    current_style.fg.r, current_style.fg.g, current_style.fg.b,
                    current_style.bg.r, current_style.bg.g, current_style.bg.b
                );
                out.append(buf);
            }
            out.append(cell.glyph.view());
        }
        if (y + 1 < height_) {
            out.append("\r\n");
        }
    }
    out.append("\x1b[0m");
    return out;
}

std::string_view ScreenBuffer::render_ansi_diff_view() {
    if (prev_cells_.size() != cells_.size()) {
        prev_cells_ = cells_;
        diff_scratch_ = render_ansi();
        return diff_scratch_;
    }

    diff_scratch_.clear();

    Style current_style{};
    bool style_valid = false;
    int cur_x = -1;
    int cur_y = -1;

    for (int y = 0; y < height_; ++y) {
        for (int x = 0; x < width_; ++x) {
            size_t idx = static_cast<size_t>(y) * static_cast<size_t>(width_) + static_cast<size_t>(x);
            const auto& cell = cells_[idx];
            if (cell == prev_cells_[idx]) {
                continue;
            }
            if (diff_scratch_.capacity() < 1024) {
                diff_scratch_.reserve(1024);
            }
            prev_cells_[idx] = cell;

            if (cur_y != y || cur_x != x) {
                char pos_buf[32];
                std::snprintf(pos_buf, sizeof(pos_buf), "\x1b[%d;%dH", y + 1, x + 1);
                diff_scratch_.append(pos_buf);
                cur_y = y;
                cur_x = x;
            }

            if (!style_valid || !(cell.style == current_style)) {
                current_style = cell.style;
                style_valid = true;
                char st_buf[64];
                std::snprintf(
                    st_buf, sizeof(st_buf),
                    "\x1b[%s38;2;%u;%u;%um\x1b[48;2;%u;%u;%um",
                    current_style.bold ? "1;" : "22;",
                    current_style.fg.r, current_style.fg.g, current_style.fg.b,
                    current_style.bg.r, current_style.bg.g, current_style.bg.b
                );
                diff_scratch_.append(st_buf);
            }

            diff_scratch_.append(cell.glyph.view());
            cur_x++;
        }
    }

    if (!diff_scratch_.empty()) {
        diff_scratch_.append("\x1b[0m");
    }
    return diff_scratch_;
}

std::string ScreenBuffer::render_ansi_diff() {
    return std::string(render_ansi_diff_view());
}

const ThemePalette& Terminal::get_palette(ThemeId id) {
    // 1. ULTRA-LEDGER Green CRT (Images 1 & 3)
    static const ThemePalette kUltraGreen{
        "CRT PHOSPHOR GREEN (ULTRA-LEDGER 1988)",
        Rgb{4, 14, 6},       // bg_primary: Deep CRT black-green
        Rgb{7, 24, 10},      // bg_panel: Subtle scanline / header tint
        Rgb{36, 245, 96},    // bg_highlight: Bright phosphor green bar
        Rgb{4, 16, 6},       // fg_highlight: Dark text on bright bar
        Rgb{36, 232, 92},    // fg_primary: Classic P1 Phosphor green
        Rgb{140, 255, 175},  // fg_bright: High-intensity green glow
        Rgb{18, 125, 48},    // fg_dim: Dim phosphor grid/border
        Rgb{70, 255, 130},   // fg_accent: Emphasized labels
        Rgb{120, 255, 160},  // fg_credit: Bright phosphor green for credits
        Rgb{255, 195, 55},   // fg_debit: Warm amber-green contrast for debits
        Rgb{230, 152, 18},   // modal_bg: Image 2 Cyber-Amber Lockdown modal
        Rgb{20, 12, 0},      // modal_fg: Crisp dark text on Amber modal
        Rgb{255, 215, 90}    // modal_border
    };

    // 2. SISBACEN EXTRA! 3270 Blue (Images 4 & 5)
    static const ThemePalette kSisbacenBlue{
        "SISBACEN 3270 NAVY (BACEN DEINF/PCAM240)",
        Rgb{0, 12, 135},     // bg_primary: Authentic Sisbacen Navy Blue
        Rgb{0, 24, 165},     // bg_panel: Slightly lighter navy bar
        Rgb{0, 225, 255},    // bg_highlight: Bright Cyan cursor bar
        Rgb{0, 10, 110},     // fg_highlight: Navy text on Cyan bar
        Rgb{65, 225, 255},   // fg_primary: Sisbacen Cyan labels & text
        Rgb{255, 255, 255},  // fg_bright: Crisp 3270 White field values
        Rgb{35, 130, 215},   // fg_dim: Dashed separator blue-cyan
        Rgb{255, 240, 90},   // fg_accent: Yellow 3270 status/warnings
        Rgb{110, 255, 145},  // fg_credit: 3270 Green for Credit
        Rgb{255, 135, 135},  // fg_debit: 3270 Soft Red/Coral for Debit
        Rgb{230, 152, 18},   // modal_bg: Amber Alert / Security box
        Rgb{18, 10, 0},      // modal_fg
        Rgb{255, 220, 100}   // modal_border
    };

    // 3. CYBER-AMBER P3 Phosphor (Image 2)
    static const ThemePalette kCyberAmber{
        "CYBER-PUNK AMBER CRT (GLOBAL_NET v2.04)",
        Rgb{16, 10, 2},      // bg_primary: Deep amber-black CRT
        Rgb{28, 17, 4},      // bg_panel: Scanline amber tint
        Rgb{245, 168, 24},   // bg_highlight: Bright gold-amber bar
        Rgb{18, 10, 0},      // fg_highlight: Black on amber
        Rgb{238, 162, 28},   // fg_primary: P3 Amber phosphor
        Rgb{255, 222, 120},  // fg_bright: High-intensity gold
        Rgb{135, 85, 14},    // fg_dim: Dim amber grid/hex dump
        Rgb{255, 195, 65},   // fg_accent: Bright amber labels
        Rgb{255, 225, 115},  // fg_credit: Bright gold
        Rgb{255, 115, 55},   // fg_debit: Orange-red debit
        Rgb{235, 158, 20},   // modal_bg: Security Critical Amber block
        Rgb{18, 10, 0},      // modal_fg
        Rgb{255, 225, 110}   // modal_border
    };

    // 4. BLOOMBERG PROFESSIONAL TERMINAL (Pitch Black + Amber #FF9900 + Cyan #00B4D8 + Financial Green/Red)
    static const ThemePalette kBloombergTerminal{
        "BLOOMBERG PROFESSIONAL (BBG WALL ST)",
        Rgb{0, 0, 0},        // bg_primary: Pure Bloomberg Pitch Black (#000000)
        Rgb{14, 20, 34},     // bg_panel: Deep Bloomberg Slate-Navy modal/panel (#0E1422)
        Rgb{255, 148, 0},    // bg_highlight: Iconic Bloomberg Amber-Orange cursor bar (#FF9400)
        Rgb{0, 0, 0},        // fg_highlight: Crisp black text on Bloomberg Orange bar
        Rgb{255, 160, 20},   // fg_primary: Classic Bloomberg Amber text (#FFA014)
        Rgb{255, 245, 220},  // fg_bright: Institutional Warm White headers & balances
        Rgb{55, 85, 125},    // fg_dim: Subtle steel-blue terminal grid/box borders
        Rgb{0, 195, 255},    // fg_accent: Bloomberg Electric Cyan ticker/function tags (#00C3FF)
        Rgb{0, 230, 118},    // fg_credit: Wall Street Uptick Green (#00E676)
        Rgb{255, 68, 58},    // fg_debit: Wall Street Downtick Crimson Red (#FF443A)
        Rgb{180, 25, 25},    // modal_bg: Bloomberg Red Alert / Halt banner
        Rgb{255, 255, 255},  // modal_fg: Crisp white on Red Alert
        Rgb{255, 160, 20}    // modal_border: Bloomberg Amber border
    };

    switch (id) {
        case ThemeId::SisbacenBlue: return kSisbacenBlue;
        case ThemeId::CyberAmber: return kCyberAmber;
        case ThemeId::BloombergTerminal: return kBloombergTerminal;
        case ThemeId::UltraLedgerGreen:
        default: return kUltraGreen;
    }
}

Terminal::Terminal() {
    init_os_terminal();
}

Terminal::~Terminal() {
    restore_os_terminal();
}

#ifdef _WIN32
static DWORD g_orig_out_mode = 0;
static DWORD g_orig_in_mode = 0;
static UINT g_orig_cp = 0;
static bool g_console_initialized = false;

void Terminal::init_os_terminal() {
    g_orig_cp = GetConsoleOutputCP();
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleCP(CP_UTF8);

    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut != INVALID_HANDLE_VALUE && GetConsoleMode(hOut, &g_orig_out_mode)) {
        DWORD outMode = g_orig_out_mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING | DISABLE_NEWLINE_AUTO_RETURN;
        SetConsoleMode(hOut, outMode);
        g_console_initialized = true;
    }

    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
    if (hIn != INVALID_HANDLE_VALUE && GetConsoleMode(hIn, &g_orig_in_mode)) {
        DWORD inMode = g_orig_in_mode & ~(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT);
        SetConsoleMode(hIn, inMode);
    }

    // Set custom JMoney Icon on the Console Window
    HWND hwnd = GetConsoleWindow();
    if (hwnd != nullptr) {
        HINSTANCE hInst = GetModuleHandleW(nullptr);
        HICON hIconBig = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 32, 32, LR_SHARED));
        HICON hIconSm  = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(1), IMAGE_ICON, 16, 16, LR_SHARED));
        if (!hIconBig) {
            hIconBig = static_cast<HICON>(LoadImageW(nullptr, L"assets\\jmoney.ico", IMAGE_ICON, 32, 32, LR_LOADFROMFILE));
            hIconSm  = static_cast<HICON>(LoadImageW(nullptr, L"assets\\jmoney.ico", IMAGE_ICON, 16, 16, LR_LOADFROMFILE));
        }
        if (hIconBig) SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(hIconBig));
        if (hIconSm)  SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(hIconSm));
    }

    // Enter alternate screen buffer, hide cursor, and set initial Bank title + icon
    std::fwrite("\x1b[?1049h\x1b[?25l\x1b[2J", 1, 16, stdout);
    std::fflush(stdout);
    set_window_title("\xF0\x9F\x8F\xA6 JMONEY // JMONEY BANK S.A. [ULTRA-LEDGER & SISBACEN v2.10.04]");
}

void Terminal::set_window_title(std::string_view title) {
    std::string t(title);
    int wlen = MultiByteToWideChar(CP_UTF8, 0, t.data(), static_cast<int>(t.size()), nullptr, 0);
    if (wlen > 0) {
        std::wstring wt(static_cast<size_t>(wlen), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, t.data(), static_cast<int>(t.size()), wt.data(), wlen);
        SetConsoleTitleW(wt.c_str());
    } else {
        SetConsoleTitleA(t.c_str());
    }
    std::string osc = "\x1b]0;" + t + "\x07\x1b]2;" + t + "\x07";
    std::fwrite(osc.data(), 1, osc.size(), stdout);
    std::fflush(stdout);
}

void Terminal::restore_os_terminal() {
    std::fwrite("\x1b[0m\x1b[?25h\x1b[?1049l", 1, 18, stdout);
    std::fflush(stdout);

    if (g_console_initialized) {
        HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
        SetConsoleMode(hOut, g_orig_out_mode);
        HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
        SetConsoleMode(hIn, g_orig_in_mode);
        if (g_orig_cp != 0) {
            SetConsoleOutputCP(g_orig_cp);
        }
    }
}

std::pair<int, int> Terminal::get_size() const {
    CONSOLE_SCREEN_BUFFER_INFO csbi{};
    HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
    if (hOut != INVALID_HANDLE_VALUE && GetConsoleScreenBufferInfo(hOut, &csbi)) {
        int w = csbi.srWindow.Right - csbi.srWindow.Left + 1;
        int h = csbi.srWindow.Bottom - csbi.srWindow.Top + 1;
        if (w >= 60 && h >= 20) {
            return {w, h};
        }
    }
    return {104, 32};
}

bool Terminal::consume_resize_event() const noexcept {
    return false;
}

KeyEvent Terminal::read_key(int timeout_ms) const {
    HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
    if (timeout_ms > 0 && hIn != INVALID_HANDLE_VALUE) {
        WaitForSingleObject(hIn, static_cast<DWORD>(timeout_ms));
    }

    if (!_kbhit()) {
        return KeyEvent{};
    }

    int ch = _getch();
    if (ch == 0 || ch == 0xE0) {
        int ext = _getch();
        switch (ext) {
            case 59: return {KeyCode::F1, 0, false, false};
            case 60: return {KeyCode::F2, 0, false, false};
            case 61: return {KeyCode::F3, 0, false, false};
            case 62: return {KeyCode::F4, 0, false, false};
            case 63: return {KeyCode::F5, 0, false, false};
            case 64: return {KeyCode::F6, 0, false, false};
            case 65: return {KeyCode::F7, 0, false, false};
            case 66: return {KeyCode::F8, 0, false, false};
            case 67: return {KeyCode::F9, 0, false, false};
            case 68: return {KeyCode::F10, 0, false, false};
            case 133: return {KeyCode::F11, 0, false, false};
            case 134: return {KeyCode::F12, 0, false, false};
            case 72: return {KeyCode::Up, 0, false, false};
            case 80: return {KeyCode::Down, 0, false, false};
            case 75: return {KeyCode::Left, 0, false, false};
            case 77: return {KeyCode::Right, 0, false, false};
            case 71: return {KeyCode::Home, 0, false, false};
            case 79: return {KeyCode::End, 0, false, false};
            case 73: return {KeyCode::PageUp, 0, false, false};
            case 81: return {KeyCode::PageDown, 0, false, false};
            case 82: return {KeyCode::Insert, 0, false, false};
            case 83: return {KeyCode::Delete, 0, false, false};
            case 15: return {KeyCode::ShiftTab, 0, false, false};
            default: return KeyEvent{};
        }
    }

    if (ch == 27) {
        // Check if ANSI escape sequence follows immediately
        if (!_kbhit()) {
            return {KeyCode::Escape, 0, false, false};
        }
        int next1 = _getch();
        if (next1 == '[' || next1 == 'O') {
            int next2 = _getch();
            if (next1 == '[') {
                switch (next2) {
                    case 'A': return {KeyCode::Up, 0, false, false};
                    case 'B': return {KeyCode::Down, 0, false, false};
                    case 'C': return {KeyCode::Right, 0, false, false};
                    case 'D': return {KeyCode::Left, 0, false, false};
                    case 'H': return {KeyCode::Home, 0, false, false};
                    case 'F': return {KeyCode::End, 0, false, false};
                    case 'Z': return {KeyCode::ShiftTab, 0, false, false};
                    default: break;
                }
            } else if (next1 == 'O') {
                switch (next2) {
                    case 'P': return {KeyCode::F1, 0, false, false};
                    case 'Q': return {KeyCode::F2, 0, false, false};
                    case 'R': return {KeyCode::F3, 0, false, false};
                    case 'S': return {KeyCode::F4, 0, false, false};
                    default: break;
                }
            }
        }
        return {KeyCode::Escape, 0, false, false};
    }

    if (ch == '\r' || ch == '\n') return {KeyCode::Enter, 0, false, false};
    if (ch == '\b' || ch == 127) return {KeyCode::Backspace, 0, false, false};
    if (ch == '\t') return {KeyCode::Tab, 0, false, false};

    if (ch >= 1 && ch <= 26) {
        return {KeyCode::Char, static_cast<char>('A' + ch - 1), false, true};
    }

    if (ch >= 32 && ch <= 126) {
        return {KeyCode::Char, static_cast<char>(ch), false, false};
    }

    return KeyEvent{};
}

#elif defined(__EMSCRIPTEN__)
void Terminal::init_os_terminal() {}
void Terminal::restore_os_terminal() {}
std::pair<int, int> Terminal::get_size() const { return {104, 32}; }
bool Terminal::consume_resize_event() const noexcept { return false; }
KeyEvent Terminal::read_key(int /*timeout_ms*/) const { return KeyEvent{}; }
void Terminal::set_window_title(std::string_view /*title*/) {}
#else
static struct termios g_orig_termios;
static volatile sig_atomic_t g_termios_saved = 0;
static volatile sig_atomic_t g_winch_received = 0;

static void handle_winch_signal(int /*sig*/) {
    g_winch_received = 1;
}

static void handle_exit_signal(int sig) {
    constexpr char kRestoreSeq[] = "\x1b[?1006l\x1b[?1000l\x1b[0m\x1b[?25h\x1b[?1049l";
    [[maybe_unused]] ssize_t ignored = ::write(STDOUT_FILENO, kRestoreSeq, sizeof(kRestoreSeq) - 1);
    if (g_termios_saved) {
        ::tcsetattr(STDIN_FILENO, TCSAFLUSH, &g_orig_termios);
    }
    std::_Exit(128 + sig);
}

void Terminal::init_os_terminal() {
    if (tcgetattr(STDIN_FILENO, &g_orig_termios) == 0) {
        g_termios_saved = 1;
        struct termios raw = g_orig_termios;
        raw.c_lflag &= ~(ECHO | ICANON | ISIG | IEXTEN);
        raw.c_iflag &= ~(IXON | ICRNL | BRKINT | INPCK | ISTRIP);
        raw.c_cflag |= (CS8);
        raw.c_cc[VMIN] = 0;
        raw.c_cc[VTIME] = 0;
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &raw);
    }
    std::signal(SIGINT, handle_exit_signal);
    std::signal(SIGTERM, handle_exit_signal);
#ifdef SIGWINCH
    std::signal(SIGWINCH, handle_winch_signal);
#endif

    // Alternate screen buffer, hide cursor, clear, and enable SGR mouse wheel tracking
    constexpr char kInitSeq[] = "\x1b[?1049h\x1b[?25l\x1b[2J\x1b[H\x1b[?1000h\x1b[?1006h";
    std::fwrite(kInitSeq, 1, sizeof(kInitSeq) - 1, stdout);
    std::fflush(stdout);
    set_window_title("\xF0\x9F\x8F\xA6 JMONEY // JMONEY BANK S.A. [ULTRA-LEDGER & SISBACEN v2.10.04]");
}

void Terminal::restore_os_terminal() {
    constexpr char kRestoreSeq[] = "\x1b[?1006l\x1b[?1000l\x1b[0m\x1b[?25h\x1b[?1049l";
    std::fwrite(kRestoreSeq, 1, sizeof(kRestoreSeq) - 1, stdout);
    std::fflush(stdout);
    if (g_termios_saved) {
        tcsetattr(STDIN_FILENO, TCSAFLUSH, &g_orig_termios);
    }
}

std::pair<int, int> Terminal::get_size() const {
    struct winsize ws{};
    if (ioctl(STDOUT_FILENO, TIOCGWINSZ, &ws) == 0 && ws.ws_col >= 60 && ws.ws_row >= 20) {
        return {ws.ws_col, ws.ws_row};
    }
    return {104, 32};
}

bool Terminal::consume_resize_event() const noexcept {
    if (g_winch_received) {
        g_winch_received = 0;
        return true;
    }
    return false;
}

namespace {

bool wait_stdin_ready(int timeout_ms) {
    fd_set set;
    FD_ZERO(&set);
    FD_SET(STDIN_FILENO, &set);
    struct timeval tv{};
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;
    return select(STDIN_FILENO + 1, &set, nullptr, nullptr, &tv) > 0;
}

int read_byte_timeout(int timeout_ms) {
    if (!wait_stdin_ready(timeout_ms)) {
        return -1;
    }
    unsigned char ch = 0;
    if (read(STDIN_FILENO, &ch, 1) == 1) {
        return static_cast<int>(ch);
    }
    return -1;
}

KeyEvent parse_csi_sequence() {
    std::string seq;
    while (seq.size() < 16) {
        int b = read_byte_timeout(15);
        if (b < 0) break;
        char c = static_cast<char>(b);
        seq.push_back(c);
        // CSI final byte is in range 0x40 ('@') to 0x7E ('~')
        // Exception: Linux console `\x1b[[A`..`\x1b[[E` where the first `[` is intermediate
        if (seq.size() == 1 && c == '[') {
            continue;
        }
        if (c >= 0x40 && c <= 0x7E) {
            break;
        }
    }

    if (seq.empty()) {
        return {KeyCode::Escape, 0, false, false};
    }

    // SGR mouse events: \x1b[<btn;col;rowM (64=WheelUp, 65=WheelDown)
    if (seq[0] == '<' && (seq.back() == 'M' || seq.back() == 'm')) {
        size_t semi = seq.find(';');
        if (semi != std::string::npos && semi > 1) {
            std::string btn_str = seq.substr(1, semi - 1);
            if (btn_str == "64") return {KeyCode::WheelUp, 0, false, false};
            if (btn_str == "65") return {KeyCode::WheelDown, 0, false, false};
        }
        return KeyEvent{};
    }

    // Linux virtual console F1..F5: \x1b[[A .. \x1b[[E
    if (seq.size() == 2 && seq[0] == '[') {
        switch (seq[1]) {
            case 'A': return {KeyCode::F1, 0, false, false};
            case 'B': return {KeyCode::F2, 0, false, false};
            case 'C': return {KeyCode::F3, 0, false, false};
            case 'D': return {KeyCode::F4, 0, false, false};
            case 'E': return {KeyCode::F5, 0, false, false};
            default: return KeyEvent{};
        }
    }

    char final_char = seq.back();
    std::string params = seq.substr(0, seq.size() - 1);

    // Extract first numeric parameter before ';' if present (e.g., "15;2~" -> 15)
    int num_param = 0;
    if (!params.empty()) {
        size_t semi = params.find(';');
        std::string first_part = params.substr(0, semi);
        if (!first_part.empty() && std::all_of(first_part.begin(), first_part.end(), [](unsigned char ch) { return std::isdigit(ch); })) {
            try {
                num_param = std::stoi(first_part);
            } catch (...) {
                num_param = 0;
            }
        }
    }

    switch (final_char) {
        case 'A': return {KeyCode::Up, 0, false, false};
        case 'B': return {KeyCode::Down, 0, false, false};
        case 'C': return {KeyCode::Right, 0, false, false};
        case 'D': return {KeyCode::Left, 0, false, false};
        case 'H': return {KeyCode::Home, 0, false, false};
        case 'F': return {KeyCode::End, 0, false, false};
        case 'Z': return {KeyCode::ShiftTab, 0, false, false};
        case 'P': return {KeyCode::F1, 0, false, false};
        case 'Q': return {KeyCode::F2, 0, false, false};
        case 'R': return {KeyCode::F3, 0, false, false};
        case 'S': return {KeyCode::F4, 0, false, false};
        case '~':
            switch (num_param) {
                case 1: return {KeyCode::Home, 0, false, false};
                case 2: return {KeyCode::Insert, 0, false, false};
                case 3: return {KeyCode::Delete, 0, false, false};
                case 4: return {KeyCode::End, 0, false, false};
                case 5: return {KeyCode::PageUp, 0, false, false};
                case 6: return {KeyCode::PageDown, 0, false, false};
                case 7: return {KeyCode::Home, 0, false, false};
                case 8: return {KeyCode::End, 0, false, false};
                case 11: return {KeyCode::F1, 0, false, false};
                case 12: return {KeyCode::F2, 0, false, false};
                case 13: return {KeyCode::F3, 0, false, false};
                case 14: return {KeyCode::F4, 0, false, false};
                case 15: return {KeyCode::F5, 0, false, false};
                case 17: return {KeyCode::F6, 0, false, false};
                case 18: return {KeyCode::F7, 0, false, false};
                case 19: return {KeyCode::F8, 0, false, false};
                case 20: return {KeyCode::F9, 0, false, false};
                case 21: return {KeyCode::F10, 0, false, false};
                case 23: return {KeyCode::F11, 0, false, false};
                case 24: return {KeyCode::F12, 0, false, false};
                default: return KeyEvent{};
            }
        default:
            return KeyEvent{};
    }
}

KeyEvent parse_ss3_sequence() {
    int b = read_byte_timeout(15);
    if (b < 0) {
        return {KeyCode::Escape, 0, false, false};
    }
    switch (static_cast<char>(b)) {
        case 'A': return {KeyCode::Up, 0, false, false};
        case 'B': return {KeyCode::Down, 0, false, false};
        case 'C': return {KeyCode::Right, 0, false, false};
        case 'D': return {KeyCode::Left, 0, false, false};
        case 'H': return {KeyCode::Home, 0, false, false};
        case 'F': return {KeyCode::End, 0, false, false};
        case 'P': return {KeyCode::F1, 0, false, false};
        case 'Q': return {KeyCode::F2, 0, false, false};
        case 'R': return {KeyCode::F3, 0, false, false};
        case 'S': return {KeyCode::F4, 0, false, false};
        default: return KeyEvent{};
    }
}

} // namespace

KeyEvent Terminal::read_key(int timeout_ms) const {
    int first = read_byte_timeout(timeout_ms);
    if (first < 0) {
        return KeyEvent{};
    }

    unsigned char ch = static_cast<unsigned char>(first);
    if (ch == 27) {
        int next = read_byte_timeout(20);
        if (next < 0) {
            return {KeyCode::Escape, 0, false, false};
        }
        if (next == '[') {
            return parse_csi_sequence();
        }
        if (next == 'O') {
            return parse_ss3_sequence();
        }
        if (next >= 32 && next <= 126) {
            return {KeyCode::Char, static_cast<char>(next), true, false};
        }
        return {KeyCode::Escape, 0, false, false};
    }

    if (ch == '\r' || ch == '\n') return {KeyCode::Enter, 0, false, false};
    if (ch == 127 || ch == '\b') return {KeyCode::Backspace, 0, false, false};
    if (ch == '\t') return {KeyCode::Tab, 0, false, false};

    if (ch >= 1 && ch <= 26) {
        return {KeyCode::Char, static_cast<char>('A' + ch - 1), false, true};
    }

    if (ch >= 32 && ch <= 126) {
        return {KeyCode::Char, static_cast<char>(ch), false, false};
    }

    return KeyEvent{};
}

void Terminal::set_window_title(std::string_view title) {
    std::string t(title);
    std::string osc = "\x1b]0;" + t + "\x07\x1b]2;" + t + "\x07";
    std::fwrite(osc.data(), 1, osc.size(), stdout);
    std::fflush(stdout);
}
#endif

void Terminal::flush_frame(std::string_view ansi_payload) const {
    std::fwrite(ansi_payload.data(), 1, ansi_payload.size(), stdout);
    std::fflush(stdout);
}

} // namespace jmoney::tui
