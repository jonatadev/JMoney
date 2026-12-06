#pragma once

#include "domain/ledger.hpp"
#include "tui/terminal.hpp"

#include <string>
#include <vector>

namespace jmoney::tui {

enum class ViewMode : uint8_t {
    SplashSisbacen = 0, // Boot Screen CRT: 3D Logo + Baud Rate Handshake + Quick Menu
    MainLedger = 1,     // Image 1: ULTRA-LEDGER Professional v2.10.04 (Livro-Razao & Extrato por Data)
    SisbacenForm = 2,   // Image 4 & BCB URL: TRANSACAO PCAM240/260 & PESP580 (Depositos, Movimentacoes e Cadastro)
    TelemetryCrt = 3    // Image 3: DATA USAGE / SYSTEM STATUS / NETWORK ACTIVITY Analytics CRT (3 Abas)
};

enum class ModalType : uint8_t {
    None = 0,
    HelpOverlay,        // [F1] Pop-up de Ajuda Contextual (especifico para a tela ativa)
    QuickEntryModal,    // [F3] Modal Flutuante de Lancamento Rapido (Prompt CLI + Formulario Compacto + Saldo em Tempo Real)
    DateFilterModal,    // [F5] Filtro Avancado por Periodo, Centro de Custo/Grupo e Texto
    AccountPickerModal, // [F6] Selecao dinamica de Conta Analitica, Sintetica ou Razao Consolidado
    SecurityAlertModal, // [F9] ou violacao de Partidas Dobradas / Auditoria (Image 2 Cyber-Amber)
    EntryDetailModal    // [ENTER] Inspecao detalhada do lancamento + Opcao de Estorno
};

enum class FormSubMode : uint8_t {
    DepositCredit = 0,  // DEP100 / PCAM240 Tipo 2 (Ingresso / Deposito / Credito C/C)
    WithdrawalDebit = 1,// DEB200 / PCAM240 Tipo 1 (Saque / Debito / Conversao RDE-ROF)
    TransferTir = 2,    // TRF300 / TIR entre Contas Correntes
    NewClientAccount = 3// PESP580 / 11.01 Confeccao de Cadastro para Inicio de Relacionamento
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
    void handle_modal_key(const KeyEvent& ev);
    void handle_splash_key(const KeyEvent& ev);
    void handle_ledger_key(const KeyEvent& ev);
    void handle_form_key(const KeyEvent& ev);
    void handle_telemetry_key(const KeyEvent& ev);
    void handle_command_bar_key(const KeyEvent& ev);

    void open_quick_entry_modal(char initial_type = 'C');
    void submit_quick_entry_modal();

    void reset_form_fields();
    void submit_current_form();
    void execute_command_prompt(std::string_view cmd_raw);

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
    std::string status_banner_ = "BEM-VINDO AO BANCO JMONEY! USE SETAS [CIMA/BAIXO] OU TECLAS [1..5] E [ENTER] PARA INICIAR.";
    bool status_is_error_ = false;

    // Splash / Boot Screen state
    int splash_menu_idx_ = 0;
    std::string splash_operador_ = "ANFRI";

    // [F3] Quick-Entry Floating Modal State
    int quick_field_idx_ = 0; // 0=Prompt Rapido, 1=Tipo(DEB/CRED), 2=Conta, 3=Valor, 4=Centro Custo, 5=Historico
    std::string quick_prompt_line_;
    std::string quick_type_ = "CRED";
    std::string quick_account_ = "1042-0";
    std::string quick_amount_;
    std::string quick_group_ = "01";
    std::string quick_desc_ = "LANCAMENTO EM CONTA CORRENTE";
    bool quick_auto_counterpart_ = true; // Gera contrapartida automatica em 0001-X p/ manter Debito == Credito!

    // Sisbacen / Ultra-Ledger Full Screen Form fields
    int form_field_idx_ = 0;
    std::vector<std::string> form_values_;

    // [F5] Advanced Date, Cost Center & Search Filter Modal fields
    int filter_field_idx_ = 0;
    std::string filter_start_input_;
    std::string filter_end_input_;
    std::string filter_group_input_; // "01", "46", "11" or empty
    std::string filter_query_input_;
    bool filter_posted_only_ = false;

    // [F6] Account & Class Picker Modal state
    int picker_idx_ = 0;

    // Shell Command Bar `:` / `=>` with History
    bool command_bar_active_ = false;
    std::string command_bar_input_;
    std::vector<std::string> command_history_;
    int history_nav_idx_ = -1;

    // Security Alert / Double-Entry Violation Modal state (Image 2)
    std::string alert_title_ = "SECURITY CRITICAL";
    std::string alert_line1_ = "UNAUTHORIZED UPLINK DETECTED AT PORT: 0801";
    std::string alert_line2_ = "SYSTEM HALT INITIATED TO PREVENT DATA CORRUPTION";
    bool alert_allow_auto_balance_ = false;

    // Persistent buffer for step-based rendering (WebAssembly / xterm.js)
    ScreenBuffer web_buf_{104, 32};
};

} // namespace jmoney::tui
