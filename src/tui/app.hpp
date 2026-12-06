#pragma once

#include "domain/ledger.hpp"
#include "tui/terminal.hpp"

#include <atomic>
#include <limits>
#ifndef __EMSCRIPTEN__
#include <mutex>
#include <optional>
#include <thread>
#endif
#include <string>
#include <vector>

namespace jmoney::tui {

enum class ViewMode : uint8_t {
    SplashSisbacen = 0, // Boot Screen CRT: 3D Logo + Baud Rate Handshake + Quick Menu
    MainLedger = 1,     // Image 1: ULTRA-LEDGER Professional v2.10.04 (General Ledger & Statement by Date)
    SisbacenForm = 2,   // Image 4 & BCB URL: PCAM240/260 & PESP580 Transaction (Deposits, Transfers & Registration)
    TelemetryCrt = 3    // Image 3: DATA USAGE / SYSTEM STATUS / NETWORK ACTIVITY Analytics CRT (3 Tabs)
};

enum class ModalType : uint8_t {
    None = 0,
    HelpOverlay,        // [F1] Context-Sensitive Help Overlay
    QuickEntryModal,    // [F3] Quick-Entry Floating Modal (CLI Prompt + Compact Form + Live Balance)
    DateFilterModal,    // [F5] Advanced Filter by Date Range, Cost Center/Group, and Search Text
    AccountPickerModal, // [F6] Dynamic Picker for Analytical, Synthetic, or Consolidated Ledger
    SecurityAlertModal, // [F9] or Double-Entry / Audit Violation (Image 2 Cyber-Amber)
    EntryDetailModal,   // [ENTER] Detailed Entry Audit Inspection + Reversal Option
    TrialBalanceModal   // [:TRIAL] Consolidated Trial Balance by Account + CSV Export
};

enum class FormSubMode : uint8_t {
    DepositCredit = 0,  // DEP100 / PCAM240 Type 2 (Inflow / Deposit / Account Credit)
    WithdrawalDebit = 1,// DEB200 / PCAM240 Type 1 (Withdrawal / Debit / RDE-ROF Conversion)
    TransferTir = 2,    // TRF300 / TIR between Checking Accounts
    NewClientAccount = 3// PESP580 / 11.01 Client Account Registration for Relationship Onboarding
};

struct QuickEntryState {
    int field_idx = 0; // 0=Quick Prompt, 1=Type(DEB/CRED), 2=Account, 3=Amount, 4=Cost Center, 5=Description, 6=Auto-Balance
    std::string prompt_line;
    std::string type = "CRED";
    std::string account = "1042-0";
    std::string amount;
    std::string group = "01";
    std::string desc = "CHECKING ACCOUNT ENTRY";
    bool auto_counterpart = true; // Auto-generates counterpart in 0001-X to keep Debits == Credits
};

struct FilterModalState {
    int field_idx = 0;
    std::string start_input;
    std::string end_input;
    std::string group_input; // "01", "46", "11" or empty
    std::string query_input;
    bool posted_only = false;
};

struct CommandBarState {
    bool active = false;
    std::string input;
    std::vector<std::string> history;
    int history_nav_idx = -1;
};

struct SecurityAlertState {
    std::string title = "SECURITY CRITICAL";
    std::string line1 = "UNAUTHORIZED UPLINK DETECTED AT PORT: 0801";
    std::string line2 = "SYSTEM HALT INITIATED TO PREVENT DATA CORRUPTION";
    bool allow_auto_balance = false;
};

class JMoneyApp {
public:
    explicit JMoneyApp(domain::LedgerEngine& engine);

    void run();

    // Renders a single frame to a ScreenBuffer (can also be invoked in --self-test mode)
    void render_to_buffer(ScreenBuffer& buf);

    // Event-driven step API for WebAssembly / embedded host integration
    std::string step_frame(int cols, int rows);
    void dispatch_key(const KeyEvent& ev);
    bool is_running() const noexcept { return running_; }
    void force_full_redraw() noexcept { web_buf_.invalidate_diff(); }
    void set_status_message(std::string msg, bool is_error = false);
    const domain::StatementFilter& current_filter() const noexcept { return filter_; }
    void reload_after_external_change();

    void set_view(ViewMode v) noexcept { view_ = v; }
    void set_theme(ThemeId t) noexcept { theme_ = t; }
    void open_security_modal(std::string title, std::string msg1, std::string msg2, bool allow_auto_balance = false);

private:
    void refresh_statement();
    void handle_key(const KeyEvent& ev);
    bool handle_global_ctrl_shortcut(const KeyEvent& ev);
    bool handle_global_function_key(const KeyEvent& ev);

    // Command bar controller (src/tui/controllers/command_controller.cpp)
    void open_command_bar(std::string_view hint);
    void handle_command_bar_key(const KeyEvent& ev);
    void execute_command_prompt(std::string_view cmd_raw);
    bool try_execute_quick_cli_command(std::string_view cmd_raw, std::string_view cmd_upper);
    bool try_execute_system_command(std::string_view cmd);
    void execute_navigation_or_theme_command(const std::string& cmd);

    // Modal controller (src/tui/controllers/modal_controller.cpp)
    void handle_modal_key(const KeyEvent& ev);
    void handle_trial_balance_modal_key(const KeyEvent& ev);
    void handle_quick_entry_modal_key(const KeyEvent& ev);
    void handle_entry_detail_modal_key(const KeyEvent& ev);
    void handle_account_picker_modal_key(const KeyEvent& ev);
    void handle_date_filter_modal_key(const KeyEvent& ev);
    void open_quick_entry_modal(char initial_type = 'C');
    void submit_quick_entry_modal();
    void open_date_filter_modal();

