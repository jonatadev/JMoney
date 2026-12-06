#include "doctest.h"
#include "domain/ledger.hpp"

#include <atomic>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

namespace {

struct TempLedgerDir {
    std::filesystem::path dir;
    std::filesystem::path ledger_path;

    TempLedgerDir() {
        static std::atomic<uint64_t> counter{0};
        auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
        dir = std::filesystem::temp_directory_path() /
              ("jmoney_test_" + std::to_string(stamp) + "_" + std::to_string(counter++));
        std::filesystem::create_directories(dir);
        ledger_path = dir / "jmoney_ledger.dat";
    }

    ~TempLedgerDir() {
        std::error_code ec;
        std::filesystem::remove_all(dir, ec);
    }
};

struct FormatGuard {
    bool prev_br;
    bool prev_usd;
    double prev_ptax;

    FormatGuard()
        : prev_br(jmoney::domain::LedgerEngine::is_br_number_format()),
          prev_usd(jmoney::domain::LedgerEngine::is_display_usd_mode()),
          prev_ptax(jmoney::domain::LedgerEngine::ptax_rate()) {
        jmoney::domain::LedgerEngine::set_br_number_format(false);
        jmoney::domain::LedgerEngine::set_display_usd_mode(false, 5.00);
    }

    ~FormatGuard() {
        jmoney::domain::LedgerEngine::set_br_number_format(prev_br);
        jmoney::domain::LedgerEngine::set_display_usd_mode(prev_usd, prev_ptax);
    }
};

} // namespace

TEST_CASE("Monetary parsing and formatting") {
    using jmoney::domain::LedgerEngine;
    FormatGuard guard;

    SUBCASE("parse_amount_input accepts US, BR, integer, and fractional formats") {
        CHECK(LedgerEngine::parse_amount_input("1200.00") == 120000);
        CHECK(LedgerEngine::parse_amount_input("1,234.56") == 123456);
        CHECK(LedgerEngine::parse_amount_input("1.234,56") == 123456);
        CHECK(LedgerEngine::parse_amount_input("1500,5") == 150050);
        CHECK(LedgerEngine::parse_amount_input("500") == 50000);
        CHECK(LedgerEngine::parse_amount_input("1.000") == 100000);
        CHECK(LedgerEngine::parse_amount_input("  42.75  ") == 4275);
    }

    SUBCASE("parse_amount_input rejects empty, zero, negative, and malformed values") {
        CHECK_FALSE(LedgerEngine::parse_amount_input("").has_value());
        CHECK_FALSE(LedgerEngine::parse_amount_input("0").has_value());
        CHECK_FALSE(LedgerEngine::parse_amount_input("0.00").has_value());
        CHECK_FALSE(LedgerEngine::parse_amount_input("-100.00").has_value());
        CHECK_FALSE(LedgerEngine::parse_amount_input("abc").has_value());
        CHECK_FALSE(LedgerEngine::parse_amount_input("12.3a").has_value());
    }

    SUBCASE("format_currency switches between Mainframe and BR separators and BRL/USD modes") {
        LedgerEngine::set_br_number_format(false);
        LedgerEngine::set_display_usd_mode(false);
        CHECK(LedgerEngine::format_currency(123456, false) == "1,234.56");
        CHECK(LedgerEngine::format_currency(123456, true) == "R$ 1,234.56");
        CHECK(LedgerEngine::format_currency(-50050, true) == "R$ -500.50");

        LedgerEngine::set_br_number_format(true);
        CHECK(LedgerEngine::format_currency(123456, false) == "1.234,56");
        CHECK(LedgerEngine::format_currency(123456, true) == "R$ 1.234,56");

        LedgerEngine::set_br_number_format(false);
        LedgerEngine::set_display_usd_mode(true, 5.00);
        CHECK(LedgerEngine::format_currency(50000, true) == "US$ 100.00");
    }
}

