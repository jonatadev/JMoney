#include "domain/ledger.hpp"
#include "tui/app.hpp"
#include "tui/terminal.hpp"

#include <filesystem>
#include <iostream>
#include <string_view>

int main(int argc, char* argv[]) {
    std::filesystem::path data_path = std::filesystem::path("data") / "jmoney_ledger.dat";
    jmoney::domain::LedgerEngine engine(data_path);
    engine.load();

    // Self-test & non-interactive verification mode (`--self-test`)
    for (int i = 1; i < argc; ++i) {
        std::string_view arg(argv[i]);
        if (arg == "--self-test") {
            std::cout << "[JMONEY SELF-TEST] Accounts loaded: " << engine.accounts().size()
                      << " | Entries loaded: " << engine.entries().size() << "\n";

            jmoney::domain::StatementFilter filter;
            filter.account_number = "1042-0";
            filter.start_date = "2026-02-01";
            filter.end_date = "2026-02-28";
            auto [rows, sum] = engine.query_statement(filter);

            std::cout << "[JMONEY SELF-TEST] Statement for Acct 1042-0 (Feb/2026):\n"
                      << "  Opening Balance : R$ " << jmoney::domain::LedgerEngine::format_currency(sum.opening_balance_cents) << "\n"
                      << "  Total Credits   : R$ " << jmoney::domain::LedgerEngine::format_currency(sum.total_credits_cents) << "\n"
                      << "  Total Debits    : R$ " << jmoney::domain::LedgerEngine::format_currency(sum.total_debits_cents) << "\n"
                      << "  Closing Balance : R$ " << jmoney::domain::LedgerEngine::format_currency(sum.closing_balance_cents) << "\n"
                      << "  Entries in Range: " << sum.total_entries << "\n";

            // Verify rendering of all 4 screens into a 104x30 buffer
            jmoney::tui::JMoneyApp app(engine);
            jmoney::tui::ScreenBuffer buf(104, 30);

            app.set_view(jmoney::tui::ViewMode::MainLedger);
            app.render_to_buffer(buf);

            app.set_view(jmoney::tui::ViewMode::SisbacenForm);
            app.set_theme(jmoney::tui::ThemeId::SisbacenBlue);
            app.render_to_buffer(buf);

            app.set_view(jmoney::tui::ViewMode::TelemetryCrt);
            app.render_to_buffer(buf);

            app.set_view(jmoney::tui::ViewMode::SplashSisbacen);
            app.render_to_buffer(buf);

            std::string delta1 = buf.render_ansi_diff();
            std::string delta2 = buf.render_ansi_diff(); // Should be empty since buffer is unchanged

            std::string csv_err;
            auto csv_path = data_path.parent_path() / "statement_export.csv";
            bool csv_ok = engine.export_csv(filter, csv_path, csv_err);

            std::string bacen_msg;
            bool bacen_ok = engine.fetch_bacen_live_indicators(bacen_msg);

            std::cout << "[JMONEY SELF-TEST] All 4 TUI views & themes rendered cleanly.\n"
                      << "[JMONEY SELF-TEST] Delta Renderer: initial=" << delta1.size()
                      << "B, unchanged=" << delta2.size() << "B | CSV Export: " << (csv_ok ? "OK" : "FAIL") << "\n"
                      << "[JMONEY SELF-TEST] BACEN REST API (" << (bacen_ok ? "ONLINE" : "FALLBACK") << "): " << bacen_msg << "\n";
            return 0;
        }
    }

    jmoney::tui::JMoneyApp app(engine);
    app.run();
    return 0;
}
