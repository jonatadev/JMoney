# JMoney — General Ledger Banking System (ULTRA-LEDGER & SISBACEN TUI)

<p align="center">
  <a href="https://jonatadev.github.io/JMoney/">
    <img src="https://img.shields.io/badge/Live_Demo-GitHub_Pages-00E676?style=for-the-badge&logo=githubpages&logoColor=black" alt="Live Demo" />
  </a>
  <a href="https://github.com/jonatadev/JMoney/actions/workflows/ci-tests.yml">
    <img src="https://img.shields.io/github/actions/workflow/status/jonatadev/JMoney/ci-tests.yml?branch=main&style=for-the-badge&label=C%2B%2B23%20Tests&logo=githubactions&logoColor=white" alt="C++23 Tests" />
  </a>
  <a href="https://github.com/jonatadev/JMoney/actions/workflows/deploy-pages.yml">
    <img src="https://img.shields.io/github/actions/workflow/status/jonatadev/JMoney/deploy-pages.yml?branch=main&style=for-the-badge&label=WASM%20Build&logo=githubactions&logoColor=white" alt="WASM Build" />
  </a>
  <a href="https://github.com/jonatadev/JMoney/actions/workflows/conventional-commits.yml">
    <img src="https://img.shields.io/github/actions/workflow/status/jonatadev/JMoney/conventional-commits.yml?branch=main&style=for-the-badge&label=Commits&logo=conventionalcommits&logoColor=white" alt="Conventional Commits" />
  </a>
</p>

<p align="center">
  <img src="https://img.shields.io/badge/C++-23-00599C?style=flat-square&logo=cplusplus&logoColor=white" alt="C++23" />
  <img src="https://img.shields.io/badge/WebAssembly-Emscripten-654FF0?style=flat-square&logo=webassembly&logoColor=white" alt="WebAssembly" />
  <img src="https://img.shields.io/badge/CMake-3.20+-064F8C?style=flat-square&logo=cmake&logoColor=white" alt="CMake 3.20+" />
  <img src="https://img.shields.io/badge/Dependencies-Zero-00E676?style=flat-square" alt="Zero Dependencies" />
  <img src="https://img.shields.io/badge/Platforms-Windows%20%7C%20Linux%20%7C%20Web-24292F?style=flat-square" alt="Platforms" />
  <a href="https://github.com/jonatadev/JMoney/releases">
    <img src="https://img.shields.io/github/v/release/jonatadev/JMoney?style=flat-square&color=00E676&label=Release" alt="Latest Release" />
  </a>
  <a href="LICENSE">
    <img src="https://img.shields.io/github/license/jonatadev/JMoney?style=flat-square&color=00E676" alt="MIT License" />
  </a>
  <img src="https://img.shields.io/github/last-commit/jonatadev/JMoney?style=flat-square&color=FF9900" alt="Last Commit" />
</p>

A **Keyboard-First**, **cross-platform** (Windows, Linux, and WebAssembly) banking system built in **modern C++23** with **Zero Third-Party Dependencies**. Designed for deposits, withdrawals, double-entry transfers, linked FX operations (`PCAM240/260` - BACEN Group 46), client registration (`PESP580`), and **date-range account statements**, featuring a retro TUI faithful to **CRT Phosphor Green (ULTRA-LEDGER 1988)**, **IBM 3270 / EXTRA! Sisbacen Navy Blue**, **Cyber-Amber Security CRT**, and **Bloomberg Professional** aesthetics.

<p align="center">
  <a href="https://jonatadev.github.io/JMoney/">
    <img src="assets/screenshot-boot.png" alt="JMoney Boot Screen — ULTRA-LEDGER &amp; SISBACEN TUI" width="880" />
  </a>
</p>

---

## Table of Contents

