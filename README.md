# JMoney — Sistema Bancário Livro-Razão (ULTRA-LEDGER & SISBACEN TUI)

Sistema bancário **Keyboard-First** e **multiplataforma** (Windows e Linux) desenvolvido em **C++23 moderno** sem dependências de bibliotecas externas (*Zero Third-Party Dependencies*). Projetado para operações de depósitos, saques, transferências em partidas dobradas, operações cambiais vinculadas (`PCAM240/260` - Grupo 46 BACEN), cadastro de clientes (`PESP580`) e consulta de **extrato por período de datas**, com interface TUI retrô fiel às estéticas **CRT Fósforo Verde (ULTRA-LEDGER 1988)**, **IBM 3270 / EXTRA! Sisbacen Azul Marinho** e **Cyber-Amber Security CRT**.

---

## Sumário

1. [Visão Geral e Funcionalidades](#1-visão-geral-e-funcionalidades)
2. [Requisitos e Dependências](#2-requisitos-e-dependências)
3. [Compilação e Execução (Windows e Linux)](#3-compilação-e-execução-windows-e-linux)
4. [Arquitetura e Estrutura do Projeto](#4-arquitetura-e-estrutura-do-projeto)
5. [Persistência de Dados e Integridade (`main.dat`)](#5-persistência-de-dados-e-integridade-maindat)
6. [Regras de Negócio e Conformidade BACEN](#6-regras-de-negócio-e-conformidade-bacen)
7. [Módulos Visuais e Temas CRT](#7-módulos-visuais-e-temas-crt)
8. [Guia Completo de Atalhos e Comandos](#8-guia-completo-de-atalhos-e-comandos)

---

## 1. Visão Geral e Funcionalidades

- **Motor Contábil de Partidas Dobradas (`Double-Entry Ledger`)**:
  - Todos os valores monetários são processados internamente em **centavos (`int64_t`)**, eliminando erros de arredondamento de ponto flutuante (IEEE 754).
  - Separação estrita entre lançamentos em lote aberto (`UNPOSTED`) e lançamentos efetivados/conciliados (`POSTED` — imutáveis no Livro-Razão).
  - Tentativas de exclusão de registros efetivados (`POSTED`) acionam o bloqueio de auditoria **Cyber-Amber (`SECURITY CRITICAL`)**; correções de lançamentos efetivados exigem **Estorno Contábil (`EST999`)** por contrapartida.
- **Extrato por Período de Datas e Filtros Avançados**:
  - Recálculo automático do **Saldo Anterior (`Opening Balance`)** com base em todas as movimentações anteriores à data inicial do filtro.
  - Cálculo instantâneo de total de créditos, total de débitos, saldo progressivo linha a linha (`Running Balance`) e saldo final do período.
- **Conformidade com Transações SISBACEN**:
  - **PCAM240 / PCAM260 (Grupo 46 - TIR / Contas de Domiciliados no Exterior)**: Exige vinculação obrigatória do lançamento a débito (Tipo 1 - Ingresso/Conversão RDE-ROF) ao `ID#` do lançamento a crédito correspondente (Tipo 2 - Remessa) com validação exata de valores (Comunicado BACEN 7.485).
  - **PESP580 (Grupo 11)**: Cadastro de clientes e contas correntes (Residentes no Brasil ou Domiciliados no Exterior) e tarifas bancárias.
- **Telemetria Bancária CRT em 3 Abas**:
  - **Aba 1**: Histograma divergente de fluxo diário (Crédito vs Débito), proporção de volume e osciloscópio da curva de saldo (`MAX`, `MIN` e linha média).
  - **Aba 2**: Indicadores de liquidez (Saldo Médio Diário - SMD, Índice de Cobertura, Velocidade de Giro/Turnover, Ticket Médio) e Mapa de Calor (*Heatmap*) mensal (dias 01 a 31).
  - **Aba 3**: Auditoria por Grupo BACEN (`01`, `46`, `11`), checksum de integridade de transferências e ranking de custódia por cliente (*Share do Cofre*).

---

## 2. Requisitos e Dependências

O projeto utiliza exclusivamente a **Biblioteca Padrão do C++23 (STL)** e as APIs nativas do sistema operacional para manipulação de terminal. **Não é necessário instalar bibliotecas externas como `ncurses`, `pdcurses` ou `boost`.**

### Dependências de Ferramentas de Build

| Componente | Versão Mínima | Observações |
| :--- | :--- | :--- |
| **Padrão C++** | **C++23** | Utiliza `<filesystem>`, `<string_view>`, `<optional>`, `<chrono>`, etc. |
| **CMake** | **3.20+** | Gerador multiplataforma do sistema de build. |
| **Compilador (Linux)** | **GCC (`g++`) 13+** ou **Clang 16+** | Suporte completo a C++23 e `std::filesystem`. |
| **Compilador (Windows)** | **MinGW-w64 (GCC 13+)** ou **MSVC (Visual Studio 2022)** | Inclui compilador de recursos (`windres` / `rc.exe`) para o ícone `.ico`. |
| **Terminal** | Qualquer terminal UTF-8 / ANSI TrueColor (24-bit RGB) | Windows Terminal, PowerShell, GNOME Terminal, Konsole, Alacritty, Kitty, xterm, etc. |

### APIs Nativas Utilizadas por Plataforma

- **Windows (`_WIN32`)**: `<windows.h>` e `<conio.h>` (`SetConsoleMode` com `ENABLE_VIRTUAL_TERMINAL_PROCESSING`, `SetConsoleOutputCP(CP_UTF8)`, `_getch`).
- **Linux / POSIX**: `<termios.h>`, `<unistd.h>`, `<sys/ioctl.h>`, `<sys/select.h>` e `<csignal>` (modo *raw* não-canônico via `tcgetattr`/`tcsetattr`, detecção de tamanho de janela com `TIOCGWINSZ`, leitura assíncrona com `select` e decodificador de sequências de escape ANSI CSI/SS3).

---

## 3. Compilação e Execução (Windows e Linux)

### No Linux (Ubuntu / Debian)

1. **Instale as ferramentas de compilação padrão** (caso ainda não estejam instaladas):
   ```bash
   sudo apt update
   sudo apt install -y build-essential cmake g++
   ```

2. **Configure e compile o projeto com CMake**:
   ```bash
   cmake -B build -DCMAKE_BUILD_TYPE=Release
   cmake --build build
   ```

3. **Execute o sistema**:
   ```bash
   ./build/jmoney
   ```

### No Windows (PowerShell, Windows Terminal ou CMD)

1. **Execução rápida via script auxiliar** (compila automaticamente caso o binário não exista):
   ```powershell
   .\run_jmoney.bat
   ```

2. **Ou compilando manualmente via CMake (MinGW-w64 ou MSVC)**:
   ```powershell
   cmake -B build -DCMAKE_BUILD_TYPE=Release
   cmake --build build
   .\build\jmoney.exe
   ```

### Modo de Autoteste e Verificação Não-Interativa (`--self-test`)

Para validar o motor contábil, a persistência de arquivos e a renderização das 4 telas TUI em pipelines de CI/CD ou terminais sem interação humana:

```bash
# Linux
./build/jmoney --self-test

# Windows
.\build\jmoney.exe --self-test
```

---

## 4. Arquitetura e Estrutura do Projeto

```text
JMoney/
├── CMakeLists.txt             # Configuração de build multiplataforma (C++23, Windows/Linux/WASM)
├── README.md                  # Documentação completa do projeto
├── run_jmoney.bat             # Script de inicialização/compilação rápida para Windows
├── assets/
│   ├── jmoney.ico             # Ícone oficial do aplicativo (Windows)
│   └── jmoney.rc              # Script de recursos Win32 (compilado apenas no Windows)
├── data/
│   ├── jmoney_ledger.dat      # Diário contábil legível por humanos (pipe-delimited)
│   └── main.dat               # Snapshot binário atômico com verificação de integridade CRC32
└── src/
    ├── main.cpp               # Ponto de entrada e rotina de verificação (--self-test)
    ├── domain/
    │   ├── ledger.hpp         # Modelos de domínio (ClientAccount, LedgerEntry, LedgerEngine)
    │   └── ledger.cpp         # Regras contábeis, partidas dobradas, persistência e CRC32
    └── tui/
        ├── terminal.hpp       # Abstração de tela (ScreenBuffer, Cell, Style, KeyEvent, ThemePalette)
        ├── terminal.cpp       # Driver multiplataforma (Win32 Console API / POSIX termios + ANSI)
        ├── app.hpp            # Estado da aplicação TUI, modais e controladores de visão
        └── app.cpp            # Renderizadores das 4 telas, gráficos CRT e tratamento de eventos
```

### Camadas do Sistema

1. **Camada de Domínio (`jmoney::domain`)**:
   - Independente de interface gráfica ou sistema operacional.
   - Gerencia contas analíticas e sintéticas (`0001-X`), lançamentos, auditoria de lotes, conciliação estrita (`Debito == Credito`), estornos e consultas filtradas.
   - Manipula todos os caminhos de arquivo com `std::filesystem::path` para compatibilidade transparente entre Windows (`\`) e Linux (`/`).
2. **Camada de Terminal e Renderização (`jmoney::tui::Terminal` & `ScreenBuffer`)**:
   - Mantém um *buffer* bidimensional de células (`Cell`) com suporte a caracteres UTF-8 de desenho de caixa (`╔═╗`, `┌─┐`, `█▓▒░`) e cores RGB de 24 bits.
   - Gera quadros otimizados via sequências de escape ANSI (`\x1b[38;2;R;G;Bm`, `\x1b[H`), evitando *flickering* e eliminando chamadas de sistema como `system("cls")` ou `system("clear")`.
   - Utiliza o *Alternate Screen Buffer* (`\x1b[?1049h` / `\x1b[?1049l`) e restaura automaticamente o estado do terminal no destrutor ou ao receber sinais `SIGINT`/`SIGTERM`.
3. **Camada de Aplicação (`jmoney::tui::JMoneyApp`)**:
   - Orquestra as 4 visões principais, os 5 modais interativos, a linha de comando direta (`=>`) e a troca dinâmica de temas visuais.

---

## 5. Persistência de Dados e Integridade (`main.dat`)

O `LedgerEngine` implementa uma estratégia de persistência dupla e atômica no diretório `data/`:

1. **Snapshot Binário Atômico (`data/main.dat`)**:
   - Cabeçalho mágico de 8 bytes: `JMNYBIN2`.
   - Serialização binária compacta de todas as contas e lançamentos.
   - **Verificação de Integridade CRC32 (IEEE 802.3)**: Ao gravar o arquivo, um checksum CRC32 é calculado sobre todo o payload e anexado ao final do arquivo. No carregamento (`load()`), o arquivo só é aceito se o CRC32 calculado coincidir exatamente com o armazenado.
2. **Diário Texto Legível (`data/jmoney_ledger.dat`)**:
   - Formato delimitado por *pipe* (`|`) com registros `ACC|...` (Contas) e `TXN|...` (Transações), permitindo auditoria externa e fácil leitura humana.
3. **Escrita Atômica (*Write-Ahead Temp + Rename*)**:
   - As gravações são feitas inicialmente em arquivos temporários (`.tmp`), sincronizadas com `flush()` e substituídas atomicamente via `std::filesystem::rename`, prevenindo corrupção de dados em caso de queda de energia ou interrupção abrupta.
4. **Auto-Seeding**:
   - Caso os arquivos de dados não existam na primeira execução, o sistema cria automaticamente a pasta `data/` e popula uma base de demonstração realista (contas analíticas, conta sintética de compensação `0001-X` e lançamentos de exemplo).

---

## 6. Regras de Negócio e Conformidade BACEN

| Código / Regra | Descrição Operacional |
| :--- | :--- |
| **`DEP100`** | Depósito / Ingresso em Conta Corrente (Grupo `01` - Caixa). |
| **`DEB200` / `SAQ210`** | Saque ou Débito autorizado em Conta Corrente (Grupo `01`). |
| **`TRF300`** | Transferência interna entre contas (Partidas Dobradas: gera par Débito + Crédito vinculados). |
| **`PCAM240` / `PCAM260`** | Movimentação em conta de domiciliado no exterior (Grupo `46` - TIR). Um lançamento a débito no Grupo `46` exige informar na descrição o `#ID` do lançamento a crédito correspondente e possuir exatamente o mesmo valor monetário. |
| **`PESP580`** | Confecção/atualização de cadastro de cliente para início de relacionamento ou tarifa bancária (Grupo `11`). |
| **`CMP700`** | Contrapartida automática na Conta Sintética de Compensação (`0001-X`) para equilibrar lotes na efetivação (`POST`). |
| **`EST999`** | Estorno contábil oficial de lançamento já efetivado (`POSTED`), gerando lançamento inverso vinculado ao ID original. |

---

## 7. Módulos Visuais e Temas CRT

### As 4 Telas Principais (Alternáveis via `F10`)
1. **Boot Screen SISBACEN / JMoney (`SplashSisbacen`)**: Logotipo 3D ANSI, diagnóstico de inicialização do cofre central e menu rápido numerado (`1` a `5`).
2. **Livro-Razão & Extrato (`MainLedger`)**: Tabela estilo *ULTRA-LEDGER Professional v2.1* com barra de rolagem retrô, filtro de período ativo e painel `[ SUMMARY ]` com Saldo Anterior, Total de Débitos, Total de Créditos, Diferença Líquida e Saldo Final.
3. **Formulário Transacional SISBACEN (`SisbacenForm`)**: Interface inspirada no terminal IBM 3270 / EXTRA! do Banco Central com 4 abas de serviço (`Depósito`, `Saque/PCAM240`, `Transferência TIR` e `Cadastro PESP580`).
4. **Monitor Gráfico CRT (`TelemetryCrt`)**: Painel analítico de 3 abas com gráficos em blocos Unicode, osciloscópio de saldo, KPIs de liquidez, *heatmap* mensal e auditoria BACEN.

### Os 3 Temas Visuais (Alternáveis em Tempo Real via `F8`)
- **`CRT PHOSPHOR GREEN (ULTRA-LEDGER 1988)`**: Fósforo verde clássico P1 sobre fundo preto-esverdeado profundo.
- **`SISBACEN 3270 NAVY (BACEN DEINF/PCAM240)`**: Azul marinho autêntico do terminal 3270 com rótulos ciano, campos em branco brilhante e alertas em amarelo.
- **`CYBER-PUNK AMBER CRT (GLOBAL_NET v2.04)`**: Fósforo âmbar/dourado P3 de alta intensidade.

---

## 8. Guia Completo de Atalhos e Comandos

| Tecla / Atalho | Ação no Sistema |
| :--- | :--- |
| `1` a `5` (na Tela Inicial) | Atalhos diretos da Boot Screen: `1` Livro-Razão, `2` Nova Movimentação (`PCAM240`), `3` Extrato por Data, `4` Monitor Gráfico CRT, `5` Cadastro de Clientes (`PESP580`) |
| `↑` / `↓` ou `J` / `K` | Navega pelo menu inicial, pelos lançamentos do Livro-Razão / Extrato ou campos de formulário |
| `←` / `→` + `M` (no Livro-Razão) | Navega e executa ações na Barra de Menu Superior (`FILE`, `EDIT`, `VIEW`, `REPORTS`, `TOOLS`, `UTILITIES`, `HELP`) |
| `PageUp` / `PageDown` / `Home` / `End` | Rolagem rápida pelo Livro-Razão (`g` / `G` também suportados) |
| `Enter` | No Livro-Razão: inspeciona auditoria do lançamento e permite **Estorno Contábil** (`E`). Nos formulários: confirma a operação (`ENTRA=SEGUE`) |
| `F1` | Abre o Manual de Operação e Referência Rápida |
| `F2` | Salva/sincroniza imediatamente em disco (`data/jmoney_ledger.dat` e `data/main.dat`) ou confirma formulário |
| `F3` (ou `D`, `S`, `T`, `N`) | Abre a tela **SISBACEN (`PCAM240 / PESP580`)** para Depósito (`D`), Saque/Débito (`S`), Transferência (`T`) ou Novo Cliente (`N`) |
| `I` ou `Ctrl+N` (ou `:QUICK`) | Abre o **Modal Flutuante de Lançamento Rápido** (permite entrada via comando CLI como `DEB 1042 1200.00 "ALUGUEL"` ou formulário compacto com auto-equilíbrio na conta sintética `0001-X`) |
| `X` ou `Ctrl+E` (ou `:CSV`) | Exporta imediatamente o extrato filtrado atual para **`data/extrato_export.csv`** |
| `F4` ou `Del` | Exclui lançamento em lote (`UNPOSTED`). Se tentar excluir registro já efetivado (`POSTED`), aciona o **Lockdown Cyber-Amber (`SECURITY CRITICAL`)** |
| `F5` ou `/` | Abre o modal de **Extrato por Período de Datas, Grupo BACEN (`01`, `46`, `11`) e Busca** com recálculo automático do **Saldo Anterior** (`F4` dentro do modal limpa os filtros) |
| `F6` ou `C` | Abre o seletor rápido de **Conta Corrente de Cliente** ou **Livro-Razão Geral Consolidado** (no formulário Sisbacen, `F6`/`F7` alternam entre abas de serviço) |
| `F7` ou `P` | **POST**: Concilia e efetiva todos os lançamentos `UNPOSTED` no Livro-Razão imutável (com verificação estrita de partidas dobradas) |
| `F8` | Alterna em tempo real a estética visual TUI entre **CRT Phosphor Green**, **SISBACEN 3270 Blue**, **Cyber-Amber CRT** e **Bloomberg Professional (`:BBG` / `:BLOOMBERG`)** |
| `B` ou `Ctrl+R` (ou `:BACEN` / `:SYNC`) | **Sincroniza em Tempo Real com a API REST do Banco Central (`api.bcb.gov.br`)**: busca a cotação oficial do **Dólar PTAX** (`Série SGS 1`), **Euro PTAX** (`Série SGS 21619`), **Taxa SELIC Meta** (`Série SGS 432`) e **IPCA Mensal** (`Série SGS 433`) via HTTPS (`WinHTTP` no Windows / `curl` no Linux) |
| `Ctrl+B` (ou `:BR`) | Alterna a formatação numérica entre o **Padrão Brasileiro (`1.234,56`)** e o **Padrão Mainframe (`1,234.56`)** |
| `Ctrl+U` (ou `:USD` / `:PTAX 5.20`) | Alterna a moeda de exibição entre **Real Brasileiro (`R$`)** e **Dólar (`US$`)** convertido pela taxa PTAX oficial sincronizada do BACEN |
| `F9` | Exibe o alerta de bloqueio de segurança Cyber-Amber (`SECURITY CRITICAL`) |
| `F10` | Alterna entre os 4 módulos visuais: **Livro-Razão (ULTRA-LEDGER)**, **Formulário SISBACEN (PCAM240/PESP580)**, **Monitor Gráfico CRT de 3 Abas** e **Boot Screen 3D** |
| `1`, `2`, `3` ou `Tab` / `←` / `→` (no Monitor CRT) | Alterna entre as 3 abas de telemetria e inteligência bancária: `[1]` Osciloscópio CRT & Fluxo Divergente, `[2]` Liquidez, Rendimento Diário SELIC & Heatmap Mensal, `[3]` Auditoria BACEN (`PCAM240`), API SGS/PTAX Live & Ranking de Custódia |
| `F12` | Retorna à Boot Screen do Banco `JMONEY` |
| `:` (com histórico `↑` / `↓`) | Ativa a linha de comando direta `=>` no rodapé (aceita comandos rápidos como `BACEN`, `SYNC`, `DEB 1042 500 "TAXA"`, `CRED 1042 900`, `TRF 1042 3010 250`, além de `CSV`, `QUICK`, `BR`, `USD`, `PTAX 5.15`, `PCAM240`, `PESP580`, `CRT`, `QUIT`) |
| `Esc`, `Q` ou `Ctrl+Q` | Fecha modais, retorna da tela de transação ao Livro-Razão ou encerra o sistema restaurando o terminal |

---

## 🌐 Integração Oficial com a API REST do Banco Central (BACEN SGS / PTAX)

O sistema possui um cliente HTTPS nativo (`WinHTTP` na API do Windows e `curl` no Linux) integrado ao motor contábil (`LedgerEngine::fetch_bacen_live_indicators`) que consome os endpoints públicos de Dados Abertos do **Sistema Gerenciador de Séries Temporais (SGS) do Banco Central do Brasil**:

- **Endpoint Base**: `https://api.bcb.gov.br/dados/serie/bcdata.sgs.{SERIE_ID}/dados/ultimos/1?formato=json`
- **Séries Consumidas em Tempo Real**:
  1. **Dólar PTAX Venda (`Série SGS 1`)**: Atualiza automaticamente a taxa de câmbio usada na conversão `R$` ↔ `US$` (`Ctrl+U`) e exibida no cabeçalho das telas de câmbio internacional `PCAM240` (Grupo 46).
  2. **Taxa SELIC Meta (`Série SGS 432`, `% a.a.`)**: Exibida no Monitor CRT (`[F10]` → Aba `[2]` e Aba `[3]`) e usada para calcular automaticamente o **Rendimento Diário de Custódia (`252 dias úteis`)** em `R$` sobre o saldo líquido do cofre/conta.
  3. **IPCA Mensal (`Série SGS 433`, `% a.m.`) & Euro PTAX (`Série SGS 21619`)**: Exibidos no painel de indicadores econômicos oficiais do BACEN na Boot Screen e na Aba `[3]` de Telemetria CRT.

---

## 🚀 Executando no Navegador (Google Chrome) via GitHub Pages & WebAssembly

O JMoney também pode ser compilado para **WebAssembly (WASM)** via **Emscripten** e executado diretamente no Google Chrome dentro do emulador de terminal **xterm.js**, mantendo a mesma interface CRT TrueColor, temas, atalhos, persistência local (`localStorage`) e exportação CSV.

### Publicação Automática no GitHub Pages (Recomendado)

O repositório já inclui o workflow [`.github/workflows/deploy-pages.yml`](.github/workflows/deploy-pages.yml):

1. Suba o projeto para um repositório no GitHub (branch `main` ou `master`).
2. No GitHub, acesse **Settings → Pages → Build and deployment → Source** e selecione **GitHub Actions**.
3. A cada push na `main`, o GitHub Actions compila o C++23 com `emcmake cmake` + `cmake --build` e publica automaticamente o site estático em `https://<seu-usuario>.github.io/<seu-repositorio>/`.

### Compilação WebAssembly Local (Opcional, com Emscripten)

```bash
emcmake cmake -B build-web -DCMAKE_BUILD_TYPE=Release
cmake --build build-web
cp build-web/jmoney.js build-web/jmoney.wasm web/
python3 -m http.server 8080 --directory web
```

Depois basta abrir `http://localhost:8080` no Google Chrome.



