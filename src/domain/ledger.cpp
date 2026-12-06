#include "domain/ledger.hpp"
#include "domain/ledger_internal.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>

namespace jmoney::domain {

using internal::to_upper;
using internal::trim;

namespace {

// Tokenizer that respects double quotes for Quick-Entry (`DEB 1042 1200.00 "Office Rent"`)
std::vector<std::string> tokenize_command(std::string_view input) {
    std::vector<std::string> tokens;
    std::string current;
    bool in_quotes = false;

    for (size_t i = 0; i < input.size(); ++i) {
        char c = input[i];
        if (c == '"') {
            in_quotes = !in_quotes;
            continue;
        }
        if (!in_quotes && std::isspace(static_cast<unsigned char>(c))) {
            if (!current.empty()) {
                tokens.push_back(std::move(current));
                current.clear();
            }
        } else {
            current.push_back(c);
        }
    }
    if (!current.empty()) {
        tokens.push_back(std::move(current));
    }
    return tokens;
}

} // namespace

LedgerEngine::LedgerEngine(std::filesystem::path data_path)
    : data_path_(std::move(data_path)) {}

void LedgerEngine::rebuild_indexes() {
    account_index_.clear();
    account_index_.reserve(accounts_.size());
    for (size_t i = 0; i < accounts_.size(); ++i) {
        account_index_[to_upper(accounts_[i].account_number)] = i;
    }

    entry_index_.clear();
    entry_index_.reserve(entries_.size());
    for (size_t i = 0; i < entries_.size(); ++i) {
        entry_index_[entries_[i].id] = i;
    }
}

void LedgerEngine::seed_demo_data() {
    accounts_.clear();
    entries_.clear();
    next_id_ = 1042;

    accounts_.push_back(ClientAccount{
        "1042-0", "0001", "Z-CORP TECHNOLOGY & SYSTEMS INC.", "12.345.678/0001-90",
        "RESIDENT (BR)", "ANALYTICAL", 500000, "2026-01-02", true
    });
    accounts_.push_back(ClientAccount{
        "2400-8", "0001", "GLOBAL NET HOLDINGS LTD (RDE/ROF)", "ROF-998241-EX",
        "NON-RESIDENT FOREIGN (PCAM240)", "ANALYTICAL", 1200000, "2026-01-05", true
    });
    accounts_.push_back(ClientAccount{
        "3010-5", "0001", "ACME SUPPLIES & LOGISTICS LLC", "45.987.123/0001-11",
        "RESIDENT (BR)", "ANALYTICAL", 250000, "2026-01-10", true
    });
    accounts_.push_back(ClientAccount{
        "4055-2", "0001", "CARLOS EDUARDO MEIRELLES (INDIV.)", "381.902.448-00",
        "RESIDENT (BR)", "ANALYTICAL", 85000, "2026-01-12", true
    });
    accounts_.push_back(ClientAccount{
        "0001-X", "0001", "CENTRAL VAULT / SYNTHETIC CLEARING ACCOUNT", "00.000.000/0001-91",
        "SYNTHETIC ACCOUNT (TREASURY)", "SYNTHETIC", 0, "2026-01-01", true
    });

    auto add_seed = [&](std::string date, std::string time, std::string acc, std::string counter,
                        std::string code, std::string grp, std::string desc,
                        int64_t deb, int64_t cred, int64_t linked, EntryType type, EntryStatus st) {
        entries_.push_back(LedgerEntry{
            next_id_++, std::move(date), std::move(time), std::move(acc), std::move(counter),
            std::move(code), std::move(grp), std::move(desc), deb, cred, linked, type, st
        });
    };

    add_seed("2026-01-15", "09:15:22", "1042-0", "", "DEB200", "01", "OFFICE RENT - JAN (HQ LEASE)", 120000, 0, 0, EntryType::Debit, EntryStatus::Posted);
    add_seed("2026-01-18", "10:40:11", "3010-5", "", "DEP100", "01", "ACME SUPPLIES INC. - CASH DEPOSIT", 0, 45025, 0, EntryType::Credit, EntryStatus::Posted);
    add_seed("2026-01-22", "14:05:49", "1042-0", "", "DEP100", "01", "CLIENT PAYMENT: Z-CORP (INVOICE SETTLEMENT)", 0, 350000, 0, EntryType::Credit, EntryStatus::Posted);
    add_seed("2026-01-25", "11:20:05", "1042-0", "", "DEB200", "01", "UTILITIES - ELECTRIC POWER BILL", 21015, 0, 0, EntryType::Debit, EntryStatus::Posted);
    add_seed("2026-02-01", "16:12:30", "1042-0", "", "DEP100", "01", "CONSULTING FEES - SERVICE RECEIPT", 0, 120000, 0, EntryType::Credit, EntryStatus::Posted);
    add_seed("2026-02-03", "09:50:00", "1042-0", "", "SAQ210", "01", "PETTY CASH REPLENISHMENT", 7500, 0, 0, EntryType::Debit, EntryStatus::Posted);
    add_seed("2026-02-05", "13:33:18", "1042-0", "", "DEB200", "01", "SOFTWARE SUBSCRIPTION - MAINFRAME LICENSE", 15000, 0, 0, EntryType::Debit, EntryStatus::Posted);
    add_seed("2026-02-10", "15:10:42", "2400-8", "", "PCAM240", "46", "TIR TYPE 2 (REMITTANCE) - NON-RESIDENT CREDIT", 0, 850000, 0, EntryType::Credit, EntryStatus::Posted);
    add_seed("2026-02-12", "15:45:09", "2400-8", "", "PCAM240", "46", "TIR TYPE 1 (INFLOW) - RDE/ROF INVESTMENT CONV.", 850000, 0, 1049, EntryType::Debit, EntryStatus::Posted);
    add_seed("2026-02-14", "10:05:19", "3010-5", "", "DEP100", "01", "REFUND: OVERPAYMENT BILLING ADJUSTMENT", 0, 12550, 0, EntryType::Credit, EntryStatus::Posted);
    add_seed("2026-02-15", "11:18:00", "1042-0", "4055-2", "TRF300", "01", "PAYROLL BATCH #04 - EXECUTIVE SALARY TRANSFER", 540000, 0, 1053, EntryType::Transfer, EntryStatus::Posted);
    add_seed("2026-02-15", "11:18:00", "4055-2", "1042-0", "TRF300", "01", "PAYROLL BATCH #04 - SALARY CREDIT RECEIVED", 0, 540000, 1052, EntryType::Transfer, EntryStatus::Posted);
    add_seed("2026-02-16", "16:00:00", "1042-0", "", "PESP580", "11", "TAX WITHHOLDING / ACCOUNT REGISTRATION FEE", 110000, 0, 0, EntryType::Fee, EntryStatus::Unposted);
    add_seed("2026-02-20", "17:22:10", "4055-2", "", "DEP100", "01", "DIVIDEND PAYOUT - SHAREHOLDER CREDIT", 0, 80000, 0, EntryType::Credit, EntryStatus::Unposted);
    add_seed("2026-02-22", "12:04:55", "3010-5", "", "DEB200", "01", "COURIER SERVICES - DOCUMENT DISPATCH", 2500, 0, 0, EntryType::Debit, EntryStatus::Unposted);
    rebuild_indexes();
    ++revision_;
}

const ClientAccount* LedgerEngine::find_account_ptr(std::string_view account_number) const {
    std::string target = to_upper(trim(account_number));
    if (auto it = account_index_.find(target); it != account_index_.end() && it->second < accounts_.size()) {
        return &accounts_[it->second];
    }
    for (const auto& a : accounts_) {
        if (to_upper(a.account_number) == target) {
            return &a;
        }
    }
    return nullptr;
}

std::optional<ClientAccount> LedgerEngine::find_account(std::string_view account_number) const {
    if (const ClientAccount* ptr = find_account_ptr(account_number)) {
        return *ptr;
    }
    return std::nullopt;
}

std::optional<ClientAccount> LedgerEngine::find_account_fuzzy(std::string_view prefix_or_number) const {
    if (auto exact = find_account(prefix_or_number)) {
        return exact;
    }
    std::string target = to_upper(trim(prefix_or_number));
    if (target.empty()) return std::nullopt;
    for (const auto& a : accounts_) {
        std::string acc_up = to_upper(a.account_number);
        if (acc_up.starts_with(target) || to_upper(a.name).find(target) != std::string::npos) {
            return a;
        }
    }
    return std::nullopt;
}

bool LedgerEngine::upsert_account(const ClientAccount& account, std::string& out_error) {
    std::string acc_num = to_upper(trim(account.account_number));
    if (acc_num.empty()) {
        out_error = "ACCOUNT NUMBER IS REQUIRED.";
        return false;
    }
    std::string name = to_upper(trim(account.name));
    if (name.empty()) {
        out_error = "ACCOUNT HOLDER / LEGAL ENTITY NAME IS REQUIRED.";
        return false;
    }

    for (auto& existing : accounts_) {
        if (to_upper(existing.account_number) == acc_num) {
            existing.agency = account.agency.empty() ? "0001" : to_upper(trim(account.agency));
            existing.name = name;
            existing.document = to_upper(trim(account.document));
            existing.residence = account.residence.empty() ? "RESIDENT (BR)" : to_upper(trim(account.residence));
            if (!account.account_class.empty()) existing.account_class = to_upper(trim(account.account_class));
            existing.opening_balance_cents = account.opening_balance_cents;
            existing.active = account.active;
            ++revision_;
            save();
            return true;
        }
    }

    ClientAccount created = account;
    created.account_number = acc_num;
    created.agency = account.agency.empty() ? "0001" : to_upper(trim(account.agency));
    created.name = name;
    created.document = to_upper(trim(account.document));
    created.residence = account.residence.empty() ? "RESIDENT (BR)" : to_upper(trim(account.residence));
    created.account_class = account.account_class.empty() ? "ANALYTICAL" : to_upper(trim(account.account_class));
    if (created.created_date.empty()) {
        created.created_date = current_iso_date();
    }
    accounts_.push_back(std::move(created));
    rebuild_indexes();
    ++revision_;
    save();
    return true;
}

bool LedgerEngine::record_deposit(
    std::string_view account_number,
    std::string_view date,
    int64_t amount_cents,
    std::string_view description,
    std::string_view tx_code,
    std::string_view group_code,
    int64_t linked_id,
    std::string& out_error,
    int64_t* out_id
) {
    auto acc = find_account_fuzzy(account_number);
    if (!acc) {
        out_error = "CHECKING ACCOUNT '" + std::string(account_number) + "' NOT FOUND IN REGISTRY.";
        return false;
    }
    if (amount_cents <= 0) {
        out_error = "DEPOSIT/CREDIT AMOUNT MUST BE GREATER THAN ZERO.";
        return false;
    }
    auto norm_date = normalize_date(date);
    if (!norm_date || norm_date->empty()) {
        out_error = "INVALID DATE. USE DD/MM/YYYY OR YYYY-MM-DD.";
        return false;
    }

    LedgerEntry entry;
    entry.id = next_id_++;
    entry.date = *norm_date;
    entry.time = current_time_str();
    entry.account_number = acc->account_number;
    entry.transaction_code = tx_code.empty() ? "DEP100" : to_upper(trim(tx_code));
    entry.group_code = group_code.empty() ? "01" : to_upper(trim(group_code));
    entry.description = description.empty() ? "CHECKING ACCOUNT DEPOSIT" : to_upper(trim(description));
    entry.debit_cents = 0;
    entry.credit_cents = amount_cents;
    entry.linked_entry_id = linked_id;
    entry.type = EntryType::Credit;
    entry.status = EntryStatus::Unposted;

    if (out_id) *out_id = entry.id;
    entry_index_[entry.id] = entries_.size();
    entries_.push_back(std::move(entry));
    ++revision_;
    save();
    return true;
}

bool LedgerEngine::record_withdrawal(
    std::string_view account_number,
    std::string_view date,
    int64_t amount_cents,
    std::string_view description,
    std::string_view tx_code,
    std::string_view group_code,
    int64_t linked_id,
    std::string& out_error,
    int64_t* out_id
) {
    auto acc = find_account_fuzzy(account_number);
    if (!acc) {
        out_error = "CHECKING ACCOUNT '" + std::string(account_number) + "' NOT FOUND IN REGISTRY.";
        return false;
    }
    if (amount_cents <= 0) {
        out_error = "WITHDRAWAL/DEBIT AMOUNT MUST BE GREATER THAN ZERO.";
        return false;
    }
    auto norm_date = normalize_date(date);
    if (!norm_date || norm_date->empty()) {
        out_error = "INVALID DATE. USE DD/MM/YYYY OR YYYY-MM-DD.";
        return false;
    }

    std::string grp = group_code.empty() ? "01" : to_upper(trim(group_code));
    if (grp == "46") {
        if (linked_id <= 0) {
            out_error = "BACEN PCAM240 (GROUP 46): LINKAGE TO TYPE 2 (REMITTANCE/CREDIT) ENTRY ID# IS REQUIRED.";
            return false;
        }
        const LedgerEntry* linked_ptr = nullptr;
        if (auto it = entry_index_.find(linked_id); it != entry_index_.end() && it->second < entries_.size()) {
            linked_ptr = &entries_[it->second];
        } else {
            for (const auto& e : entries_) {
                if (e.id == linked_id) {
                    linked_ptr = &e;
                    break;
                }
            }
        }
        if (!linked_ptr) {
            out_error = "BACEN PCAM240: LINKED ENTRY ID# " + std::to_string(linked_id) + " NOT FOUND.";
            return false;
        }
        if (linked_ptr->credit_cents != amount_cents) {
            out_error = "BACEN PCAM240: DEBIT AMOUNT (" + format_currency(amount_cents, true) +
                        ") DOES NOT MATCH LINKED TYPE 2 ENTRY (" + format_currency(linked_ptr->credit_cents, true) + ").";
            return false;
        }
    }

    LedgerEntry entry;
    entry.id = next_id_++;
    entry.date = *norm_date;
    entry.time = current_time_str();
    entry.account_number = acc->account_number;
    entry.transaction_code = tx_code.empty() ? "DEB200" : to_upper(trim(tx_code));
    entry.group_code = grp;
    entry.description = description.empty() ? "CHECKING ACCOUNT WITHDRAWAL / DEBIT" : to_upper(trim(description));
    entry.debit_cents = amount_cents;
    entry.credit_cents = 0;
    entry.linked_entry_id = linked_id;
    entry.type = (entry.transaction_code == "PESP580") ? EntryType::Fee : EntryType::Debit;
    entry.status = EntryStatus::Unposted;

    if (out_id) *out_id = entry.id;
    entry_index_[entry.id] = entries_.size();
    entries_.push_back(std::move(entry));
    ++revision_;
    save();
    return true;
}

bool LedgerEngine::record_transfer(
    std::string_view from_account,
    std::string_view to_account,
    std::string_view date,
    int64_t amount_cents,
    std::string_view description,
    std::string_view tx_code,
    std::string_view group_code,
    std::string& out_error,
    int64_t* out_debit_id,
    int64_t* out_credit_id
) {
    auto from_acc = find_account_fuzzy(from_account);
    if (!from_acc) {
        out_error = "SOURCE ACCOUNT (DEBIT) NOT FOUND.";
        return false;
    }
    auto to_acc = find_account_fuzzy(to_account);
    if (!to_acc) {
        out_error = "DESTINATION ACCOUNT (CREDIT) NOT FOUND.";
        return false;
    }
    if (from_acc->account_number == to_acc->account_number) {
        out_error = "SOURCE AND DESTINATION ACCOUNTS CANNOT BE THE SAME.";
        return false;
    }
    if (amount_cents <= 0) {
        out_error = "TRANSFER AMOUNT MUST BE GREATER THAN ZERO.";
        return false;
    }
    auto norm_date = normalize_date(date);
    if (!norm_date || norm_date->empty()) {
        out_error = "INVALID DATE. USE DD/MM/YYYY OR YYYY-MM-DD.";
        return false;
    }

    int64_t id_deb = next_id_++;
    int64_t id_cred = next_id_++;
    std::string now_time = current_time_str();
    std::string code = tx_code.empty() ? "TRF300" : to_upper(trim(tx_code));
    std::string grp = group_code.empty() ? "01" : to_upper(trim(group_code));
    std::string base_desc = description.empty() ? "INTER-ACCOUNT TRANSFER" : to_upper(trim(description));

    LedgerEntry deb;
    deb.id = id_deb;
    deb.date = *norm_date;
    deb.time = now_time;
    deb.account_number = from_acc->account_number;
    deb.counterpart_account = to_acc->account_number;
    deb.transaction_code = code;
    deb.group_code = grp;
    deb.description = base_desc + " -> ACCT " + to_acc->account_number;
    deb.debit_cents = amount_cents;
    deb.credit_cents = 0;
    deb.linked_entry_id = id_cred;
    deb.type = EntryType::Transfer;
    deb.status = EntryStatus::Unposted;

    LedgerEntry cred;
    cred.id = id_cred;
    cred.date = *norm_date;
    cred.time = now_time;
    cred.account_number = to_acc->account_number;
    cred.counterpart_account = from_acc->account_number;
    cred.transaction_code = code;
    cred.group_code = grp;
    cred.description = base_desc + " <- ACCT " + from_acc->account_number;
    cred.debit_cents = 0;
    cred.credit_cents = amount_cents;
    cred.linked_entry_id = id_deb;
    cred.type = EntryType::Transfer;
    cred.status = EntryStatus::Unposted;

    if (out_debit_id) *out_debit_id = id_deb;
    if (out_credit_id) *out_credit_id = id_cred;

    entry_index_[deb.id] = entries_.size();
    entries_.push_back(std::move(deb));
    entry_index_[cred.id] = entries_.size();
    entries_.push_back(std::move(cred));
    ++revision_;
    save();
    return true;
}

bool LedgerEngine::execute_quick_entry_command(
    std::string_view command_line,
    std::string_view default_account,
    std::string& out_message,
    int64_t* out_created_id
) {
    auto tokens = tokenize_command(command_line);
    if (tokens.empty()) {
        out_message = "EMPTY COMMAND. E.G.: DEB 1042 1200.00 \"RENT\" OR CRED 1042 500.00 \"DEPOSIT\"";
        return false;
    }

    std::string verb = to_upper(tokens[0]);
    std::string today = current_iso_date();

    // Transfer syntax: TRF <from> <to> <amount> [description...]
    if (verb == "TRF" || verb == "TIR" || verb == "TRANSF" || verb == "TRANSFER") {
        if (tokens.size() < 4) {
            out_message = "TRF SYNTAX: TRF <FROM_ACCT> <TO_ACCT> <AMOUNT> \"DESCRIPTION\"";
            return false;
        }
        auto cents = parse_amount_input(tokens[3]);
        if (!cents) {
            out_message = "INVALID AMOUNT IN TRF COMMAND: '" + tokens[3] + "'";
            return false;
        }
        std::string desc = "QUICK TRANSFER";
        if (tokens.size() >= 5) {
            desc.clear();
            for (size_t i = 4; i < tokens.size(); ++i) {
                if (!desc.empty()) desc.push_back(' ');
                desc.append(tokens[i]);
            }
        }
        int64_t did = 0, cid = 0;
        std::string err;
        if (!record_transfer(tokens[1], tokens[2], today, *cents, desc, "TRF300", "01", err, &did, &cid)) {
            out_message = err;
            return false;
        }
        if (out_created_id) *out_created_id = did;
        out_message = "DOUBLE-ENTRY TRANSFER (ID#" + std::to_string(did) + "/#" + std::to_string(cid) +
                      ") OF " + format_currency(*cents, true) + " RECORDED!";
        return true;
    }

    // Deposit/Credit or Withdrawal/Debit syntax:
    // DEB <acct> <amount> [description...]  OR  DEB <amount> [description...] (using default_account)
    bool is_debit = (verb == "DEB" || verb == "DEBIT" || verb == "WITHDRAW" || verb == "WDR" || verb == "PAY" || verb == "DEBITO" || verb == "SAQ");
    bool is_credit = (verb == "CRED" || verb == "CREDIT" || verb == "DEP" || verb == "DEPOSIT" || verb == "REC" || verb == "CREDITO");

    if (!is_debit && !is_credit) {
        out_message = "UNKNOWN OPERATION '" + verb + "'. USE: DEB, CRED, DEP, WDR OR TRF.";
        return false;
    }

    if (tokens.size() < 2) {
        out_message = "SYNTAX: " + verb + " <ACCOUNT> <AMOUNT> \"DESCRIPTION\"";
        return false;
    }

    std::string acc_token;
    std::string amt_token;
    size_t desc_start_idx = 3;

    // Check if tokens[1] is an account or directly an amount
    auto maybe_acc = find_account_fuzzy(tokens[1]);
    if (maybe_acc && tokens.size() >= 3) {
        acc_token = maybe_acc->account_number;
        amt_token = tokens[2];
        desc_start_idx = 3;
    } else if (!default_account.empty()) {
        acc_token = std::string(default_account);
        amt_token = tokens[1];
        desc_start_idx = 2;
    } else if (maybe_acc) {
        out_message = "MISSING AMOUNT! E.G.: " + verb + " " + maybe_acc->account_number + " 1200.00 \"DESCRIPTION\"";
        return false;
    } else {
        acc_token = tokens[1];
        amt_token = (tokens.size() >= 3) ? tokens[2] : "";
        desc_start_idx = 3;
    }

    auto cents = parse_amount_input(amt_token);
    if (!cents) {
        out_message = "INVALID MONETARY AMOUNT: '" + amt_token + "'. E.G.: 1200.00";
        return false;
    }

    std::string desc;
    for (size_t i = desc_start_idx; i < tokens.size(); ++i) {
        if (!desc.empty()) desc.push_back(' ');
        desc.append(tokens[i]);
    }
    if (desc.empty()) {
        desc = is_debit ? "QUICK DEBIT ENTRY" : "QUICK CREDIT ENTRY";
    }

    int64_t new_id = 0;
    std::string err;
    bool ok = false;
    if (is_debit) {
        ok = record_withdrawal(acc_token, today, *cents, desc, "DEB200", "01", 0, err, &new_id);
    } else {
        ok = record_deposit(acc_token, today, *cents, desc, "DEP100", "01", 0, err, &new_id);
    }

    if (!ok) {
        out_message = err;
        return false;
    }

    if (out_created_id) *out_created_id = new_id;
    out_message = (is_debit ? "DEBIT" : "CREDIT") + std::string(" ID# ") + std::to_string(new_id) +
                  " [ACCT " + acc_token + "] " + format_currency(*cents, true) + " RECORDED IN REAL TIME!";
    return true;
}

bool LedgerEngine::delete_unposted_entry(int64_t entry_id, std::string& out_error) {
    auto it = std::find_if(entries_.begin(), entries_.end(), [&](const LedgerEntry& e) {
        return e.id == entry_id;
    });
    if (it == entries_.end()) {
        out_error = "ENTRY ID# " + std::to_string(entry_id) + " NOT FOUND.";
        return false;
    }
    if (it->status == EntryStatus::Posted) {
        out_error = "ENTRY ID# " + std::to_string(entry_id) + " IS ALREADY POSTED! USE REVERSAL (COUNTERPART ENTRY).";
        return false;
    }

    int64_t partner_id = (it->type == EntryType::Transfer) ? it->linked_entry_id : 0;
    entries_.erase(it);

    if (partner_id > 0) {
        auto pit = std::find_if(entries_.begin(), entries_.end(), [&](const LedgerEntry& e) {
            return e.id == partner_id && e.status == EntryStatus::Unposted;
        });
        if (pit != entries_.end()) {
            entries_.erase(pit);
        }
    }
    rebuild_indexes();
    ++revision_;
    save();
    return true;
}

BatchBalanceAudit LedgerEngine::audit_unposted_batch(std::string_view account_filter) const {
    std::string acc = to_upper(trim(account_filter));
    if (acc.starts_with("@")) acc.clear(); // Class filters audit the full batch

    BatchBalanceAudit audit{};
    for (const auto& e : entries_) {
        if (e.status == EntryStatus::Unposted) {
            if (acc.empty() || to_upper(e.account_number) == acc) {
                audit.unposted_count++;
                audit.unposted_debits_cents += e.debit_cents;
                audit.unposted_credits_cents += e.credit_cents;
            }
        }
    }
    audit.discrepancy_cents = audit.unposted_credits_cents - audit.unposted_debits_cents;
    return audit;
}

bool LedgerEngine::post_all_unposted_strict(std::string_view account_filter, size_t& out_posted_count, std::string& out_error) {
    out_posted_count = 0;
    auto audit = audit_unposted_batch(account_filter);

    if (audit.unposted_count == 0) {
        out_error = "NO PENDING (UNPOSTED) ENTRIES IN THE CURRENT BATCH.";
        return false;
    }

    // Strict Double-Entry Verification: Total Unposted Debits MUST equal Total Unposted Credits!
    if (audit.unposted_debits_cents != audit.unposted_credits_cents) {
        std::ostringstream oss;
        oss << "DOUBLE-ENTRY VIOLATION IN BATCH! "
            << "BATCH DEBITS: " << format_currency(audit.unposted_debits_cents, true)
            << " != BATCH CREDITS: " << format_currency(audit.unposted_credits_cents, true)
            << " (DIFF: " << format_signed_currency(audit.discrepancy_cents, true) << ").";
        out_error = oss.str();
        return false;
    }

    std::string acc = to_upper(trim(account_filter));
    if (acc.starts_with("@")) acc.clear();

    for (auto& e : entries_) {
        if (e.status == EntryStatus::Unposted) {
            if (acc.empty() || to_upper(e.account_number) == acc) {
                e.status = EntryStatus::Posted;
                ++out_posted_count;
            }
        }
    }
    if (out_posted_count > 0) {
        ++revision_;
        save();
    }
    return true;
}

bool LedgerEngine::create_balancing_counterpart_entry(std::string_view account_filter, std::string& out_message, int64_t* out_id) {
    auto audit = audit_unposted_batch(account_filter);
    if (audit.unposted_count == 0) {
        out_message = "NO PENDING BATCH TO BALANCE.";
        return false;
    }
    if (audit.discrepancy_cents == 0) {
        out_message = "CURRENT BATCH IS ALREADY PERFECTLY BALANCED (DEBITS == CREDITS).";
        return true;
    }

    // Ensure synthetic clearing account exists
    if (!find_account("0001-X")) {
        std::string dummy_err;
        upsert_account(ClientAccount{
            "0001-X", "0001", "CENTRAL VAULT / SYNTHETIC CLEARING ACCOUNT",
            "00.000.000/0001-91", "SYNTHETIC ACCOUNT (TREASURY)", "SYNTHETIC", 0, current_iso_date(), true
        }, dummy_err);
    }

    std::string target_acc = (!account_filter.empty() && !account_filter.starts_with("@"))
                                 ? std::string(account_filter)
                                 : std::string("0001-X");

    LedgerEntry bal;
    bal.id = next_id_++;
    bal.date = current_iso_date();
    bal.time = current_time_str();
    bal.account_number = target_acc;
    bal.counterpart_account = "0001-X";
    bal.transaction_code = "CMP700";
    bal.group_code = "01";
    bal.status = EntryStatus::Unposted;

    if (audit.discrepancy_cents > 0) {
        // Credits > Debits: we need a balancing Debit of `discrepancy_cents`
        bal.debit_cents = audit.discrepancy_cents;
        bal.credit_cents = 0;
        bal.type = EntryType::Debit;
        bal.description = "AUTO CLEARING COUNTERPART CENTRAL VAULT (DOUBLE-ENTRY)";
    } else {
        // Debits > Credits: we need a balancing Credit of `-discrepancy_cents`
        bal.debit_cents = 0;
        bal.credit_cents = -audit.discrepancy_cents;
        bal.type = EntryType::Credit;
        bal.description = "AUTO FUNDING COUNTERPART CENTRAL VAULT (DOUBLE-ENTRY)";
    }

    if (out_id) *out_id = bal.id;
    entry_index_[bal.id] = entries_.size();
    entries_.push_back(std::move(bal));
    ++revision_;
    save();

    out_message = "ACCOUNTING COUNTERPART CREATED ON ACCOUNT " + target_acc +
                  "! BATCH NOW HAS DEBITS == CREDITS (PRESS [F7] TO POST).";
    return true;
}

bool LedgerEngine::reverse_posted_entry(int64_t entry_id, std::string_view reversal_date, std::string& out_error) {
    const LedgerEntry* orig = nullptr;
    for (const auto& e : entries_) {
        if (e.id == entry_id) {
            orig = &e;
            break;
        }
    }
    if (!orig) {
        out_error = "ENTRY ID# " + std::to_string(entry_id) + " NOT FOUND.";
        return false;
    }
    if (orig->status != EntryStatus::Posted) {
        out_error = "ENTRY NOT YET POSTED (UNPOSTED). USE [F4] DEL TO DELETE.";
        return false;
    }

    auto norm_date = normalize_date(reversal_date);
    std::string dt = (norm_date && !norm_date->empty()) ? *norm_date : current_iso_date();

    LedgerEntry rev;
    rev.id = next_id_++;
    rev.date = dt;
    rev.time = current_time_str();
    rev.account_number = orig->account_number;
    rev.counterpart_account = orig->counterpart_account;
    rev.transaction_code = "EST999";
    rev.group_code = orig->group_code;
    rev.description = "REVERSAL ENTRY #" + std::to_string(orig->id) + " (" + orig->description.substr(0, 22) + ")";
    rev.debit_cents = orig->credit_cents;
    rev.credit_cents = orig->debit_cents;
    rev.linked_entry_id = orig->id;
    rev.type = (rev.credit_cents > 0) ? EntryType::Credit : EntryType::Debit;
    rev.status = EntryStatus::Posted;

    entries_.push_back(std::move(rev));
    rebuild_indexes();
    ++revision_;
    save();
    return true;
}

std::pair<std::vector<StatementRow>, StatementSummary> LedgerEngine::query_statement(const StatementFilter& filter) const {
    std::string acc_filter = to_upper(trim(filter.account_number));
    std::string start_dt = trim(filter.start_date);
    std::string end_dt = trim(filter.end_date);
    std::string grp_filter = to_upper(trim(filter.group_filter));
    std::string query_upper = to_upper(trim(filter.search_query));

    StatementSummary summary{};

    auto matches_account_scope = [&](std::string_view acc_num) -> bool {
        if (acc_filter.empty()) return true;
        if (acc_filter == "@SYNTHETIC" || acc_filter == "@ANALYTICAL" ||
            acc_filter == "@SINTETICA" || acc_filter == "@ANALITICA") {
            bool want_synth = (acc_filter == "@SYNTHETIC" || acc_filter == "@SINTETICA");
            const ClientAccount* acc_obj = find_account_ptr(acc_num);
            if (!acc_obj) return !want_synth;
            std::string cls = to_upper(acc_obj->account_class);
            bool is_synth = (cls == "SYNTHETIC" || cls == "SINTETICA");
            return want_synth ? is_synth : !is_synth;
        }
        return to_upper(acc_num) == acc_filter;
    };

    for (const auto& acc : accounts_) {
        if (matches_account_scope(acc.account_number)) {
            summary.opening_balance_cents += acc.opening_balance_cents;
        }
    }

    std::vector<const LedgerEntry*> sorted_entries;
    sorted_entries.reserve(entries_.size());
    for (const auto& e : entries_) {
        if (!matches_account_scope(e.account_number)) {
            continue;
        }
        if (filter.posted_only && e.status != EntryStatus::Posted) {
            continue;
        }
        sorted_entries.push_back(&e);
    }

    std::sort(sorted_entries.begin(), sorted_entries.end(), [](const LedgerEntry* a, const LedgerEntry* b) {
        if (a->date != b->date) return a->date < b->date;
        return a->id < b->id;
    });

    int64_t running = summary.opening_balance_cents;
    std::vector<StatementRow> rows;
    rows.reserve(sorted_entries.size());

    for (const LedgerEntry* e : sorted_entries) {
        if (!start_dt.empty() && e->date < start_dt) {
            running += (e->credit_cents - e->debit_cents);
            summary.opening_balance_cents = running;
            continue;
        }

        if (!end_dt.empty() && e->date > end_dt) {
            continue;
        }

        // Filter by Cost Center / Group Code if specified
        if (!grp_filter.empty() && to_upper(e->group_code) != grp_filter) {
            continue;
        }

        running += (e->credit_cents - e->debit_cents);

        if (!query_upper.empty()) {
            bool match = false;
            if (to_upper(e->description).find(query_upper) != std::string::npos) match = true;
            else if (to_upper(e->transaction_code).find(query_upper) != std::string::npos) match = true;
            else if (to_upper(e->account_number).find(query_upper) != std::string::npos) match = true;
            else if (to_upper(e->group_code).find(query_upper) != std::string::npos) match = true;
            else if (std::to_string(e->id).find(query_upper) != std::string::npos) match = true;
            if (!match) continue;
        }

        summary.total_debits_cents += e->debit_cents;
        summary.total_credits_cents += e->credit_cents;
        summary.total_entries++;
        if (e->status == EntryStatus::Unposted) {
            summary.unposted_entries++;
            summary.unposted_debits_cents += e->debit_cents;
            summary.unposted_credits_cents += e->credit_cents;
        }

        rows.push_back(StatementRow{*e, running});
    }

    summary.net_diff_cents = summary.total_credits_cents - summary.total_debits_cents;
    summary.closing_balance_cents = summary.opening_balance_cents + summary.net_diff_cents;
    summary.unposted_diff_cents = summary.unposted_credits_cents - summary.unposted_debits_cents;

    return {std::move(rows), summary};
}

TrialBalanceReport LedgerEngine::compute_trial_balance(bool posted_only) const {
    TrialBalanceReport report;
    report.rows.reserve(accounts_.size());

    std::unordered_map<std::string, size_t> row_idx;
    row_idx.reserve(accounts_.size());
    for (const auto& acc : accounts_) {
        TrialBalanceRow r;
        r.account_number = acc.account_number;
        r.name = acc.name;
        r.account_class = acc.account_class;
        r.opening_balance_cents = acc.opening_balance_cents;
        r.closing_balance_cents = acc.opening_balance_cents;
        row_idx[to_upper(acc.account_number)] = report.rows.size();
        report.rows.push_back(std::move(r));
    }

    for (const auto& e : entries_) {
        if (posted_only && e.status != EntryStatus::Posted) {
            continue;
        }
        auto it = row_idx.find(to_upper(e.account_number));
        if (it != row_idx.end()) {
            auto& r = report.rows[it->second];
            r.total_debits_cents += e.debit_cents;
            r.total_credits_cents += e.credit_cents;
        }
    }

    for (auto& r : report.rows) {
        r.closing_balance_cents = r.opening_balance_cents + r.total_credits_cents - r.total_debits_cents;
        report.sum_opening_cents += r.opening_balance_cents;
        report.sum_debits_cents += r.total_debits_cents;
        report.sum_credits_cents += r.total_credits_cents;
        report.sum_closing_cents += r.closing_balance_cents;
    }

    return report;
}

std::expected<void, std::string> LedgerEngine::try_upsert_account(const ClientAccount& account) {
    std::string err;
    if (!upsert_account(account, err)) {
        return std::unexpected(std::move(err));
    }
    return {};
}

std::expected<int64_t, std::string> LedgerEngine::try_record_deposit(
    std::string_view account_number,
    std::string_view date,
    int64_t amount_cents,
    std::string_view description,
    std::string_view tx_code,
    std::string_view group_code,
    int64_t linked_id
) {
    std::string err;
    int64_t new_id = 0;
    if (!record_deposit(account_number, date, amount_cents, description, tx_code, group_code, linked_id, err, &new_id)) {
        return std::unexpected(std::move(err));
    }
    return new_id;
}

std::expected<int64_t, std::string> LedgerEngine::try_record_withdrawal(
    std::string_view account_number,
    std::string_view date,
    int64_t amount_cents,
    std::string_view description,
    std::string_view tx_code,
    std::string_view group_code,
    int64_t linked_id
) {
    std::string err;
    int64_t new_id = 0;
    if (!record_withdrawal(account_number, date, amount_cents, description, tx_code, group_code, linked_id, err, &new_id)) {
        return std::unexpected(std::move(err));
    }
    return new_id;
}

std::expected<TransferIds, std::string> LedgerEngine::try_record_transfer(
    std::string_view from_account,
    std::string_view to_account,
    std::string_view date,
    int64_t amount_cents,
    std::string_view description,
    std::string_view tx_code,
    std::string_view group_code
) {
    std::string err;
    TransferIds ids{};
    if (!record_transfer(from_account, to_account, date, amount_cents, description, tx_code, group_code, err, &ids.debit_id, &ids.credit_id)) {
        return std::unexpected(std::move(err));
    }
    return ids;
}

std::expected<void, std::string> LedgerEngine::try_delete_unposted_entry(int64_t entry_id) {
    std::string err;
    if (!delete_unposted_entry(entry_id, err)) {
        return std::unexpected(std::move(err));
    }
    return {};
}

std::expected<size_t, std::string> LedgerEngine::try_post_all_unposted_strict(std::string_view account_filter) {
    size_t posted = 0;
    std::string err;
    if (!post_all_unposted_strict(account_filter, posted, err)) {
        return std::unexpected(std::move(err));
    }
    return posted;
}

std::expected<void, std::string> LedgerEngine::try_reverse_posted_entry(int64_t entry_id, std::string_view reversal_date) {
    std::string err;
    if (!reverse_posted_entry(entry_id, reversal_date, err)) {
        return std::unexpected(std::move(err));
    }
    return {};
}

std::expected<void, std::string> LedgerEngine::try_export_csv(const StatementFilter& filter, const std::filesystem::path& csv_path) const {
    std::string err;
    if (!export_csv(filter, csv_path, err)) {
        return std::unexpected(std::move(err));
    }
    return {};
}

std::expected<void, std::string> LedgerEngine::try_export_trial_balance_csv(const std::filesystem::path& csv_path, bool posted_only) const {
    std::string err;
    if (!export_trial_balance_csv(csv_path, err, posted_only)) {
        return std::unexpected(std::move(err));
    }
    return {};
}

} // namespace jmoney::domain
