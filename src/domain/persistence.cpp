#include "domain/ledger.hpp"
#include "domain/ledger_internal.hpp"

#include <cstring>
#include <fstream>

namespace jmoney::domain {

using internal::parse_int_sv;
using internal::sanitize_pipe;
using internal::split_pipe_view;
using internal::trim;

namespace {

// IEEE 802.3 CRC32 for binary integrity verification
uint32_t update_crc32(uint32_t crc, const void* data, size_t length) {
    const auto* bytes = static_cast<const uint8_t*>(data);
    uint32_t c = ~crc;
    for (size_t i = 0; i < length; ++i) {
        c ^= bytes[i];
        for (int k = 0; k < 8; ++k) {
            c = (c >> 1) ^ (0xEDB88320u & (-(static_cast<int32_t>(c & 1))));
        }
    }
    return ~c;
}

template <typename T>
void write_pod(std::ostream& os, const T& val, uint32_t& crc) {
    os.write(reinterpret_cast<const char*>(&val), sizeof(T));
    crc = update_crc32(crc, &val, sizeof(T));
}

void write_bin_str(std::ostream& os, const std::string& s, uint32_t& crc) {
    uint32_t len = static_cast<uint32_t>(s.size());
    write_pod(os, len, crc);
    if (len > 0) {
        os.write(s.data(), len);
        crc = update_crc32(crc, s.data(), len);
    }
}

template <typename T>
bool read_pod(std::istream& is, T& val, uint32_t& crc) {
    if (!is.read(reinterpret_cast<char*>(&val), sizeof(T))) return false;
    crc = update_crc32(crc, &val, sizeof(T));
    return true;
}

bool read_bin_str(std::istream& is, std::string& s, uint32_t& crc) {
    uint32_t len = 0;
    if (!read_pod(is, len, crc)) return false;
    if (len > 65536) return false;
    s.resize(len);
    if (len > 0) {
        if (!is.read(s.data(), len)) return false;
        crc = update_crc32(crc, s.data(), len);
    }
    return true;
}

} // namespace

std::filesystem::path LedgerEngine::binary_path() const {
    auto p = data_path_.parent_path();
    return p.empty() ? std::filesystem::path("main.dat") : (p / "main.dat");
}

bool LedgerEngine::save_binary_snapshot(const std::filesystem::path& bin_path) const {
    try {
        if (bin_path.has_parent_path()) {
            std::filesystem::create_directories(bin_path.parent_path());
        }
        auto tmp_path = bin_path;
        tmp_path += ".tmp";

        {
            std::ofstream out(tmp_path, std::ios::binary | std::ios::trunc);
            if (!out.is_open()) return false;

            uint32_t crc = 0;
            const char magic[8] = {'J', 'M', 'N', 'Y', 'B', 'I', 'N', '2'};
            out.write(magic, 8);
            crc = update_crc32(crc, magic, 8);

            uint32_t acc_count = static_cast<uint32_t>(accounts_.size());
            uint32_t entry_count = static_cast<uint32_t>(entries_.size());
            write_pod(out, acc_count, crc);
            write_pod(out, entry_count, crc);
            write_pod(out, next_id_, crc);

            for (const auto& a : accounts_) {
                write_bin_str(out, a.account_number, crc);
                write_bin_str(out, a.agency, crc);
                write_bin_str(out, a.name, crc);
                write_bin_str(out, a.document, crc);
                write_bin_str(out, a.residence, crc);
                write_bin_str(out, a.account_class, crc);
                write_pod(out, a.opening_balance_cents, crc);
                write_bin_str(out, a.created_date, crc);
                uint8_t act = a.active ? 1 : 0;
                write_pod(out, act, crc);
            }

            for (const auto& e : entries_) {
                write_pod(out, e.id, crc);
                write_bin_str(out, e.date, crc);
                write_bin_str(out, e.time, crc);
                write_bin_str(out, e.account_number, crc);
                write_bin_str(out, e.counterpart_account, crc);
                write_bin_str(out, e.transaction_code, crc);
                write_bin_str(out, e.group_code, crc);
                write_bin_str(out, e.description, crc);
                write_pod(out, e.debit_cents, crc);
                write_pod(out, e.credit_cents, crc);
                write_pod(out, e.linked_entry_id, crc);
                uint8_t t = static_cast<uint8_t>(e.type);
                uint8_t st = static_cast<uint8_t>(e.status);
                write_pod(out, t, crc);
                write_pod(out, st, crc);
            }

            // Write final CRC32 footer
            out.write(reinterpret_cast<const char*>(&crc), sizeof(crc));
            out.flush();
            last_crc32_ = crc;
        }

        // Atomic replace on filesystem
        std::error_code ec;
        std::filesystem::rename(tmp_path, bin_path, ec);
        if (ec) {
            std::filesystem::copy_file(tmp_path, bin_path, std::filesystem::copy_options::overwrite_existing, ec);
            std::filesystem::remove(tmp_path, ec);
        }
        return true;
    } catch (...) {
        return false;
    }
}

bool LedgerEngine::load() {
    // 1. Try loading from the atomic binary file `main.dat` first if it exists and has a valid CRC32
    auto bin_p = binary_path();
    if (std::filesystem::exists(bin_p)) {
        std::ifstream bin_in(bin_p, std::ios::binary);
        if (bin_in.is_open()) {
            char magic[8]{};
            if (bin_in.read(magic, 8) && std::memcmp(magic, "JMNYBIN2", 8) == 0) {
                uint32_t crc = update_crc32(0, magic, 8);
                uint32_t acc_count = 0, entry_count = 0;
                int64_t nid = 1042;
                bool ok = read_pod(bin_in, acc_count, crc) &&
                          read_pod(bin_in, entry_count, crc) &&
                          read_pod(bin_in, nid, crc);

                std::vector<ClientAccount> loaded_accs;
                std::vector<LedgerEntry> loaded_entries;
                for (uint32_t i = 0; ok && i < acc_count; ++i) {
                    ClientAccount a;
                    uint8_t act = 1;
                    ok = read_bin_str(bin_in, a.account_number, crc) &&
                         read_bin_str(bin_in, a.agency, crc) &&
                         read_bin_str(bin_in, a.name, crc) &&
                         read_bin_str(bin_in, a.document, crc) &&
                         read_bin_str(bin_in, a.residence, crc) &&
                         read_bin_str(bin_in, a.account_class, crc) &&
                         read_pod(bin_in, a.opening_balance_cents, crc) &&
                         read_bin_str(bin_in, a.created_date, crc) &&
                         read_pod(bin_in, act, crc);
                    a.active = (act != 0);
                    loaded_accs.push_back(std::move(a));
                }
                for (uint32_t i = 0; ok && i < entry_count; ++i) {
                    LedgerEntry e;
                    uint8_t t = 1, st = 0;
                    ok = read_pod(bin_in, e.id, crc) &&
                         read_bin_str(bin_in, e.date, crc) &&
                         read_bin_str(bin_in, e.time, crc) &&
                         read_bin_str(bin_in, e.account_number, crc) &&
                         read_bin_str(bin_in, e.counterpart_account, crc) &&
                         read_bin_str(bin_in, e.transaction_code, crc) &&
                         read_bin_str(bin_in, e.group_code, crc) &&
                         read_bin_str(bin_in, e.description, crc) &&
                         read_pod(bin_in, e.debit_cents, crc) &&
                         read_pod(bin_in, e.credit_cents, crc) &&
                         read_pod(bin_in, e.linked_entry_id, crc) &&
                         read_pod(bin_in, t, crc) &&
                         read_pod(bin_in, st, crc);
                    e.type = static_cast<EntryType>(t);
                    e.status = static_cast<EntryStatus>(st);
                    loaded_entries.push_back(std::move(e));
                }
                uint32_t stored_crc = 0;
                if (ok && bin_in.read(reinterpret_cast<char*>(&stored_crc), sizeof(stored_crc)) && stored_crc == crc && !loaded_accs.empty()) {
                    accounts_ = std::move(loaded_accs);
                    entries_ = std::move(loaded_entries);
                    next_id_ = nid;
                    last_crc32_ = crc;
                    rebuild_indexes();
                    ++revision_;
                    return true;
                }
            }
        }
    }

    // 2. Fallback to human-readable journal file (`jmoney_ledger.dat`)
    if (!std::filesystem::exists(data_path_)) {
        seed_demo_data();
        return save();
    }

    std::ifstream in(data_path_);
    if (!in.is_open()) {
        return false;
    }

    accounts_.clear();
    entries_.clear();
    int64_t max_id = 1041;

    std::string line;
    while (std::getline(in, line)) {
        line = trim(line);
        if (line.empty() || line[0] == '#') continue;

        auto parts = split_pipe_view(line);
        if (parts.empty()) continue;

        if (parts[0] == "ACC" && parts.size() >= 8) {
            ClientAccount acc;
            acc.account_number = std::string(parts[1]);
            acc.agency = std::string(parts[2]);
            acc.name = std::string(parts[3]);
            acc.document = std::string(parts[4]);
            acc.residence = std::string(parts[5]);
            parse_int_sv(parts[6], acc.opening_balance_cents);
            acc.created_date = std::string(parts[7]);
            acc.active = (parts.size() >= 9) ? (parts[8] == "1") : true;
            acc.account_class = (parts.size() >= 10 && !parts[9].empty()) ? std::string(parts[9]) : "ANALYTICAL";
            accounts_.push_back(std::move(acc));
        } else if (parts[0] == "TXN" && parts.size() >= 13) {
            LedgerEntry e;
            int type_int = 1;
            parse_int_sv(parts[1], e.id);
            e.date = std::string(parts[2]);
            e.time = std::string(parts[3]);
            e.account_number = std::string(parts[4]);
            e.counterpart_account = std::string(parts[5]);
            e.transaction_code = std::string(parts[6]);
            e.group_code = std::string(parts[7]);
            e.description = std::string(parts[8]);
            parse_int_sv(parts[9], e.debit_cents);
            parse_int_sv(parts[10], e.credit_cents);
            parse_int_sv(parts[11], e.linked_entry_id);
            parse_int_sv(parts[12], type_int);
            e.type = static_cast<EntryType>(type_int);
            e.status = (parts.size() >= 14 && parts[13] == "1") ? EntryStatus::Posted : EntryStatus::Unposted;
            if (e.id > max_id) max_id = e.id;
            entries_.push_back(std::move(e));
        }
    }

    rebuild_indexes();

    // Ensure our Synthetic Treasury/Clearing Account exists for Double-Entry Batch Balancing
    if (!find_account("0001-X")) {
        accounts_.push_back(ClientAccount{
            "0001-X", "0001", "CENTRAL VAULT / SYNTHETIC CLEARING ACCOUNT",
            "00.000.000/0001-91", "SYNTHETIC ACCOUNT (TREASURY)", "SYNTHETIC", 0, "2026-01-01", true
        });
        rebuild_indexes();
    }

    next_id_ = max_id + 1;
    if (accounts_.size() <= 1) {
        seed_demo_data();
    }
    rebuild_indexes();
    ++revision_;
    save();
    return true;
}

bool LedgerEngine::save() const {
    try {
        if (data_path_.has_parent_path()) {
            std::filesystem::create_directories(data_path_.parent_path());
        }
        auto tmp_txt = data_path_;
        tmp_txt += ".tmp";

        {
            std::ofstream out(tmp_txt, std::ios::trunc);
            if (!out.is_open()) return false;

            out << "# JMONEY ULTRA-LEDGER / SISBACEN DATA FILE v2.10.04\n";
            out << "# FORMAT: ACC|account|agency|name|document|residence|opening_cents|created_date|active|class\n";
            for (const auto& a : accounts_) {
                out << "ACC|"
                    << sanitize_pipe(a.account_number) << "|"
                    << sanitize_pipe(a.agency) << "|"
                    << sanitize_pipe(a.name) << "|"
                    << sanitize_pipe(a.document) << "|"
                    << sanitize_pipe(a.residence) << "|"
                    << a.opening_balance_cents << "|"
                    << sanitize_pipe(a.created_date) << "|"
                    << (a.active ? "1" : "0") << "|"
                    << sanitize_pipe(a.account_class) << "\n";
            }

            out << "# FORMAT: TXN|id|date|time|account|counterpart|tx_code|group|description|debit_cents|credit_cents|linked_id|type|status\n";
            for (const auto& e : entries_) {
                out << "TXN|"
                    << e.id << "|"
                    << sanitize_pipe(e.date) << "|"
                    << sanitize_pipe(e.time) << "|"
                    << sanitize_pipe(e.account_number) << "|"
                    << sanitize_pipe(e.counterpart_account) << "|"
                    << sanitize_pipe(e.transaction_code) << "|"
                    << sanitize_pipe(e.group_code) << "|"
                    << sanitize_pipe(e.description) << "|"
                    << e.debit_cents << "|"
                    << e.credit_cents << "|"
                    << e.linked_entry_id << "|"
                    << static_cast<int>(e.type) << "|"
                    << (e.status == EntryStatus::Posted ? "1" : "0") << "\n";
            }
            out.flush();
        }

        std::error_code ec;
        std::filesystem::rename(tmp_txt, data_path_, ec);
        if (ec) {
            std::filesystem::copy_file(tmp_txt, data_path_, std::filesystem::copy_options::overwrite_existing, ec);
            std::filesystem::remove(tmp_txt, ec);
        }

        // Also persist atomic binary snapshot `main.dat` with CRC32
        save_binary_snapshot(binary_path());
        return true;
    } catch (...) {
        return false;
    }
}

bool LedgerEngine::export_csv(const StatementFilter& filter, const std::filesystem::path& csv_path, std::string& out_error) const {
    try {
        if (csv_path.has_parent_path()) {
            std::filesystem::create_directories(csv_path.parent_path());
        }
        std::ofstream out(csv_path, std::ios::trunc);
        if (!out.is_open()) {
            out_error = "UNABLE TO CREATE CSV FILE: " + csv_path.string();
            return false;
        }

        auto [rows, sum] = query_statement(filter);
        out << "ID,DATE,TIME,ACCOUNT,COUNTERPART,TRANSACTION,COST_GROUP,DESCRIPTION,DEBIT,CREDIT,RUNNING_BALANCE,STATUS\n";
        for (const auto& r : rows) {
            const auto& e = r.entry;
            out << e.id << ","
                << e.date << ","
                << e.time << ","
                << "\"" << e.account_number << "\","
                << "\"" << e.counterpart_account << "\","
                << "\"" << e.transaction_code << "\","
                << "\"" << e.group_code << "\","
                << "\"" << e.description << "\","
                << (static_cast<double>(e.debit_cents) / 100.0) << ","
                << (static_cast<double>(e.credit_cents) / 100.0) << ","
                << (static_cast<double>(r.running_balance_cents) / 100.0) << ","
                << (e.status == EntryStatus::Posted ? "POSTED" : "UNPOSTED") << "\n";
        }
        return true;
    } catch (const std::exception& ex) {
        out_error = ex.what();
        return false;
    }
}

bool LedgerEngine::export_trial_balance_csv(const std::filesystem::path& csv_path, std::string& out_error, bool posted_only) const {
    try {
        if (csv_path.has_parent_path()) {
            std::filesystem::create_directories(csv_path.parent_path());
        }
        std::ofstream out(csv_path, std::ios::trunc);
        if (!out.is_open()) {
            out_error = "UNABLE TO CREATE TRIAL BALANCE CSV FILE: " + csv_path.string();
            return false;
        }

        auto report = compute_trial_balance(posted_only);
        out << "ACCOUNT,NAME,CLASS,OPENING_BALANCE,TOTAL_DEBITS,TOTAL_CREDITS,CLOSING_BALANCE\n";
        for (const auto& r : report.rows) {
            out << "\"" << r.account_number << "\","
                << "\"" << r.name << "\","
                << "\"" << r.account_class << "\","
                << (static_cast<double>(r.opening_balance_cents) / 100.0) << ","
                << (static_cast<double>(r.total_debits_cents) / 100.0) << ","
                << (static_cast<double>(r.total_credits_cents) / 100.0) << ","
                << (static_cast<double>(r.closing_balance_cents) / 100.0) << "\n";
        }
        out << "\"TOTAL\",\"CONSOLIDATED\",\"ALL\","
            << (static_cast<double>(report.sum_opening_cents) / 100.0) << ","
            << (static_cast<double>(report.sum_debits_cents) / 100.0) << ","
            << (static_cast<double>(report.sum_credits_cents) / 100.0) << ","
            << (static_cast<double>(report.sum_closing_cents) / 100.0) << "\n";
        return true;
    } catch (const std::exception& ex) {
        out_error = ex.what();
        return false;
    }
}

} // namespace jmoney::domain
