#define ANKERL_NANOBENCH_IMPLEMENT
#include "nanobench.h"

#include "domain/ledger.hpp"
#include "tui/app.hpp"
#include "tui/terminal.hpp"

#include <chrono>
#include <filesystem>
#include <iostream>
#include <string>

namespace {

struct TempBenchDir {
    std::filesystem::path dir;
    std::filesystem::path ledger_path;
    std::filesystem::path bin_path;

    TempBenchDir() {
        auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        dir = std::filesystem::temp_directory_path() / ("jmoney_bench_" + std::to_string(stamp));
        std::filesystem::create_directories(dir);
        ledger_path = dir / "jmoney_ledger.dat";
        bin_path = dir / "main.dat";
    }

    ~TempBenchDir() {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
};

} // namespace

int main() {
    using ankerl::nanobench::Bench;
    using ankerl::nanobench::doNotOptimizeAway;
    using jmoney::domain::LedgerEngine;
    using jmoney::domain::StatementFilter;
    using jmoney::tui::JMoneyApp;
    using jmoney::tui::ScreenBuffer;
    using jmoney::tui::Style;
    using jmoney::tui::Rgb;
    using jmoney::tui::ThemeId;
    using jmoney::tui::ViewMode;

    TempBenchDir tmp;
    LedgerEngine engine(tmp.ledger_path);
    engine.load();

    // Seed 1,000 entries for realistic ledger query & binary snapshot benchmarks
    std::string err;
    for (int i = 0; i < 985; ++i) {
        const char* acc = (i % 3 == 0) ? "1042-0" : ((i % 3 == 1) ? "3010-5" : "4055-2");
        if (i % 2 == 0) {
            engine.record_deposit(acc, "2026-02-18", 12500 + (i * 10), "BENCH CREDIT ENTRY", "DEP100", "01", 0, err);
        } else {
            engine.record_withdrawal(acc, "2026-02-19", 8500 + (i * 5), "BENCH DEBIT ENTRY", "DEB200", "01", 0, err);
        }
    }

    Bench bench;
    bench.title("JMoney C++23 Core & TUI Micro-Benchmarks")
         .unit("op")
         .warmup(100)
         .minEpochTime(std::chrono::milliseconds(20))
         .relative(false);

    // 1. Domain: Currency formatting & parsing
    bench.run("LedgerEngine::format_currency (BRL)", [&] {
        auto s = LedgerEngine::format_currency(123456789, true);
        doNotOptimizeAway(s);
    });

    bench.run("LedgerEngine::parse_amount_input (BR)", [&] {
        auto v = LedgerEngine::parse_amount_input("1.234.567,89");
        doNotOptimizeAway(v);
    });

    bench.run("LedgerEngine::normalize_date (DD/MM/YYYY)", [&] {
        auto d = LedgerEngine::normalize_date("29/02/2024");
        doNotOptimizeAway(d);
    });

    // 2. Domain: Statement query & CRC32 binary snapshot
    StatementFilter filter;
    filter.account_number = "1042-0";
    filter.start_date = "2026-02-01";
    filter.end_date = "2026-02-28";

    bench.minEpochIterations(50).run("LedgerEngine::query_statement (1k entries)", [&] {
        auto res = engine.query_statement(filter);
        doNotOptimizeAway(res);
    });

    bench.minEpochIterations(20).run("LedgerEngine::save_binary_snapshot CRC32 (1k)", [&] {
        bool ok = engine.save_binary_snapshot(tmp.bin_path);
        doNotOptimizeAway(ok);
    });

    // 3. TUI: ScreenBuffer ANSI differential rendering
    ScreenBuffer buf(104, 30);
    JMoneyApp app(engine);
    app.set_theme(ThemeId::UltraLedgerGreen);
    app.set_view(ViewMode::MainLedger);
    app.render_to_buffer(buf);
    auto prime = buf.render_ansi_diff();
    doNotOptimizeAway(prime);

    bench.minEpochIterations(200).run("ScreenBuffer::render_ansi_diff_view (0 dirty cells)", [&] {
        auto delta = buf.render_ansi_diff_view();
        doNotOptimizeAway(delta);
    });

    Style bright{Rgb{140, 255, 175}, Rgb{4, 14, 6}, true};
    int toggle = 0;
    bench.minEpochIterations(200).run("ScreenBuffer::render_ansi_diff_view (1 dirty cell)", [&] {
        buf.put_glyph(10, 5, (toggle++ & 1) ? "A" : "B", bright);
        auto delta = buf.render_ansi_diff_view();
        doNotOptimizeAway(delta);
    });

    bench.minEpochIterations(50).run("ScreenBuffer::render_ansi (full 104x30 frame)", [&] {
        auto frame = buf.render_ansi();
        doNotOptimizeAway(frame);
    });

    // 4. TUI: Full view rendering (frame budget check for 60 FPS = 16.6ms)
    bench.minEpochIterations(50).run("JMoneyApp::render_to_buffer (MainLedger)", [&] {
        app.set_view(ViewMode::MainLedger);
        app.render_to_buffer(buf);
        doNotOptimizeAway(buf);
    });

    bench.minEpochIterations(50).run("JMoneyApp::render_to_buffer (TelemetryCrt)", [&] {
        app.set_view(ViewMode::TelemetryCrt);
        app.render_to_buffer(buf);
        doNotOptimizeAway(buf);
    });

    return 0;
}
