#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace jmoney::domain::format {

void set_br_number_format(bool use_br) noexcept;
bool is_br_number_format() noexcept;
void set_display_usd_mode(bool use_usd, double ptax_rate = 5.00) noexcept;
bool is_display_usd_mode() noexcept;
double ptax_rate() noexcept;

std::string format_currency(int64_t cents, bool include_symbol = false);
std::string format_signed_currency(int64_t cents, bool include_symbol = true);
std::optional<int64_t> parse_amount_input(std::string_view raw);

std::optional<std::string> normalize_date(std::string_view raw); // Accepts YYYY-MM-DD, DD/MM/YYYY, or DDMMYYYY
std::string format_date_br(std::string_view iso_date);           // YYYY-MM-DD -> DD/MM/YYYY
std::string format_date_retro(std::string_view iso_date);        // YYYY-MM-DD -> DD/MM/YY
std::string current_iso_date();
std::string current_time_str();

} // namespace jmoney::domain::format
