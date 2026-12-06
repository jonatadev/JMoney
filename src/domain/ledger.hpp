#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace jmoney::domain {

enum class EntryType : uint8_t {
    Credit = 1,   // Ingresso / Deposito (Tipo 01 / Credito em C/C)
    Debit = 2,    // Saque / Debito / Remessa (Tipo 02 / Debito em C/C)
    Transfer = 3, // Transferencia Interna / TIR (Grupo 46)
    Fee = 4       // Tarifa Bancaria (PESP580)
};

enum class EntryStatus : uint8_t {
    Unposted = 0, // Lote aberto / Em homologacao
    Posted = 1    // Efetivado no Livro-Razao (Immutable)
};

struct ClientAccount {
    std::string account_number;        // Ex: "1042-0", "2400-8", "0001-X"
    std::string agency;                // Ex: "0001"
    std::string name;                  // Nome do titular / Razao Social
    std::string document;              // CPF / CNPJ / RDE-ROF
    std::string residence;             // "RESIDENTE (BR)", "DOMICILIADO EXTERIOR (PCAM240)", "CONTA SINTETICA / CAIXA"
    std::string account_class = "ANALITICA"; // "ANALITICA" (Cliente) ou "SINTETICA" (Tesouraria/Caixa/Contrapartida)
    int64_t opening_balance_cents = 0; // Saldo de abertura em centavos (ex: 125 = R$ 1,25)
    std::string created_date;          // YYYY-MM-DD
    bool active = true;
};

struct LedgerEntry {
    int64_t id = 0;                  // ID# sequencial (ex: 1042, 1043...)
    std::string date;                // YYYY-MM-DD
    std::string time;                // HH:MM:SS
    std::string account_number;      // Conta do cliente / analitica ou sintetica
    std::string counterpart_account; // Conta contrapartida (para transferencias / partidas dobradas)
    std::string transaction_code;    // Ex: "DEP100", "DEB200", "PCAM240", "PCAM260", "PESP580"
    std::string group_code;          // Centro de Custo / Grupo BACEN: "01" (Caixa), "46" (TIR / Cambio), "11" (Tarifa)
    std::string description;         // Historico do lancamento
    int64_t debit_cents = 0;         // Valor a debito em centavos
    int64_t credit_cents = 0;        // Valor a credito em centavos
    int64_t linked_entry_id = 0;     // Vinculacao de lancamento (ex: PCAM240 tipo 1 vinculado ao tipo 2)
    EntryType type = EntryType::Credit;
    EntryStatus status = EntryStatus::Unposted;
};

struct StatementFilter {
    std::string account_number; // Vazio = todas as contas, "@SINTETICA", "@ANALITICA", ou C/C especifica
    std::string start_date;     // YYYY-MM-DD ou vazio
    std::string end_date;       // YYYY-MM-DD ou vazio
    std::string group_filter;   // Centro de custo / Grupo BACEN ("01", "46", "11" ou vazio = todos)
    std::string search_query;   // Filtro por descricao/codigo/ID
    bool posted_only = false;
};

struct StatementSummary {
    int64_t opening_balance_cents = 0;  // Saldo anterior a start_date
    int64_t total_debits_cents = 0;     // Soma de debitos no periodo filtrado
    int64_t total_credits_cents = 0;    // Soma de creditos no periodo filtrado
    int64_t net_diff_cents = 0;         // Creditos - Debitos no periodo
    int64_t closing_balance_cents = 0;  // Saldo final
    int64_t unposted_debits_cents = 0;  // Soma de debitos em lote (UNPOSTED)
    int64_t unposted_credits_cents = 0; // Soma de creditos em lote (UNPOSTED)
    int64_t unposted_diff_cents = 0;    // Diferenca do lote aberto (Creditos - Debitos UNPOSTED)
    size_t total_entries = 0;
    size_t unposted_entries = 0;
};

struct StatementRow {
    LedgerEntry entry;
    int64_t running_balance_cents = 0; // Saldo progressivo apos o lancamento
};

struct BatchBalanceAudit {
    size_t unposted_count = 0;
    int64_t unposted_debits_cents = 0;
    int64_t unposted_credits_cents = 0;
    int64_t discrepancy_cents = 0; // credits - debits (0 == balanced)
    bool is_balanced() const noexcept { return unposted_count > 0 && unposted_debits_cents == unposted_credits_cents; }
};

struct BacenIndicators {
    bool live_synced = false;
    double usd_ptax = 5.00;         // Serie SGS 1 (Dolar PTAX Venda)
    std::string usd_date = "--/--/----";
    double eur_ptax = 5.45;         // Serie SGS 21619 (Euro PTAX Venda)
    std::string eur_date = "--/--/----";
    double selic_meta_aa = 10.75;   // Serie SGS 432 (Meta SELIC % a.a.)
    std::string selic_date = "--/--/----";
    double ipca_mensal = 0.42;      // Serie SGS 433 (IPCA % mensal)
    std::string ipca_date = "--/--/----";
    std::string last_sync_time = "OFFLINE (LOCAL DEFAULT)";
};

