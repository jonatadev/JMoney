#include "tui/app.hpp"
#include "tui/view_helpers.hpp"

#include <iomanip>
#include <sstream>

namespace jmoney::tui {

using internal::pad_or_trunc;

void JMoneyApp::render_sisbacen_form(ScreenBuffer& buf, const ThemePalette& pal) {
    int w = buf.width();
    int h = buf.height();

    Style border_st{pal.fg_dim, pal.bg_primary, false};
    Style cyan_st{pal.fg_primary, pal.bg_primary, false};
    Style white_st{pal.fg_bright, pal.bg_primary, true};
    Style accent_st{pal.fg_accent, pal.bg_primary, true};
    Style sel_st{pal.fg_highlight, pal.bg_highlight, true};

    buf.draw_double_box(0, 0, w, h - 1, border_st, cyan_st, true);

    // Top 2 lines modeled directly after Image 4 (SISBACEN PESP580 / PCAM240)
    std::string dt_hdr = domain::LedgerEngine::format_date_br(domain::LedgerEngine::current_iso_date()) + " " +
                         domain::LedgerEngine::current_time_str().substr(0, 5);
    buf.put_text(2, 1, "STAGING DEINF/JMONEY        FINANCIAL INFORMATION TRANSMISSION", cyan_st);
    buf.put_text_right(w - 3, 1, dt_hdr, cyan_st);

    std::string tx_title;
    std::string sub_header;
    std::string group_service;
    switch (form_mode_) {
        case FormSubMode::DepositCredit:
            tx_title = "TRANSACTION DEP100/PCAM240  ACCOUNT CREDIT / REMITTANCE - INST.        MCAM262";
            sub_header = "NEW DEPOSIT / INFLOW";
            group_service = "01.01 Checking Account Deposit / International Remittance (Type 2) - CREDIT";
            break;
        case FormSubMode::WithdrawalDebit:
            tx_title = "TRANSACTION DEB200/PCAM240  WITHDRAWAL & DEBIT / RDE-ROF             CAM262A2";
            sub_header = "NEW WITHDRAWAL / DEBIT";
            group_service = "02.01 Checking Account Withdrawal / Debit or Investment Conv. (Type 1) - DEBIT";
            break;
        case FormSubMode::TransferTir:
            tx_title = "TRANSACTION TRF300/PCAM260  INTER-ACCOUNT TRANSFER (DOUBLE-ENTRY)         TIR";
            sub_header = "INTERNAL TRANSFER / TIR";
            group_service = "03.46 International Transfer in BRL (TIR) / Between JMoney Clients";
            break;
        case FormSubMode::NewClientAccount:
            tx_title = "TRANSACTION PESP580   CLIENT REGISTRY & BANKING FEES - UPDATE/QUERY  MESP481D";
            sub_header = "CREATE / UPDATE";
            group_service = "11.01 Client Registration for Relationship Onboarding - REGISTRY";
            break;
    }

    buf.put_text(2, 2, tx_title, cyan_st, w - 4);

    // Dashed separator line: -------------------CREATE / UPDATE-----------------------------------
    std::string dash_line(static_cast<size_t>(w - 4), '-');
    size_t mid = (dash_line.size() > sub_header.size() + 10) ? 18 : 2;
    dash_line.replace(mid, sub_header.size(), sub_header);
    buf.put_text(2, 3, dash_line, cyan_st);

    buf.put_text(3, 4, "Institution ID:  00.000.000 JMONEY BANK S.A. (GENERAL LEDGER SYSTEM)", cyan_st);
    buf.put_text(3, 5, "Group/Service:   BANKING TRANSACTIONS & CLIENT REGISTRY", cyan_st);
    buf.put_text(5, 6, group_service, white_st, w - 8);
    const auto& bc_form = engine_.bacen_indicators();
    std::ostringstream fx_ref;
    fx_ref << "Unit: Per entry | BACEN PTAX (SGS): USD R$ " << std::fixed << std::setprecision(4) << bc_form.usd_ptax
           << " (" << bc_form.usd_date << ") | EUR R$ " << bc_form.eur_ptax << " | SELIC "
           << std::setprecision(2) << bc_form.selic_meta_aa << "% p.a.";
    buf.put_text(5, 7, fx_ref.str(), cyan_st, w - 8);

    // Service selector tabs
    const char* tab_names[] = {
        "[1] DEPOSIT/CREDIT",
        "[2] WITHDRAW/DEBIT (PCAM240)",
        "[3] TRANSFER (TIR)",
        "[4] CLIENT REGISTRY (PESP580)"
    };
    int tx = 5;
    for (int i = 0; i < 4; ++i) {
        bool is_active_tab = (static_cast<int>(form_mode_) == i);
        std::string t_str = std::string(" ") + tab_names[i] + " ";
        buf.put_text(tx, 9, t_str, is_active_tab ? sel_st : accent_st);
        tx += static_cast<int>(t_str.size()) + 2;
    }

    // Form Fields rendering (Sisbacen underscores + markers (*), (**), (***))
    struct FieldSpec {
        const char* label;
        const char* suffix;
        int width;
    };

    std::vector<FieldSpec> specs;
    if (form_mode_ == FormSubMode::DepositCredit) {
        specs = {
            {"Client Checking Account ....:", "(*)   [F5=LIST ACCOUNTS]", 14},
            {"Entry Date .................:", "      (DD/MM/YYYY)", 12},
            {"Deposit Amount (Currency) ..:", "(**)  (R$ E.g.: 1250.00)", 16},
            {"Transaction Code ...........:", "      (DEP100 / PCAM240)", 12},
            {"BACEN Group Code ...........:", "(*)   (01=Cash, 46=Foreign TIR)", 6},
            {"Description / Memo .........:", "      (General Ledger)", 38}
        };
    } else if (form_mode_ == FormSubMode::WithdrawalDebit) {
        specs = {
            {"Client Checking Account ....:", "(*)   [F5=LIST ACCOUNTS]", 14},
            {"Entry Date .................:", "      (DD/MM/YYYY)", 12},
            {"Debit / Withdrawal Amount ..:", "(**)  (R$ E.g.: 450.25)", 16},
            {"Transaction Code ...........:", "      (DEB200 / PCAM240 / PESP580)", 12},
            {"BACEN Group Code ...........:", "(*)   (01=Normal, 46=Req. Type 2 #ID)", 6},
            {"Memo (Use #ID for Grp 46) ..:", "(***) (E.g.: RDE/ROF CONV #1049)", 38}
        };
    } else if (form_mode_ == FormSubMode::TransferTir) {
        specs = {
            {"Source Account (Debit) .....:", "(*)   [F5=LIST ACCOUNTS]", 14},
            {"Dest. Account (Credit) .....:", "(*)   (Counterpart Account)", 14},
            {"Transfer Date ..............:", "      (DD/MM/YYYY)", 12},
            {"Transfer Amount ............:", "(**)  (R$ Double-Entry)", 16},
            {"Transaction Code ...........:", "      (TRF300 / PCAM260)", 12},
            {"Description / Purpose ......:", "      (Statement Memo)", 38}
        };
    } else {
        specs = {
            {"Checking Account Number ....:", "(*)   (E.g.: 5020-7)", 14},
            {"Branch / Agency ............:", "      (E.g.: 0001)", 10},
            {"Holder / Legal Entity Name .:", "      (Account Holder)", 36},
            {"Tax ID / CPF / CNPJ / ROF ..:", "      (Official Document)", 22},
            {"Domicile (1=BR, 2=FOREIGN) .:", "(*)   (1-Resident 2-Non-Resident)", 6},
            {"Opening Balance (R$) .......:", "(**)  (E.g.: 1000.00)", 16}
        };
    }

    int fy = 11;
    for (int i = 0; i < static_cast<int>(specs.size()); ++i) {
        bool active = (form_field_idx_ == i);
        buf.put_text(7, fy + i, specs[static_cast<size_t>(i)].label, cyan_st);

        std::string val = form_values_[static_cast<size_t>(i)];
        if (active) val.push_back('_');
        int fw = specs[static_cast<size_t>(i)].width;
        if (static_cast<int>(val.size()) < fw) {
            val.append(static_cast<size_t>(fw - static_cast<int>(val.size())), '_');
        }

        buf.put_text(38, fy + i, val, active ? sel_st : white_st);
        buf.put_text(38 + fw + 2, fy + i, specs[static_cast<size_t>(i)].suffix, cyan_st);
    }

    // Footnotes modeled directly after Image 4 & BCB URL (PCAM240/260 rules)
    int fn_y = h - 9;
    buf.put_text(3, fn_y,     "(*)   Values for Group Code / Domicile:", cyan_st);
    buf.put_text(3, fn_y + 1, "      01-Cash/Checking Movement  46-Non-Resident TIR (PCAM240)  11-PESP580 Banking Fee", cyan_st);
    buf.put_text(3, fn_y + 2, "(**)  Monetary amount in BRL (R$) with two decimals. E.g.: 1250.50 or 1250,50", cyan_st);
    buf.put_text(3, fn_y + 3, "(***) BACEN PCAM240 (Group 46): Debit entry (Type 1 - Inflow) requires #ID of the linked Credit (Type 2).", accent_st);

    std::string page_dash(static_cast<size_t>(w - 14), '-');
    buf.put_text(2, h - 5, page_dash + " pg.   1", cyan_st);

    buf.put_text(2, h - 4, "ENTER/F2=SUBMIT ENTRY             F6=PREV.SERV.     F7=NEXT SERV.      F3/ESC=BACK", white_st);
    buf.put_text(2, h - 2, "=> " + status_banner_, status_is_error_ ? Style{pal.fg_debit, pal.bg_primary, true} : accent_st, w - 4);
    render_sisbacen_status_line(buf, pal, "PCAM240");
}

} // namespace jmoney::tui
