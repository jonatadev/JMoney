#pragma once

#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace jmoney::tui {

enum class KeyCode {
    None = 0,
    Char,
    Enter,
    Escape,
    Backspace,
    Tab,
    ShiftTab,
    Up,
    Down,
    Left,
    Right,
    Home,
    End,
    PageUp,
    PageDown,
    Delete,
    Insert,
    F1,
    F2,
    F3,
    F4,
    F5,
    F6,
    F7,
    F8,
    F9,
    F10,
    F11,
    F12,
    WheelUp,
    WheelDown
};

struct KeyEvent {
    KeyCode code = KeyCode::None;
    char ch = '\0';
    bool alt = false;
    bool ctrl = false;
};

struct Rgb {
    uint8_t r = 0;
    uint8_t g = 0;
    uint8_t b = 0;
    constexpr bool operator==(const Rgb& o) const noexcept {
        return r == o.r && g == o.g && b == o.b;
    }
};

struct Style {
    Rgb fg{0, 255, 102};
    Rgb bg{5, 14, 7};
    bool bold = false;
    constexpr bool operator==(const Style& o) const noexcept {
        return fg == o.fg && bg == o.bg && bold == o.bold;
    }
};

enum class ThemeId : uint8_t {
    UltraLedgerGreen = 0, // P1 Phosphor Green CRT (Image 1 & 3)
    SisbacenBlue = 1,     // IBM 3270 / EXTRA! Sisbacen Navy + Cyan + White (Image 4 & 5)
    CyberAmber = 2,       // P3 Amber Phosphor Security CRT (Image 2)
    BloombergTerminal = 3 // Bloomberg Professional Terminal (Pitch Black + Amber + Cyan + Financial Green/Red)
};

struct ThemePalette {
    std::string name;
    Rgb bg_primary;        // Main background
    Rgb bg_panel;          // Alternate / scanline or header background
    Rgb bg_highlight;      // Selected row / inverted bar background
    Rgb fg_highlight;      // Selected row foreground
    Rgb fg_primary;        // Normal text
    Rgb fg_bright;         // Headers / highlighted values
    Rgb fg_dim;            // Subtle borders / grid lines / hints
    Rgb fg_accent;         // Labels / prompts / Sisbacen cyan
    Rgb fg_credit;         // Credit amount color
    Rgb fg_debit;          // Debit amount color
    Rgb modal_bg;          // Security / Alert modal background (Amber/Gold or Navy)
    Rgb modal_fg;          // Security / Alert modal foreground
    Rgb modal_border;      // Modal border
};

struct Utf8Glyph {
    char data[4]{' ', 0, 0, 0};
    uint8_t len = 1;

    constexpr bool operator==(const Utf8Glyph& o) const noexcept {
        return len == o.len &&
               data[0] == o.data[0] &&
               data[1] == o.data[1] &&
               data[2] == o.data[2] &&
               data[3] == o.data[3];
    }

    void assign(std::string_view sv) noexcept {
        if (sv.empty()) {
            data[0] = ' ';
            data[1] = data[2] = data[3] = 0;
            len = 1;
            return;
        }
        len = static_cast<uint8_t>(sv.size() > 4 ? 4 : sv.size());
        data[0] = data[1] = data[2] = data[3] = 0;
        for (uint8_t i = 0; i < len; ++i) {
            data[i] = sv[i];
        }
    }

    std::string_view view() const noexcept { return {data, len}; }
};

struct Cell {
    Style style{};
    Utf8Glyph glyph{};
    constexpr bool operator==(const Cell& o) const noexcept {
        return style == o.style && glyph == o.glyph;
    }
};
static_assert(std::is_trivially_copyable_v<Cell>, "Cell must remain trivially copyable for L1 cache locality");

class ScreenBuffer {
public:
    ScreenBuffer(int width = 100, int height = 32);

    void resize(int width, int height);
    void clear(const Style& default_style);
    void invalidate_diff() noexcept { prev_cells_.clear(); }

    int width() const noexcept { return width_; }
    int height() const noexcept { return height_; }

    void put_glyph(int x, int y, std::string_view utf8_glyph, const Style& style);
    void put_text(int x, int y, std::string_view ascii_or_utf8, const Style& style, int max_cols = -1);
    void put_text_right(int right_x, int y, std::string_view text, const Style& style);
    void fill_rect(int x, int y, int w, int h, std::string_view glyph, const Style& style);

    // Box drawing helpers
    void draw_double_box(int x, int y, int w, int h, const Style& border_style, const Style& fill_style, bool clear_inside = true);
    void draw_single_box(int x, int y, int w, int h, const Style& border_style, const Style& fill_style, bool clear_inside = true);
    void draw_ascii_box(int x, int y, int w, int h, const Style& border_style, const Style& fill_style, bool clear_inside = true);
    void draw_hline_double(int x, int y, int w, const Style& border_style, bool connect_edges = true);
    void draw_hline_single(int x, int y, int w, const Style& border_style, bool connect_edges = false);
    void apply_scanlines(const Rgb& primary_bg, const Rgb& scanline_bg, int sweep_row);

    std::string render_ansi() const;
    std::string_view render_ansi_diff_view();
    std::string render_ansi_diff();

private:
    int width_;
    int height_;
    std::vector<Cell> cells_;
    std::vector<Cell> prev_cells_;
    std::string diff_scratch_;
};

class Terminal {
public:
    Terminal();
    ~Terminal();

    Terminal(const Terminal&) = delete;
    Terminal& operator=(const Terminal&) = delete;

    std::pair<int, int> get_size() const;
    bool consume_resize_event() const noexcept;
    KeyEvent read_key(int timeout_ms = 50) const;
    void flush_frame(std::string_view ansi_payload) const;
    static void set_window_title(std::string_view title);

    static const ThemePalette& get_palette(ThemeId id);

private:
    void init_os_terminal();
    void restore_os_terminal();
};

} // namespace jmoney::tui