class LedgerEngine {
public:
    explicit LedgerEngine(std::filesystem::path data_path = std::filesystem::path("data") / "jmoney_ledger.dat");

    bool load();
    bool save() const; // Salva sincrona + instantaneamente em formato texto + binario atomico (main.dat)
    bool save_binary_snapshot(const std::filesystem::path& bin_path) const;
    bool export_csv(const StatementFilter& filter, const std::filesystem::path& csv_path, std::string& out_error) const;
    void seed_demo_data();

    // Clientes / Contas
    const std::vector<ClientAccount>& accounts() const noexcept { return accounts_; }
    std::optional<ClientAccount> find_account(std::string_view account_number) const;
    std::optional<ClientAccount> find_account_fuzzy(std::string_view prefix_or_number) const;
    bool upsert_account(const ClientAccount& account, std::string& out_error);

    // Movimentacoes e Lancamentos no Livro-Razao
    const std::vector<LedgerEntry>& entries() const noexcept { return entries_; }

    bool record_deposit(
        std::string_view account_number,
        std::string_view date,
        int64_t amount_cents,
        std::string_view description,
        std::string_view tx_code,
        std::string_view group_code,
        int64_t linked_id,
        std::string& out_error,
        int64_t* out_id = nullptr
    );

    bool record_withdrawal(
        std::string_view account_number,
        std::string_view date,
        int64_t amount_cents,
        std::string_view description,
        std::string_view tx_code,
        std::string_view group_code,
        int64_t linked_id,
        std::string& out_error,
        int64_t* out_id = nullptr
    );

    bool record_transfer(
        std::string_view from_account,
        std::string_view to_account,
        std::string_view date,
        int64_t amount_cents,
        std::string_view description,
        std::string_view tx_code,
        std::string_view group_code,
        std::string& out_error,
        int64_t* out_debit_id = nullptr,
        int64_t* out_credit_id = nullptr
    );

    // Quick-Entry command parser (`DEB 1042 1200.00 "Aluguel"`, `CRED 1042-0 850.00 " Servicos"`, `TRF 1042 3010 500.00 "Pix"`)
    bool execute_quick_entry_command(
        std::string_view command_line,
        std::string_view default_account,
        std::string& out_message,
        int64_t* out_created_id = nullptr
    );

    bool delete_unposted_entry(int64_t entry_id, std::string& out_error);

    // Auditoria e Efetivacao Estrita de Partidas Dobradas (Debito == Credito)
    BatchBalanceAudit audit_unposted_batch(std::string_view account_filter = "") const;
    bool post_all_unposted_strict(std::string_view account_filter, size_t& out_posted_count, std::string& out_error);
    bool create_balancing_counterpart_entry(std::string_view account_filter, std::string& out_message, int64_t* out_id = nullptr);

    bool reverse_posted_entry(int64_t entry_id, std::string_view reversal_date, std::string& out_error);

    // Consulta de Extrato por Data, Centro de Custo e Livro-Razao
    std::pair<std::vector<StatementRow>, StatementSummary> query_statement(const StatementFilter& filter) const;

    // Utilitarios de formatacao e parsing monetario / datas
    static void set_br_number_format(bool use_br) noexcept;
    static bool is_br_number_format() noexcept;
    static void set_display_usd_mode(bool use_usd, double ptax_rate = 5.00) noexcept;
    static bool is_display_usd_mode() noexcept;
    static double ptax_rate() noexcept;

    static std::string format_currency(int64_t cents, bool include_symbol = false);
    static std::string format_signed_currency(int64_t cents, bool include_symbol = true);
    static std::optional<int64_t> parse_amount_input(std::string_view raw);
    static std::optional<std::string> normalize_date(std::string_view raw); // Aceita YYYY-MM-DD ou DD/MM/YYYY ou DDMMYYYY
    static std::string format_date_br(std::string_view iso_date);           // YYYY-MM-DD -> DD/MM/YYYY
    static std::string format_date_retro(std::string_view iso_date);        // YYYY-MM-DD -> MM/DD/YY (estilo ULTRA-LEDGER)
    static std::string current_iso_date();
    static std::string current_time_str();

    const std::filesystem::path& data_path() const noexcept { return data_path_; }
    std::filesystem::path binary_path() const;
    int64_t next_entry_id() const noexcept { return next_id_; }
    uint32_t last_crc32() const noexcept { return last_crc32_; }

    // Integracao API REST Banco Central do Brasil (SGS / PTAX Dados Abertos)
    bool fetch_bacen_live_indicators(std::string& out_status_message);
    void apply_bacen_indicators(const BacenIndicators& indicators) noexcept;
    const BacenIndicators& bacen_indicators() const noexcept { return bacen_indicators_; }

private:
    void rebuild_indexes();

    std::filesystem::path data_path_;
    std::vector<ClientAccount> accounts_;
    std::vector<LedgerEntry> entries_;
    std::unordered_map<std::string, size_t> account_index_;
    std::unordered_map<int64_t, size_t> entry_index_;
    int64_t next_id_ = 1042;
    mutable uint32_t last_crc32_ = 0;
    BacenIndicators bacen_indicators_{};
};

} // namespace jmoney::domain