TEST_CASE("Date normalization and formatting") {
    using jmoney::domain::LedgerEngine;

    CHECK(LedgerEngine::normalize_date("2026-02-15") == "2026-02-15");
    CHECK(LedgerEngine::normalize_date("15/02/2026") == "2026-02-15");
    CHECK(LedgerEngine::normalize_date("15022026") == "2026-02-15");
    CHECK(LedgerEngine::normalize_date("29/02/2024") == "2024-02-29"); // Leap year
    CHECK(LedgerEngine::normalize_date("") == "");

    CHECK_FALSE(LedgerEngine::normalize_date("29/02/2025").has_value()); // Non-leap year
    CHECK_FALSE(LedgerEngine::normalize_date("32/01/2026").has_value());
    CHECK_FALSE(LedgerEngine::normalize_date("2026-13-01").has_value());
    CHECK_FALSE(LedgerEngine::normalize_date("invalid").has_value());

    CHECK(LedgerEngine::format_date_br("2026-02-15") == "15/02/2026");
    CHECK(LedgerEngine::format_date_retro("2026-02-15") == "15/02/26");
}

TEST_CASE("Account registry management and fuzzy lookup") {
    TempLedgerDir tmp;
    jmoney::domain::LedgerEngine engine(tmp.ledger_path);
    REQUIRE(engine.load());

    CHECK(engine.accounts().size() == 5);
    CHECK(engine.find_account("1042-0").has_value());
    CHECK(engine.find_account("0001-X").has_value());
    CHECK(engine.find_account_fuzzy("1042").has_value());
    CHECK(engine.find_account_fuzzy("Z-CORP").has_value());

    std::string err;
    jmoney::domain::ClientAccount invalid_acc;
    invalid_acc.account_number = "";
    invalid_acc.name = "NO NUMBER";
    CHECK_FALSE(engine.upsert_account(invalid_acc, err));
    CHECK_FALSE(err.empty());

    jmoney::domain::ClientAccount new_acc;
    new_acc.account_number = "7777-1";
    new_acc.agency = "0001";
    new_acc.name = "TEST CORP LLC";
    new_acc.document = "99.999.999/0001-00";
    new_acc.residence = "RESIDENT (BR)";
    new_acc.opening_balance_cents = 100000;
    REQUIRE(engine.upsert_account(new_acc, err));

    auto found = engine.find_account("7777-1");
    REQUIRE(found.has_value());
    CHECK(found->name == "TEST CORP LLC");
    CHECK(found->opening_balance_cents == 100000);
}

TEST_CASE("Deposits, withdrawals, double-entry transfers, and BACEN PCAM240 Group 46") {
    TempLedgerDir tmp;
    jmoney::domain::LedgerEngine engine(tmp.ledger_path);
    REQUIRE(engine.load());

    std::string err;
    int64_t dep_id = 0;
    REQUIRE(engine.record_deposit("1042-0", "2026-03-01", 250000, "TEST DEPOSIT", "DEP100", "01", 0, err, &dep_id));
    CHECK(dep_id > 0);

    // Reject unknown account or non-positive amount
    CHECK_FALSE(engine.record_deposit("9999-9", "2026-03-01", 1000, "BAD ACCT", "DEP100", "01", 0, err));
    CHECK_FALSE(engine.record_deposit("1042-0", "2026-03-01", 0, "ZERO", "DEP100", "01", 0, err));

    // Double-entry transfer creates 2 linked entries
    int64_t deb_id = 0, cred_id = 0;
    REQUIRE(engine.record_transfer("1042-0", "3010-5", "2026-03-02", 50000, "SUPPLIER WIRE", "TRF300", "01", err, &deb_id, &cred_id));
    CHECK(deb_id > 0);
    CHECK(cred_id == deb_id + 1);

    // Reject same-account transfer
    CHECK_FALSE(engine.record_transfer("1042-0", "1042-0", "2026-03-02", 50000, "SELF", "TRF300", "01", err));

    SUBCASE("BACEN PCAM240 Group 46 enforces linked Type 2 ID and exact amount") {
        int64_t tir_credit_id = 0;
        REQUIRE(engine.record_deposit("2400-8", "2026-03-05", 400000, "TIR TYPE 2 REMITTANCE", "PCAM240", "46", 0, err, &tir_credit_id));

        // Missing linked ID -> rejected
        CHECK_FALSE(engine.record_withdrawal("2400-8", "2026-03-06", 400000, "TIR TYPE 1", "PCAM240", "46", 0, err));
        // Wrong amount -> rejected
        CHECK_FALSE(engine.record_withdrawal("2400-8", "2026-03-06", 399900, "TIR TYPE 1", "PCAM240", "46", tir_credit_id, err));
        // Non-existent linked ID -> rejected
        CHECK_FALSE(engine.record_withdrawal("2400-8", "2026-03-06", 400000, "TIR TYPE 1", "PCAM240", "46", 999999, err));
        // Exact match -> accepted
        int64_t tir_debit_id = 0;
        CHECK(engine.record_withdrawal("2400-8", "2026-03-06", 400000, "TIR TYPE 1 CONV", "PCAM240", "46", tir_credit_id, err, &tir_debit_id));
        CHECK(tir_debit_id > 0);
    }
}

