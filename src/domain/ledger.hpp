#pragma once

#include "domain/formatting.hpp"

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace jmoney::domain {

enum class EntryType : uint8_t {
    Credit = 1,   // Inflow / Deposit (Type 01 / Account Credit)
    Debit = 2,    // Withdrawal / Debit / Remittance (Type 02 / Account Debit)
    Transfer = 3, // Internal Transfer / TIR (Group 46)
    Fee = 4       // Banking Fee (PESP580)
};

enum class EntryStatus : uint8_t {
    Unposted = 0, // Open batch / Pending approval
    Posted = 1    // Posted to General Ledger (Immutable)
};

struct ClientAccount {
    std::string account_number;        // E.g.: "1042-0", "2400-8", "0001-X"
    std::string agency;                // E.g.: "0001"
    std::string name;                  // Account holder / Legal entity name
    std::string document;              // Tax ID / CPF / CNPJ / RDE-ROF
    std::string residence;             // "RESIDENT (BR)", "NON-RESIDENT FOREIGN (PCAM240)", "SYNTHETIC ACCOUNT (TREASURY)"
    std::string account_class = "ANALYTICAL"; // "ANALYTICAL" (Client) or "SYNTHETIC" (Treasury/Cash/Counterpart)
    int64_t opening_balance_cents = 0; // Opening balance in cents (e.g.: 125 = R$ 1.25)
    std::string created_date;          // YYYY-MM-DD
    bool active = true;
};

struct LedgerEntry {
    int64_t id = 0;                  // Sequential ID# (e.g.: 1042, 1043...)
    std::string date;                // YYYY-MM-DD
    std::string time;                // HH:MM:SS
    std::string account_number;      // Client / analytical or synthetic account
    std::string counterpart_account; // Counterpart account (for transfers / double-entry)
    std::string transaction_code;    // E.g.: "DEP100", "DEB200", "PCAM240", "PCAM260", "PESP580"
    std::string group_code;          // Cost Center / BACEN Group: "01" (Cash), "46" (TIR / FX), "11" (Fee)
    std::string description;         // Entry description / memo
    int64_t debit_cents = 0;         // Debit amount in cents
    int64_t credit_cents = 0;        // Credit amount in cents
    int64_t linked_entry_id = 0;     // Linked entry ID (e.g.: PCAM240 type 1 linked to type 2)
    EntryType type = EntryType::Credit;
    EntryStatus status = EntryStatus::Unposted;
};

struct StatementFilter {
    std::string account_number; // Empty = all accounts, "@SYNTHETIC", "@ANALYTICAL", or specific account
    std::string start_date;     // YYYY-MM-DD or empty
    std::string end_date;       // YYYY-MM-DD or empty
    std::string group_filter;   // Cost Center / BACEN Group ("01", "46", "11" or empty = all)
    std::string search_query;   // Filter by description/code/ID
    bool posted_only = false;
};

struct StatementSummary {
    int64_t opening_balance_cents = 0;  // Balance prior to start_date
    int64_t total_debits_cents = 0;     // Sum of debits in filtered period
    int64_t total_credits_cents = 0;    // Sum of credits in filtered period
    int64_t net_diff_cents = 0;         // Credits - Debits in period
    int64_t closing_balance_cents = 0;  // Closing balance
    int64_t unposted_debits_cents = 0;  // Sum of debits in open batch (UNPOSTED)
    int64_t unposted_credits_cents = 0; // Sum of credits in open batch (UNPOSTED)
    int64_t unposted_diff_cents = 0;    // Open batch discrepancy (Credits - Debits UNPOSTED)
    size_t total_entries = 0;
    size_t unposted_entries = 0;
};

struct StatementRow {
    LedgerEntry entry;
    int64_t running_balance_cents = 0; // Progressive running balance after entry
};

struct BatchBalanceAudit {
    size_t unposted_count = 0;
    int64_t unposted_debits_cents = 0;
    int64_t unposted_credits_cents = 0;
    int64_t discrepancy_cents = 0; // credits - debits (0 == balanced)
    bool is_balanced() const noexcept { return unposted_count > 0 && unposted_debits_cents == unposted_credits_cents; }
};

struct TrialBalanceRow {
    std::string account_number;
    std::string name;
    std::string account_class;
    int64_t opening_balance_cents = 0;
    int64_t total_debits_cents = 0;
    int64_t total_credits_cents = 0;
    int64_t closing_balance_cents = 0;
};

struct TrialBalanceReport {
    std::vector<TrialBalanceRow> rows;
    int64_t sum_opening_cents = 0;
    int64_t sum_debits_cents = 0;
    int64_t sum_credits_cents = 0;
    int64_t sum_closing_cents = 0;
    bool is_balanced() const noexcept { return sum_debits_cents == sum_credits_cents; }
};

struct TransferIds {
    int64_t debit_id = 0;
    int64_t credit_id = 0;
};

struct BacenIndicators {
    bool live_synced = false;
    double usd_ptax = 5.00;         // SGS Series 1 (USD PTAX Sell)
    std::string usd_date = "--/--/----";
    double eur_ptax = 5.45;         // SGS Series 21619 (EUR PTAX Sell)
    std::string eur_date = "--/--/----";
    double selic_meta_aa = 10.75;   // SGS Series 432 (SELIC Target % p.a.)
    std::string selic_date = "--/--/----";
    double ipca_mensal = 0.42;      // SGS Series 433 (IPCA % monthly)
    std::string ipca_date = "--/--/----";
    std::string last_sync_time = "OFFLINE (LOCAL DEFAULT)";
};

class LedgerEngine {
public:
    explicit LedgerEngine(std::filesystem::path data_path = std::filesystem::path("data") / "jmoney_ledger.dat");

    bool load();
    bool save() const; // Saves synchronously in text + atomic binary format (main.dat)
    bool save_binary_snapshot(const std::filesystem::path& bin_path) const;
    bool export_csv(const StatementFilter& filter, const std::filesystem::path& csv_path, std::string& out_error) const;
    bool export_trial_balance_csv(const std::filesystem::path& csv_path, std::string& out_error, bool posted_only = false) const;
    void seed_demo_data();

    // Clients / Accounts
    const std::vector<ClientAccount>& accounts() const noexcept { return accounts_; }
    const ClientAccount* find_account_ptr(std::string_view account_number) const;
    std::optional<ClientAccount> find_account(std::string_view account_number) const;
    std::optional<ClientAccount> find_account_fuzzy(std::string_view prefix_or_number) const;
    bool upsert_account(const ClientAccount& account, std::string& out_error);

    // Transactions and General Ledger Entries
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

    // Quick-Entry command parser (`DEB 1042 1200.00 "Office Rent"`, `CRED 1042-0 850.00 "Services"`, `TRF 1042 3010 500.00 "Wire"`)
    bool execute_quick_entry_command(
        std::string_view command_line,
        std::string_view default_account,
        std::string& out_message,
        int64_t* out_created_id = nullptr
    );

    bool delete_unposted_entry(int64_t entry_id, std::string& out_error);

    // Strict Double-Entry Audit and Posting (Debits == Credits)
    BatchBalanceAudit audit_unposted_batch(std::string_view account_filter = "") const;
    bool post_all_unposted_strict(std::string_view account_filter, size_t& out_posted_count, std::string& out_error);
    bool create_balancing_counterpart_entry(std::string_view account_filter, std::string& out_message, int64_t* out_id = nullptr);

    bool reverse_posted_entry(int64_t entry_id, std::string_view reversal_date, std::string& out_error);

    // Idiomatic C++23 std::expected APIs (type-safe result / error handling without out-parameters)
    [[nodiscard]] std::expected<void, std::string> try_upsert_account(const ClientAccount& account);
    [[nodiscard]] std::expected<int64_t, std::string> try_record_deposit(
        std::string_view account_number,
        std::string_view date,
        int64_t amount_cents,
        std::string_view description,
        std::string_view tx_code = "DEP100",
        std::string_view group_code = "01",
        int64_t linked_id = 0
    );
    [[nodiscard]] std::expected<int64_t, std::string> try_record_withdrawal(
        std::string_view account_number,
        std::string_view date,
        int64_t amount_cents,
        std::string_view description,
        std::string_view tx_code = "DEB200",
        std::string_view group_code = "01",
        int64_t linked_id = 0
    );
    [[nodiscard]] std::expected<TransferIds, std::string> try_record_transfer(
        std::string_view from_account,
        std::string_view to_account,
        std::string_view date,
        int64_t amount_cents,
        std::string_view description,
        std::string_view tx_code = "TRF300",
        std::string_view group_code = "01"
    );
    [[nodiscard]] std::expected<void, std::string> try_delete_unposted_entry(int64_t entry_id);
    [[nodiscard]] std::expected<size_t, std::string> try_post_all_unposted_strict(std::string_view account_filter = "");
    [[nodiscard]] std::expected<void, std::string> try_reverse_posted_entry(int64_t entry_id, std::string_view reversal_date);
    [[nodiscard]] std::expected<void, std::string> try_export_csv(const StatementFilter& filter, const std::filesystem::path& csv_path) const;
    [[nodiscard]] std::expected<void, std::string> try_export_trial_balance_csv(const std::filesystem::path& csv_path, bool posted_only = false) const;

    // Statement Query by Date Range, Cost Center and General Ledger
    std::pair<std::vector<StatementRow>, StatementSummary> query_statement(const StatementFilter& filter) const;
    TrialBalanceReport compute_trial_balance(bool posted_only = false) const;

    // Currency / date formatting and parsing utilities (delegated to jmoney::domain::format)
    static void set_br_number_format(bool use_br) noexcept { format::set_br_number_format(use_br); }
    static bool is_br_number_format() noexcept { return format::is_br_number_format(); }
    static void set_display_usd_mode(bool use_usd, double ptax_rate = 5.00) noexcept { format::set_display_usd_mode(use_usd, ptax_rate); }
    static bool is_display_usd_mode() noexcept { return format::is_display_usd_mode(); }
    static double ptax_rate() noexcept { return format::ptax_rate(); }

    static std::string format_currency(int64_t cents, bool include_symbol = false) { return format::format_currency(cents, include_symbol); }
    static std::string format_signed_currency(int64_t cents, bool include_symbol = true) { return format::format_signed_currency(cents, include_symbol); }
    static std::optional<int64_t> parse_amount_input(std::string_view raw) { return format::parse_amount_input(raw); }
    static std::optional<std::string> normalize_date(std::string_view raw) { return format::normalize_date(raw); }
    static std::string format_date_br(std::string_view iso_date) { return format::format_date_br(iso_date); }
    static std::string format_date_retro(std::string_view iso_date) { return format::format_date_retro(iso_date); }
    static std::string current_iso_date() { return format::current_iso_date(); }
    static std::string current_time_str() { return format::current_time_str(); }

    const std::filesystem::path& data_path() const noexcept { return data_path_; }
    std::filesystem::path binary_path() const;
    int64_t next_entry_id() const noexcept { return next_id_; }
    uint32_t last_crc32() const noexcept { return last_crc32_; }
    uint64_t revision() const noexcept { return revision_; }

    // Central Bank of Brazil REST API Integration (BACEN SGS / PTAX Open Data)
    bool fetch_bacen_live_indicators(std::string& out_status_message);
    static bool fetch_bacen_indicators_detached(BacenIndicators& in_out_indicators, std::string& out_status_message);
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
    uint64_t revision_ = 0;
    BacenIndicators bacen_indicators_{};
};

} // namespace jmoney::domain
