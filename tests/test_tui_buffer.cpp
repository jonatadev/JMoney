#include "doctest.h"
#include "domain/ledger.hpp"
#include "tui/app.hpp"
#include "tui/terminal.hpp"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <string>

namespace {

struct TempTuiDir {
    std::filesystem::path dir;
    std::filesystem::path ledger_path;

    TempTuiDir() {
        static std::atomic<uint64_t> counter{0};
        auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        dir = std::filesystem::temp_directory_path() /
              ("jmoney_tui_test_" + std::to_string(stamp) + "_" + std::to_string(counter++));
        std::filesystem::create_directories(dir);
        ledger_path = dir / "jmoney_ledger.dat";
    }

    ~TempTuiDir() {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
};

} // namespace

TEST_CASE("ScreenBuffer differential ANSI rendering and UTF-8 handling") {
    using namespace jmoney::tui;

    // Cache-locality guarantee: Cell is a compact, trivially copyable POD
    CHECK(std::is_trivially_copyable_v<Cell>);
    CHECK(sizeof(Cell) <= 16);

    ScreenBuffer buf(80, 24);
    Style base{Rgb{36, 232, 92}, Rgb{4, 14, 6}, false};
    Style bright{Rgb{140, 255, 175}, Rgb{4, 14, 6}, true};

    buf.clear(base);
    buf.draw_double_box(0, 0, 80, 24, base, base, true);
    buf.put_text(4, 2, "JMONEY TEST \xE2\x96\x88\xE2\x96\x93\xE2\x96\x91", bright);
    // Out-of-bounds writes must clip safely without throwing or corrupting state
    buf.put_text(-5, -2, "CLIPPED", bright);
    buf.put_text(75, 23, "OVERFLOWING TEXT", bright);

    std::string initial = buf.render_ansi_diff();
    CHECK_FALSE(initial.empty());
    CHECK(initial.find("JMONEY TEST") != std::string::npos);

    // Unchanged buffer must emit zero bytes
    std::string unchanged = buf.render_ansi_diff();
    CHECK(unchanged.empty());

    // Single cell mutation must emit a compact targeted delta
    buf.put_glyph(10, 5, "X", bright);
    std::string delta = buf.render_ansi_diff();
    CHECK_FALSE(delta.empty());
    CHECK(delta.size() < initial.size() / 10);
    CHECK(delta.find("\x1b[6;11H") != std::string::npos);
    CHECK(delta.find("X") != std::string::npos);
}

TEST_CASE("JMoneyApp renders all 4 views and 4 themes cleanly") {
    using namespace jmoney::tui;
    TempTuiDir tmp;
    jmoney::domain::LedgerEngine engine(tmp.ledger_path);
    REQUIRE(engine.load());

    JMoneyApp app(engine);
    ScreenBuffer buf(104, 30);

    const ViewMode views[] = {
        ViewMode::SplashSisbacen,
        ViewMode::MainLedger,
        ViewMode::SisbacenForm,
        ViewMode::TelemetryCrt
    };
    const ThemeId themes[] = {
        ThemeId::UltraLedgerGreen,
        ThemeId::SisbacenBlue,
        ThemeId::CyberAmber,
        ThemeId::BloombergTerminal
    };

    for (auto theme : themes) {
        app.set_theme(theme);
        for (auto view : views) {
            app.set_view(view);
            app.render_to_buffer(buf);
            std::string frame = buf.render_ansi();
            CHECK_FALSE(frame.empty());
        }
    }
}

TEST_CASE("JMoneyApp headless keyboard navigation and modal transitions") {
    using namespace jmoney::tui;
    TempTuiDir tmp;
    jmoney::domain::LedgerEngine engine(tmp.ledger_path);
    REQUIRE(engine.load());

    JMoneyApp app(engine);
    CHECK(app.is_running());

    // Initial Boot Screen frame
    std::string boot_frame = app.step_frame(104, 30);
    CHECK(boot_frame.find("JMONEY BANKING MAINFRAME OS") != std::string::npos);

    // Press '1' to enter General Ledger
    app.dispatch_key(KeyEvent{KeyCode::Char, '1', false, false});
    app.force_full_redraw();
    std::string ledger_frame = app.step_frame(104, 30);
    CHECK(ledger_frame.find("ULTRA-LEDGER") != std::string::npos);

    // Press F1 to open Help Overlay, then Escape to close
    app.dispatch_key(KeyEvent{KeyCode::F1, 0, false, false});
    app.force_full_redraw();
    std::string help_frame = app.step_frame(104, 30);
    CHECK(help_frame.find("KEYBOARD-FIRST OPERATION MANUAL") != std::string::npos);

    app.dispatch_key(KeyEvent{KeyCode::Escape, 0, false, false});

    // Press F9 to trigger Security Alert modal, then Escape to dismiss
    app.dispatch_key(KeyEvent{KeyCode::F9, 0, false, false});
    app.force_full_redraw();
    std::string sec_frame = app.step_frame(104, 30);
    CHECK(sec_frame.find("SECURITY CRITICAL") != std::string::npos);

    app.dispatch_key(KeyEvent{KeyCode::Escape, 0, false, false});

    // Mouse wheel scroll in General Ledger
    app.dispatch_key(KeyEvent{KeyCode::WheelDown, 0, false, false});
    app.dispatch_key(KeyEvent{KeyCode::WheelUp, 0, false, false});

    // Open Trial Balance modal via ':TRIAL' command
    app.dispatch_key(KeyEvent{KeyCode::Char, ':', false, false});
    for (char c : std::string("TRIAL")) {
        app.dispatch_key(KeyEvent{KeyCode::Char, c, false, false});
    }
    app.dispatch_key(KeyEvent{KeyCode::Enter, 0, false, false});
    app.force_full_redraw();
    std::string trial_frame = app.step_frame(104, 30);
    CHECK(trial_frame.find("CONSOLIDATED TRIAL BALANCE") != std::string::npos);
    app.dispatch_key(KeyEvent{KeyCode::Escape, 0, false, false});

    // Press Ctrl+Q to exit cleanly
    app.dispatch_key(KeyEvent{KeyCode::Char, 'Q', false, true});
    CHECK_FALSE(app.is_running());
}