TEST_CASE("Quick-Entry CLI command parser") {
    TempLedgerDir tmp;
    jmoney::domain::LedgerEngine engine(tmp.ledger_path);
    REQUIRE(engine.load());

    std::string msg;
    int64_t created_id = 0;

    CHECK(engine.execute_quick_entry_command("DEB 1042 1200.00 \"OFFICE RENT\"", "", msg, &created_id));
    CHECK(created_id > 0);

    CHECK(engine.execute_quick_entry_command("CRED 500.50 \"CONSULTING\"", "1042-0", msg, &created_id));
    CHECK(created_id > 0);

    CHECK(engine.execute_quick_entry_command("TRF 1042 3010 250.00 \"WIRE\"", "", msg, &created_id));
    CHECK(created_id > 0);

    CHECK_FALSE(engine.execute_quick_entry_command("", "1042-0", msg));
    CHECK_FALSE(engine.execute_quick_entry_command("UNKNOWN 1042 100.00", "", msg));
    CHECK_FALSE(engine.execute_quick_entry_command("DEB 1042 notanumber", "", msg));
}

TEST_CASE("Strict double-entry batch posting, immutability, and reversals") {
    TempLedgerDir tmp;
    jmoney::domain::LedgerEngine engine(tmp.ledger_path);
    REQUIRE(engine.load());

    // Seeded demo data has 3 unbalanced unposted entries
    auto audit = engine.audit_unposted_batch();
    REQUIRE(audit.unposted_count == 3);
    CHECK_FALSE(audit.is_balanced());
    CHECK(audit.discrepancy_cents != 0);

    size_t posted_count = 0;
    std::string err;
    CHECK_FALSE(engine.post_all_unposted_strict("", posted_count, err));
    CHECK(posted_count == 0);

    // Create balancing counterpart on 0001-X
    std::string bal_msg;
    int64_t bal_id = 0;
    REQUIRE(engine.create_balancing_counterpart_entry("", bal_msg, &bal_id));
    CHECK(bal_id > 0);

    auto balanced_audit = engine.audit_unposted_batch();
    CHECK(balanced_audit.is_balanced());
    CHECK(balanced_audit.discrepancy_cents == 0);

    // Now strict posting succeeds
    REQUIRE(engine.post_all_unposted_strict("", posted_count, err));
    CHECK(posted_count == 4);
    CHECK(engine.audit_unposted_batch().unposted_count == 0);

    // Deleting a POSTED entry must fail
    CHECK_FALSE(engine.delete_unposted_entry(1042, err));

    // Reversing a POSTED entry creates a posted EST999 counterpart
    size_t before_count = engine.entries().size();
    REQUIRE(engine.reverse_posted_entry(1042, "2026-03-10", err));
    CHECK(engine.entries().size() == before_count + 1);
    const auto& rev = engine.entries().back();
    CHECK(rev.transaction_code == "EST999");
    CHECK(rev.linked_entry_id == 1042);
    CHECK(rev.status == jmoney::domain::EntryStatus::Posted);
    CHECK(rev.credit_cents == 120000);
    CHECK(rev.debit_cents == 0);

    // Deleting an UNPOSTED entry must succeed
    int64_t tmp_id = 0;
    REQUIRE(engine.record_deposit("1042-0", "2026-03-11", 10000, "TEMP", "DEP100", "01", 0, err, &tmp_id));
    CHECK(engine.delete_unposted_entry(tmp_id, err));
}