    // View controllers (src/tui/controllers/view_controllers.cpp)
    void handle_splash_key(const KeyEvent& ev);
    void handle_ledger_key(const KeyEvent& ev);
    bool handle_ledger_navigation_key(const KeyEvent& ev, int count);
    void execute_top_menu_action();
    void handle_ledger_post_batch();
    void open_sisbacen_form(FormSubMode mode, std::string banner);
    void handle_form_key(const KeyEvent& ev);
    void handle_telemetry_key(const KeyEvent& ev);
    void reset_form_fields();
    void submit_current_form();
    void submit_deposit_form();
    void submit_withdrawal_form();
    void submit_transfer_form();
    void submit_new_account_form();

    void ensure_analytics_cache();
    void trigger_bacen_sync_async();
    void poll_bacen_sync_result();

    // Sub-renderers
    void render_splash_sisbacen(ScreenBuffer& buf, const ThemePalette& pal);
    void render_main_ledger(ScreenBuffer& buf, const ThemePalette& pal);
    void render_sisbacen_form(ScreenBuffer& buf, const ThemePalette& pal);
    void render_telemetry_crt(ScreenBuffer& buf, const ThemePalette& pal);
    void render_telemetry_tab_oscilloscope(ScreenBuffer& buf, const ThemePalette& pal, int top_y, int bot_y);
    void render_telemetry_tab_liquidity(ScreenBuffer& buf, const ThemePalette& pal, int top_y, int bot_y);
    void render_telemetry_tab_bacen_audit(ScreenBuffer& buf, const ThemePalette& pal, int top_y, int bot_y);
    void render_active_modal(ScreenBuffer& buf, const ThemePalette& pal);
    void render_sisbacen_status_line(ScreenBuffer& buf, const ThemePalette& pal, std::string_view tx_code);
    void apply_crt_scanline_effect(ScreenBuffer& buf, const ThemePalette& pal);

    std::string blinking_cursor(std::string_view glyph = "\xE2\x96\x88") const;

private:
    domain::LedgerEngine& engine_;
    bool running_ = true;

    ViewMode view_ = ViewMode::SplashSisbacen;
    ThemeId theme_ = ThemeId::UltraLedgerGreen;
    ModalType modal_ = ModalType::None;
    FormSubMode form_mode_ = FormSubMode::DepositCredit;
    int telemetry_tab_idx_ = 0;

    // Real-time CRT animation, Scanline & Baud Rate Handshake state
    uint64_t frame_tick_ = 0;
    bool scanline_enabled_ = false;
    bool cursor_blink_on_ = true;
    int boot_handshake_progress_ = 0; // 0..100% network handshake on boot
    int boot_packets_tx_ = 104012;
    int boot_latency_ms_ = 14;

    // Statement & Ledger Table State
    domain::StatementFilter filter_{};
    std::vector<domain::StatementRow> rows_{};
    domain::StatementSummary summary_{};
    int selected_row_ = 0;
    int scroll_offset_ = 0;
    int top_menu_index_ = 0; // FILE EDIT VIEW REPORTS TOOLS UTILITIES HELP

    // Status message bar
    std::string status_banner_ = "WELCOME TO JMONEY BANK! USE [UP/DOWN] ARROWS OR KEYS [1..5] AND [ENTER] TO START.";
    bool status_is_error_ = false;

    // Splash / Boot Screen state
    int splash_menu_idx_ = 0;
    std::string splash_operador_ = "ANFRI";

    // [F3] Quick-Entry Floating Modal State
    QuickEntryState quick_{};

    // Sisbacen / Ultra-Ledger Full Screen Form fields
    int form_field_idx_ = 0;
    std::vector<std::string> form_values_;

    // [F5] Advanced Date, Cost Center & Search Filter Modal state
    FilterModalState filter_modal_{};

    // [F6] Account & Class Picker Modal state
    int picker_idx_ = 0;

    // Shell Command Bar `:` / `=>` with History
    CommandBarState cmd_bar_{};

    // Security Alert / Double-Entry Violation Modal state (Image 2)
    SecurityAlertState alert_{};

    // Persistent buffer for step-based rendering (WebAssembly / xterm.js)
    ScreenBuffer web_buf_{104, 32};

    // Revision-keyed analytics cache (eliminates O(A * N log N) per-frame queries)
    struct CustodyRankItem {
        domain::ClientAccount acc;
        int64_t bal = 0;
    };
    uint64_t analytics_cache_rev_ = std::numeric_limits<uint64_t>::max();
    domain::StatementSummary cached_vault_summary_{};
    std::vector<CustodyRankItem> cached_custody_ranking_{};
    int64_t cached_total_positive_custody_ = 0;
    int64_t cached_resident_custody_ = 0;
    int64_t cached_non_resident_custody_ = 0;

#ifndef __EMSCRIPTEN__
    // Background BACEN REST API worker (prevents UI freeze during network I/O)
    struct BacenSyncResult {
        domain::BacenIndicators indicators;
        std::string message;
        bool ok = false;
    };
    std::mutex bacen_mtx_;
    std::optional<BacenSyncResult> pending_bacen_;
    std::atomic<bool> bacen_sync_in_flight_{false};
    std::jthread bacen_worker_;
#endif
};

} // namespace jmoney::tui