1. [Overview & Features](#1-overview--features)
2. [Requirements & Dependencies](#2-requirements--dependencies)
3. [Building & Running (Windows & Linux)](#3-building--running-windows--linux)
4. [Architecture & Project Structure](#4-architecture--project-structure)
5. [Data Persistence & Integrity (`main.dat`)](#5-data-persistence--integrity-maindat)
6. [Business Rules & BACEN Compliance](#6-business-rules--bacen-compliance)
7. [Visual Modules & CRT Themes](#7-visual-modules--crt-themes)
8. [Complete Keyboard Shortcuts & Command Reference](#8-complete-keyboard-shortcuts--command-reference)

---

## 1. Overview & Features

- **Double-Entry Accounting Engine (`Double-Entry Ledger`)**:
  - All monetary values are processed internally in **integer cents (`int64_t`)**, eliminating IEEE 754 floating-point rounding errors.
  - Strict separation between open-batch entries (`UNPOSTED`) and reconciled/posted entries (`POSTED` — immutable in the General Ledger).
  - Attempting to delete `POSTED` records triggers the **Cyber-Amber (`SECURITY CRITICAL`)** audit lockdown; correcting posted entries requires an official **Accounting Reversal (`EST999`)** counterpart entry.
- **Date-Range Statements & Advanced Filtering**:
  - Automatic recalculation of the **Opening Balance** based on all transactions prior to the filter start date.
  - Real-time calculation of total credits, total debits, line-by-line **Running Balance**, and period closing balance.
- **SISBACEN Transaction Compliance**:
  - **PCAM240 / PCAM260 (Group 46 - TIR / Non-Resident Foreign Accounts)**: Enforces mandatory linkage of debit entries (Type 1 - Inflow / RDE-ROF Conversion) to the corresponding credit entry `ID#` (Type 2 - Remittance) with exact amount validation (BACEN Communiqué 7.485).
  - **PESP580 (Group 11)**: Client & checking account registration (Domestic Residents or Non-Resident Foreigners) and banking fees.
- **3-Tab CRT Banking Telemetry**:
  - **Tab 1**: Divergent daily cashflow histogram (Credit vs Debit), volume ratio pie chart, and balance curve oscilloscope (`MAX`, `MIN`, and average line).
  - **Tab 2**: Liquidity indicators (Average Daily Balance - ADB, Coverage Ratio, Turnover Velocity, Average Ticket), live SELIC daily yield, and monthly Activity Heatmap (days 01–31).
  - **Tab 3**: BACEN Group breakdown (`01`, `46`, `11`), transfer double-entry integrity checksum, live BACEN SGS/PTAX rates, and client custody ranking (*Vault Share*).

---

## 2. Requirements & Dependencies

This project uses exclusively the **C++23 Standard Library (STL)** and native OS terminal APIs. **No external libraries such as `ncurses`, `pdcurses`, or `boost` are required.**

### Build Toolchain Dependencies

| Component | Minimum Version | Notes |
| :--- | :--- | :--- |
| **C++ Standard** | **C++23** | Uses `<filesystem>`, `<string_view>`, `<optional>`, `<chrono>`, etc. |
| **CMake** | **3.20+** | Cross-platform build system generator. |
| **Compiler (Linux)** | **GCC (`g++`) 13+** or **Clang 16+** | Full C++23 and `std::filesystem` support. |
| **Compiler (Windows)** | **MinGW-w64 (GCC 13+)** or **MSVC (Visual Studio 2022)** | Includes resource compiler (`windres` / `rc.exe`) for the `.ico` icon. |
| **Terminal** | Any UTF-8 / ANSI TrueColor (24-bit RGB) terminal | Windows Terminal, PowerShell, GNOME Terminal, Konsole, Alacritty, Kitty, xterm, etc. |

### Native Platform APIs Used

- **Windows (`_WIN32`)**: `<windows.h>`, `<winhttp.h>`, and `<conio.h>` (`SetConsoleMode` with `ENABLE_VIRTUAL_TERMINAL_PROCESSING`, `SetConsoleOutputCP(CP_UTF8)`, `_getch`).
- **Linux / POSIX**: `<termios.h>`, `<unistd.h>`, `<sys/ioctl.h>`, `<sys/select.h>`, and `<csignal>` (non-canonical *raw* mode via `tcgetattr`/`tcsetattr`, window size detection with `TIOCGWINSZ`, non-blocking reads via `select`, and ANSI CSI/SS3 escape sequence decoder).

---

## 3. Building & Running (Windows & Linux)

### Pre-built Binaries (GitHub Releases)

Download standalone static binaries (`jmoney-windows-x64.exe` / `jmoney-windows-x64.zip` and `jmoney-linux-x64` / `jmoney-linux-x64.tar.gz`) with `SHA256SUMS.txt` directly from [**GitHub Releases**](https://github.com/jonatadev/JMoney/releases).

### On Linux (Ubuntu / Debian)

1. **Install standard build tools** (if not already installed):
   ```bash
   sudo apt update
   sudo apt install -y build-essential cmake g++
   ```

2. **Configure and build with CMake**:
   ```bash
   cmake -B build -DCMAKE_BUILD_TYPE=Release
   cmake --build build
   ```

3. **Run the application**:
   ```bash
   ./build/jmoney
   ```

### On Windows (PowerShell, Windows Terminal, or CMD)

1. **Quick launch via helper script** (automatically builds if the binary does not exist):
   ```powershell
   .\run_jmoney.bat
   ```

2. **Or build manually with CMake (MinGW-w64 or MSVC)**:
   ```powershell
   cmake -B build -DCMAKE_BUILD_TYPE=Release
   cmake --build build
   .\build\jmoney.exe
   ```

### Unit Tests (`doctest` + CTest)

JMoney includes an offline C++23 unit test suite powered by the single-header [**doctest**](https://github.com/doctest/doctest) (`tests/third_party/doctest.h`) covering the accounting engine, BACEN `PCAM240` Group 46 compliance, double-entry batch posting, CRC32 persistence/fallback, CSV export, `ScreenBuffer` ANSI diffing, and headless TUI navigation:

```bash
# Configure & build with tests enabled (ON by default)
cmake -B build -DCMAKE_BUILD_TYPE=Release -DJMONEY_BUILD_TESTS=ON
cmake --build build

# Run all tests via CTest (unit tests + --self-test)
ctest --test-dir build --output-on-failure

# Or run the doctest binary directly with verbose output
./build/jmoney_tests --success
```

### Micro-Benchmarks (`ankerl::nanobench`)

JMoney includes an opt-in offline C++23 micro-benchmark suite powered by the single-header [**ankerl::nanobench**](https://github.com/martinus/nanobench) (`benchmarks/third_party/nanobench.h`) measuring currency formatting/parsing, 1k-entry statement queries, CRC32 binary snapshots, `ScreenBuffer` ANSI diffing, and full TUI frame rendering:

```bash
# Configure & build with benchmarks enabled (Release mode recommended)
cmake -B build -DCMAKE_BUILD_TYPE=Release -DJMONEY_BUILD_BENCHMARKS=ON
cmake --build build --target jmoney_benchmarks --parallel

# Run the micro-benchmark suite (outputs a Markdown table)
./build/jmoney_benchmarks
```

#### Reference Results (GCC 15.2.0 `-O2`, Windows x64)

| Operation | Latency (`ns/op`) | Throughput (`op/s`) |
| :--- | ---: | ---: |
| `LedgerEngine::format_currency (BRL)` | 316 ns | 3,161,135 op/s |
| `LedgerEngine::normalize_date (DD/MM/YYYY)` | 397 ns | 2,521,022 op/s |
| `LedgerEngine::parse_amount_input (BR)` | 717 ns | 1,393,887 op/s |
| `ScreenBuffer::render_ansi_diff (0 dirty cells)` | 39.4 µs | 25,398 FPS |
| `ScreenBuffer::render_ansi_diff (1 dirty cell)` | 40.4 µs | 24,775 FPS |
| `JMoneyApp::render_to_buffer (TelemetryCrt)` | 143.1 µs | 6,988 FPS |
| `LedgerEngine::query_statement (1k entries)` | 423.1 µs | 2,363 op/s |

### Non-Interactive Self-Test Mode (`--self-test`)

To validate the accounting engine, file persistence, CSV export, BACEN REST API connectivity, and rendering of all 4 TUI views in CI/CD pipelines or headless terminals:

```bash
# Linux
./build/jmoney --self-test

# Windows
.\build\jmoney.exe --self-test
```

---

## 4. Architecture & Project Structure

### Component Architecture (C4 Model — Level 3)

```mermaid
flowchart TD
    USER(["User [Person]"])

    subgraph TARGETS["Delivery Targets"]
        NATIVE["Native Terminal [Win32 / POSIX] - src/main.cpp"]
        WASM["Web Browser [xterm.js + Emscripten WASM] - web/app.js + src/web_main.cpp"]
    end

    subgraph CORE["Shared C++23 Core [Zero Third-Party Dependencies]"]
        APP["JMoneyApp [Component] - 4 Views, 6 Modals, Input"]
        BUF["ScreenBuffer [Component] - ANSI Diff + 4 CRT Themes"]
        LEDGER["LedgerEngine [Component] - Double-Entry, PCAM240, CRC32"]
    end

    STORAGE[("Persistence [External] - main.dat / localStorage")]
    BACEN[("BACEN REST API [External] - api.bcb.gov.br SGS/PTAX")]

    USER --> NATIVE
    USER --> WASM

    NATIVE <--> APP
    WASM <--> APP

    APP --> BUF
    APP <--> LEDGER
    LEDGER <--> STORAGE
    LEDGER <--> BACEN
    WASM -. "Async fetch()" .-> BACEN

    classDef person fill:#08427b,stroke:#052e56,color:#ffffff
    classDef target fill:#438dd5,stroke:#2e6295,color:#ffffff
    classDef component fill:#85bbf0,stroke:#5d8fc2,color:#000000
    classDef external fill:#999999,stroke:#6b6b6b,color:#ffffff

    class USER person
    class NATIVE,WASM target
    class APP,BUF,LEDGER component
    class STORAGE,BACEN external
```

### Project Structure

```text
JMoney/
├── CMakeLists.txt             # Cross-platform build configuration (C++23, Windows/Linux/WASM)
├── README.md                  # Full project documentation
├── CONTRIBUTING.md            # Conventional Commits v1.0.0 contribution guide
├── run_jmoney.bat             # Quick build/launch helper script for Windows
├── assets/
│   ├── jmoney.ico             # Official application icon (Windows)
│   ├── jmoney.rc              # Win32 resource script (compiled on Windows only)
│   └── screenshot-boot.png    # Boot Screen CRT preview image for README
├── data/
│   ├── jmoney_ledger.dat      # Human-readable accounting journal (pipe-delimited)
│   └── main.dat               # Atomic binary snapshot with CRC32 integrity verification
├── web/
│   ├── index.html             # WebAssembly CRT shell (xterm.js)
│   ├── style.css              # CRT monitor styling and shortcut dock
│   └── app.js                 # WASM bridge, localStorage persistence, and live BACEN sync
├── tests/
│   ├── third_party/doctest.h  # Vendored doctest v2.4.11 single-header (test-only, MIT)
│   ├── test_main.cpp          # doctest test runner entrypoint
│   ├── test_ledger_domain.cpp # Accounting, double-entry, PCAM240, CRC32 & CSV unit tests
│   └── test_tui_buffer.cpp    # ScreenBuffer ANSI diff & headless JMoneyApp unit tests
├── benchmarks/
│   ├── third_party/nanobench.h # Vendored ankerl::nanobench v4.3.11 single-header (MIT)
│   └── bench_jmoney.cpp        # Core domain & TUI frame micro-benchmarks
└── src/
    ├── main.cpp               # Native entrypoint and --self-test verification routine
    ├── web_main.cpp           # Emscripten / WebAssembly exported C bridge
    ├── domain/
    │   ├── ledger.hpp         # Domain models (ClientAccount, LedgerEntry, LedgerEngine)
    │   ├── ledger_internal.hpp# Internal string/parsing helpers (std::from_chars, views)
    │   ├── ledger.cpp         # Core accounting rules, double-entry, PCAM240 & queries
    │   ├── persistence.cpp    # Atomic binary CRC32 snapshots (main.dat), journal & CSV
    │   └── bacen_client.cpp   # Parallel HTTPS client (WinHTTP / curl) for BACEN SGS/PTAX
    └── tui/
        ├── terminal.hpp       # Screen abstraction (ScreenBuffer, POD Cell, Style, KeyEvent)
        ├── terminal.cpp       # Cross-platform driver (Win32 Console / POSIX termios + SIGWINCH)
        ├── app.hpp            # TUI application state, modals, and view controllers
        ├── view_helpers.hpp   # Shared TUI string padding/formatting helpers
        ├── app.cpp            # Main loop, keyboard dispatch, command bar & async BACEN sync
        └── views/
            ├── splash_view.cpp        # Boot Screen CRT & Vault Diagnostics renderer
            ├── ledger_view.cpp        # General Ledger & Statement table renderer
            ├── sisbacen_form_view.cpp # IBM 3270 / SISBACEN PCAM240 & PESP580 form renderer
            ├── telemetry_view.cpp     # 3-tab CRT Oscilloscope, Liquidity & BACEN Audit charts
            └── modals.cpp             # Interactive modal overlays (Help, Filter, Quick-Entry, Alert)
```

### System Layers

1. **Domain Layer (`jmoney::domain`)**:
   - Completely independent of UI or OS.
   - Manages analytical and synthetic accounts (`0001-X`), entries, batch auditing, strict reconciliation (`Debits == Credits`), reversals, and filtered queries.
   - Handles all file paths via `std::filesystem::path` for seamless Windows (`\`) and Linux (`/`) compatibility.
2. **Terminal & Rendering Layer (`jmoney::tui::Terminal` & `ScreenBuffer`)**:
   - Maintains a 2D cell buffer (`Cell`) supporting UTF-8 box-drawing glyphs (`╔═╗`, `┌─┐`, `█▓▒░`) and 24-bit TrueColor RGB.
   - Emits differential ANSI escape frames (`\x1b[38;2;R;G;Bm`, `\x1b[H`), preventing flickering and avoiding OS shell calls like `system("cls")` or `system("clear")`.
   - Uses the *Alternate Screen Buffer* (`\x1b[?1049h` / `\x1b[?1049l`) and automatically restores terminal state in the destructor or on `SIGINT`/`SIGTERM`.
3. **Application Layer (`jmoney::tui::JMoneyApp`)**:
   - Orchestrates the 4 primary views, 6 interactive modals, the direct command bar (`=>`), and live theme switching.

---

## 5. Data Persistence & Integrity (`main.dat`)

`LedgerEngine` implements a dual, atomic persistence strategy in the `data/` directory:

1. **Atomic Binary Snapshot (`data/main.dat`)**:
   - 8-byte magic header: `JMNYBIN2`.
   - Compact binary serialization of all accounts and ledger entries.
   - **IEEE 802.3 CRC32 Integrity Check**: On save, a CRC32 checksum is computed across the entire payload and appended as a footer. On `load()`, the snapshot is accepted only if the computed CRC32 matches the stored checksum.
2. **Human-Readable Text Journal (`data/jmoney_ledger.dat`)**:
   - Pipe-delimited (`|`) format with `ACC|...` (Accounts) and `TXN|...` (Transactions) records for external auditing and human readability.
3. **Atomic Writes (*Write-Ahead Temp + Rename*)**:
   - Writes go to temporary `.tmp` files first, are flushed to disk, and atomically replace target files via `std::filesystem::rename`, preventing data corruption during power loss or abrupt termination.
4. **Auto-Seeding**:
   - If no data files exist on first launch, the engine automatically creates `data/` and seeds a realistic demo dataset (analytical accounts, the `0001-X` synthetic clearing account, and sample entries).

---

## 6. Business Rules & BACEN Compliance

| Code / Rule | Operational Description |
| :--- | :--- |
| **`DEP100`** | Checking Account Deposit / Inflow (Group `01` - Cash). |
| **`DEB200` / `SAQ210`** | Authorized Checking Account Withdrawal / Debit (Group `01`). |
| **`TRF300`** | Internal transfer between accounts (Double-Entry: creates linked Debit + Credit pair). |
| **`PCAM240` / `PCAM260`** | Non-resident foreign account movement (Group `46` - TIR). A Group `46` debit requires specifying the `#ID` of the matching credit entry in the description with an identical monetary amount. |
| **`PESP580`** | Client registration/update for relationship onboarding or banking fee (Group `11`). |
| **`CMP700`** | Automatic balancing counterpart on the Synthetic Clearing Account (`0001-X`) to balance batches on `POST`. |
| **`EST999`** | Official accounting reversal of an already `POSTED` entry, creating an inverse entry linked to the original ID. |

---

## 7. Visual Modules & CRT Themes

### 4 Primary Views (Cycle via `F10`)
1. **SISBACEN / JMoney Boot Screen (`SplashSisbacen`)**: 3D ANSI logo, central vault boot diagnostics, live BACEN SGS indicators, and quick-start menu (`1`–`5`).
2. **General Ledger & Statement (`MainLedger`)**: *ULTRA-LEDGER Professional v2.1* style table with retro scrollbar, active date filter, and `[ SUMMARY ]` panel showing Opening Balance, Total Debits, Total Credits, Net Diff, and Closing Balance.
3. **SISBACEN Transaction Form (`SisbacenForm`)**: IBM 3270 / EXTRA! inspired terminal interface with 4 service tabs (`Deposit/Credit`, `Withdraw/Debit PCAM240`, `Transfer TIR`, and `Client Registry PESP580`).
4. **CRT Analytics Monitor (`TelemetryCrt`)**: 3-tab analytical dashboard with Unicode block charts, balance oscilloscope, liquidity KPIs, monthly *heatmap*, and BACEN audit.

### 4 Visual Themes (Cycle Live via `F8`)
- **`CRT PHOSPHOR GREEN (ULTRA-LEDGER 1988)`**: Classic P1 green phosphor on deep black-green CRT background.
- **`SISBACEN 3270 NAVY (BACEN DEINF/PCAM240)`**: Authentic 3270 navy blue with cyan labels, crisp white values, and yellow alerts.
- **`CYBER-PUNK AMBER CRT (GLOBAL_NET v2.04)`**: High-intensity P3 amber/gold phosphor.
- **`BLOOMBERG PROFESSIONAL (BBG WALL ST)`**: Pitch black background with Bloomberg amber, electric cyan, and Wall Street green/crimson accents.

---

## 8. Complete Keyboard Shortcuts & Command Reference

| Key / Shortcut | Action |
| :--- | :--- |
| `1`–`5` (on Boot Screen) | Direct Boot Screen shortcuts: `1` General Ledger, `2` New Transaction (`PCAM240`), `3` Statement by Date, `4` CRT Analytics Monitor, `5` Client Registration (`PESP580`) |
| `↑` / `↓`, `J` / `K`, or **Mouse Wheel** | Navigate boot menu, ledger/statement rows (including SGR mouse wheel scroll), or form fields |
| `←` / `→` + `M` (in General Ledger) | Navigate and execute Top Menu Bar items (`FILE`, `EDIT`, `VIEW`, `REPORTS`, `TOOLS`, `UTILITIES`, `HELP`) |
| `PageUp` / `PageDown` / `Home` / `End` | Fast scrolling through the General Ledger (`g` / `G` also supported) |
| `Enter` | In General Ledger: inspect entry audit details and trigger **Accounting Reversal** (`R`). In forms: submit transaction |
| `F1` | Open the Keyboard-First Operation Manual |
| `F2` | Explicitly save/sync to disk (`data/jmoney_ledger.dat` and `data/main.dat`) or submit active form |
| `F3` (or `D`, `W`, `T`, `N`) | Open **SISBACEN (`PCAM240 / PESP580`)** form for Deposit (`D`), Withdrawal/Debit (`W`), Transfer (`T`), or New Client (`N`) |
| `I` or `Ctrl+N` (or `:QUICK`) | Open the **Quick-Entry Floating Modal** (supports CLI commands like `DEB 1042 1200.00 "RENT"` or compact form with auto-balancing on synthetic account `0001-X`) |
| `X` or `Ctrl+E` (or `:CSV`) | Immediately export the active filtered statement to **`data/statement_export.csv`** |
| `F4` or `Del` | Delete an open-batch (`UNPOSTED`) entry. Attempting to delete a `POSTED` entry triggers the **Cyber-Amber Lockdown (`SECURITY CRITICAL`)** |
| `F5` or `/` | Open the **Date Range, BACEN Group (`01`, `46`, `11`), and Text Search Filter** modal with automatic **Opening Balance** recalculation (`F4` inside modal clears filters) |
| `F6` or `C` | Open the **Client Account / Consolidated General Ledger** picker (inside Sisbacen forms, `F6`/`F7` switch service tabs) |
| `F7` or `P` | **POST**: Reconcile and commit all `UNPOSTED` entries to the immutable General Ledger (with strict double-entry verification) |
| `F8` | Cycle live TUI themes between **CRT Phosphor Green**, **SISBACEN 3270 Blue**, **Cyber-Amber CRT**, and **Bloomberg Professional (`:BBG` / `:BLOOMBERG`)** |
| `B` or `Ctrl+R` (or `:BACEN` / `:SYNC`) | **Live Sync with Central Bank of Brazil REST API (`api.bcb.gov.br`)**: fetches official **USD PTAX** (`SGS Series 1`), **EUR PTAX** (`SGS Series 21619`), **SELIC Target Rate** (`SGS Series 432`), and **Monthly IPCA** (`SGS Series 433`) over HTTPS (`WinHTTP` on Windows / `curl` on Linux) |
| `Ctrl+B` (or `:BR`) | Toggle number formatting between **Brazilian Standard (`1.234,56`)** and **Mainframe Standard (`1,234.56`)** |
| `Ctrl+U` (or `:USD` / `:PTAX 5.20`) | Toggle display currency between **Brazilian Real (`R$`)** and **US Dollar (`US$`)** converted using the live BACEN PTAX rate |
| `F9` | Trigger the Cyber-Amber security lockdown alert (`SECURITY CRITICAL`) |
| `F10` | Cycle between the 4 primary views: **General Ledger (ULTRA-LEDGER)**, **SISBACEN Form (PCAM240/PESP580)**, **3-Tab CRT Monitor**, and **3D Boot Screen** |
| `1`, `2`, `3` or `Tab` / `←` / `→` (in CRT Monitor) | Switch between the 3 telemetry tabs: `[1]` CRT Oscilloscope & Divergent Flow, `[2]` Liquidity, SELIC Daily Yield & Monthly Heatmap, `[3]` BACEN Audit (`PCAM240`), Live SGS/PTAX API & Custody Ranking |
| `F12` | Return to the `JMONEY` Boot Screen |
| `:` (with `↑` / `↓` history) | Activate the bottom command line `=>` (accepts quick commands like `TRIAL`, `BACEN`, `SYNC`, `DEB 1042 500 "FEE"`, `CRED 1042 900`, `TRF 1042 3010 250`, plus `CSV`, `QUICK`, `BR`, `USD`, `PTAX 5.15`, `PCAM240`, `PESP580`, `CRT`, `QUIT`) |
| `Esc`, `Q`, or `Ctrl+Q` | Close modals, return from forms to the General Ledger, or exit cleanly restoring the terminal |

---

## Official Central Bank of Brazil REST API Integration (BACEN SGS / PTAX)

The system includes a native HTTPS client (`WinHTTP` on Windows, `curl` on Linux, and `fetch` in WebAssembly) integrated into the accounting engine (`LedgerEngine::fetch_bacen_live_indicators`) that consumes the public Open Data endpoints of the **Central Bank of Brazil Time Series Management System (SGS)**:

- **Base Endpoint**: `https://api.bcb.gov.br/dados/serie/bcdata.sgs.{SERIE_ID}/dados/ultimos/1?formato=json`
- **Live Consumed Series**:
  1. **USD PTAX Sell (`SGS Series 1`)**: Automatically updates the exchange rate used for `R$` ↔ `US$` conversion (`Ctrl+U`) and displayed on `PCAM240` (Group 46) FX screens.
  2. **SELIC Target Rate (`SGS Series 432`, `% p.a.`)**: Displayed in the CRT Monitor (`[F10]` → Tab `[2]` and Tab `[3]`) and used to compute the **Daily Custody Yield (`252 business days`)** in `R$` on the net vault/account balance.
  3. **Monthly IPCA (`SGS Series 433`, `% m/m`) & EUR PTAX (`SGS Series 21619`)**: Displayed in the official BACEN economic indicators panel on the Boot Screen and CRT Telemetry Tab `[3]`.

---

## Running in the Browser via GitHub Pages & WebAssembly

JMoney can also be compiled to **WebAssembly (WASM)** via **Emscripten** and run directly in the browser inside an **xterm.js** terminal emulator (with WebGL/Canvas rendering), preserving the same TrueColor CRT interface, themes, shortcuts, mouse wheel scrolling, `localStorage` persistence, **`.dat` Backup/Restore**, and CSV export.

### Automatic GitHub Pages Deployment (Recommended)

This repository includes [`.github/workflows/deploy-pages.yml`](.github/workflows/deploy-pages.yml):

1. Push the repository to GitHub (`main` or `master` branch).
2. In GitHub, go to **Settings → Pages → Build and deployment → Source** and select **GitHub Actions**.
3. On every push to `main`, GitHub Actions compiles the C++23 target with `emcmake cmake` + `cmake --build` and publishes the static site at `https://<your-username>.github.io/<your-repo>/`.

### Local WebAssembly Build (Optional, with Emscripten)

```bash
emcmake cmake -B build-web -DCMAKE_BUILD_TYPE=Release
cmake --build build-web
cp build-web/jmoney.js build-web/jmoney.wasm web/
python3 -m http.server 8080 --directory web
```

Then open `http://localhost:8080` in your browser.