TEST_CASE("Statement filtering and running balance calculation") {
    TempLedgerDir tmp;
    jmoney::domain::LedgerEngine engine(tmp.ledger_path);
    REQUIRE(engine.load());

    jmoney::domain::StatementFilter filter;
    filter.account_number = "1042-0";
    filter.start_date = "2026-02-01";
    filter.end_date = "2026-02-28";

    auto [rows, sum] = engine.query_statement(filter);
    CHECK(sum.opening_balance_cents == 708985);
    CHECK(sum.total_credits_cents == 120000);
    CHECK(sum.total_debits_cents == 672500);
    CHECK(sum.closing_balance_cents == 156485);
    CHECK(sum.total_entries == 5);
    REQUIRE(rows.size() == 5);
    CHECK(rows.back().running_balance_cents == sum.closing_balance_cents);

    // Group 46 filter should return only PCAM240 entries
    jmoney::domain::StatementFilter grp46;
    grp46.group_filter = "46";
    auto [g_rows, g_sum] = engine.query_statement(grp46);
    CHECK(g_rows.size() == 2);
    for (const auto& r : g_rows) {
        CHECK(r.entry.group_code == "46");
    }

    // Synthetic vs Analytical scope
    jmoney::domain::StatementFilter synth;
    synth.account_number = "@SYNTHETIC";
    auto [s_rows, s_sum] = engine.query_statement(synth);
    CHECK(s_rows.empty());
}

TEST_CASE("Binary CRC32 persistence, corruption fallback, and CSV export") {
    TempLedgerDir tmp;
    std::string err;

    {
        jmoney::domain::LedgerEngine engine(tmp.ledger_path);
        REQUIRE(engine.load());
        REQUIRE(engine.record_deposit("1042-0", "2026-03-15", 77700, "CRC32 TEST", "DEP100", "01", 0, err));
        CHECK(engine.last_crc32() != 0);
        REQUIRE(std::filesystem::exists(engine.binary_path()));
    }

    // Clean binary reload from main.dat
    {
        jmoney::domain::LedgerEngine reloaded(tmp.ledger_path);
        REQUIRE(reloaded.load());
        CHECK(reloaded.entries().size() == 16);
        CHECK(reloaded.entries().back().description == "CRC32 TEST");
    }

    // Corrupt a byte in main.dat -> CRC32 check fails -> automatic fallback to jmoney_ledger.dat
    {
        auto bin_path = tmp.dir / "main.dat";
        std::fstream f(bin_path, std::ios::in | std::ios::out | std::ios::binary);
        REQUIRE(f.is_open());
        f.seekp(16);
        char bad = '\xFF';
        f.write(&bad, 1);
    }

    {
        jmoney::domain::LedgerEngine recovered(tmp.ledger_path);
        REQUIRE(recovered.load());
        CHECK(recovered.entries().size() == 16);
        CHECK(recovered.entries().back().description == "CRC32 TEST");

        // Export CSV and verify English headers
        auto csv_path = tmp.dir / "statement_export.csv";
        jmoney::domain::StatementFilter filter;
        filter.account_number = "1042-0";
        REQUIRE(recovered.export_csv(filter, csv_path, err));

        std::ifstream in(csv_path);
        REQUIRE(in.is_open());
        std::string header;
        std::getline(in, header);
        CHECK(header == "ID,DATE,TIME,ACCOUNT,COUNTERPART,TRANSACTION,COST_GROUP,DESCRIPTION,DEBIT,CREDIT,RUNNING_BALANCE,STATUS");
    }
}

TEST_CASE("Revision tracking, zero-copy account lookup, and thread-safe currency formatting") {
    TempLedgerDir tmp;
    jmoney::domain::LedgerEngine engine(tmp.ledger_path);
    REQUIRE(engine.load());

    const uint64_t r0 = engine.revision();
    CHECK(r0 > 0);
    CHECK(engine.find_account_ptr("1042-0") != nullptr);
    CHECK(engine.find_account_ptr("NON-EXISTENT") == nullptr);

    std::string err;
    REQUIRE(engine.record_deposit("1042-0", "2026-03-20", 10000, "REV TEST", "DEP100", "01", 0, err));
    CHECK(engine.revision() == r0 + 1);

    // Concurrent formatting & display-mode toggling must be race-free (std::atomic)
    FormatGuard guard;
    std::jthread writer([](std::stop_token) {
        for (int i = 0; i < 200; ++i) {
            jmoney::domain::LedgerEngine::set_br_number_format((i % 2) == 0);
            jmoney::domain::LedgerEngine::set_display_usd_mode((i % 3) == 0, 5.00 + (i % 5) * 0.1);
        }
    });
    std::jthread reader([](std::stop_token) {
        for (int i = 0; i < 200; ++i) {
            std::string s = jmoney::domain::LedgerEngine::format_currency(123456, true);
            CHECK_FALSE(s.empty());
        }
    });
}

TEST_CASE("Trial Balance computation and CSV export") {
    TempLedgerDir tmp;
    jmoney::domain::LedgerEngine engine(tmp.ledger_path);
    REQUIRE(engine.load());

    auto report = engine.compute_trial_balance(false);
    CHECK(report.rows.size() == 5);
    CHECK(report.sum_opening_cents == 2035000);
    CHECK(report.sum_debits_cents > 0);
    CHECK(report.sum_credits_cents > 0);
    CHECK(report.sum_closing_cents == report.sum_opening_cents + report.sum_credits_cents - report.sum_debits_cents);

    // Export trial balance CSV and verify header + total row
    std::string err;
    auto csv_path = tmp.dir / "trial_balance.csv";
    REQUIRE(engine.export_trial_balance_csv(csv_path, err, false));

    std::ifstream in(csv_path);
    REQUIRE(in.is_open());
    std::string header;
    std::getline(in, header);
    CHECK(header == "ACCOUNT,NAME,CLASS,OPENING_BALANCE,TOTAL_DEBITS,TOTAL_CREDITS,CLOSING_BALANCE");

    std::string line, last_line;
    while (std::getline(in, line)) {
        if (!line.empty()) last_line = line;
    }
    CHECK(last_line.find("\"TOTAL\",\"CONSOLIDATED\"") != std::string::npos);
}

TEST_CASE("C++23 std::expected LedgerEngine APIs and domain::format namespace") {
    using namespace jmoney::domain;
    FormatGuard guard;

    CHECK(format::format_currency(123456, true) == "R$ 1,234.56");
    CHECK(format::parse_amount_input("1.234,56") == 123456);
    CHECK(format::normalize_date("15/02/2026") == "2026-02-15");
    CHECK(format::format_date_br("2026-02-15") == "15/02/2026");

    TempLedgerDir tmp;
    LedgerEngine engine(tmp.ledger_path);
    REQUIRE(engine.load());

    // Valid deposit + withdrawal + delete via std::expected
    auto dep_id = engine.try_record_deposit("1042-0", "2026-03-01", 25000, "EXPECTED DEPOSIT");
    REQUIRE(dep_id.has_value());
    CHECK(*dep_id >= 1042);

    auto del_res = engine.try_delete_unposted_entry(*dep_id);
    CHECK(del_res.has_value());

    // Invalid deposit returns std::unexpected with error message
    auto bad_dep = engine.try_record_deposit("9999-9", "2026-03-01", 1000, "MISSING ACCOUNT");
    REQUIRE_FALSE(bad_dep.has_value());
    CHECK_FALSE(bad_dep.error().empty());

    // Balanced double-entry transfer + strict post via std::expected
    auto trf = engine.try_record_transfer("1042-0", "3010-5", "2026-03-02", 15000, "EXPECTED TRANSFER");
    REQUIRE(trf.has_value());
    CHECK(trf->debit_id > 0);
    CHECK(trf->credit_id == trf->debit_id + 1);

    // Demo seed includes an open unposted batch; balance it if needed before strict posting
    if (!engine.audit_unposted_batch("").is_balanced()) {
        std::string bal_msg;
        REQUIRE(engine.create_balancing_counterpart_entry("", bal_msg));
    }

    auto posted = engine.try_post_all_unposted_strict();
    REQUIRE(posted.has_value());
    CHECK(*posted >= 2);

    // Reversal of posted entry + CSV exports via std::expected
    CHECK(engine.try_reverse_posted_entry(trf->debit_id, "2026-03-03").has_value());
    CHECK(engine.try_export_csv(StatementFilter{}, tmp.dir / "expected_stmt.csv").has_value());
    CHECK(engine.try_export_trial_balance_csv(tmp.dir / "expected_trial.csv", false).has_value());
}
