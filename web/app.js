(() => {
  "use strict";

  // Must match jmoney::tui::KeyCode in src/tui/terminal.hpp
  const KeyCode = {
    None: 0,
    Char: 1,
    Enter: 2,
    Escape: 3,
    Backspace: 4,
    Tab: 5,
    ShiftTab: 6,
    Up: 7,
    Down: 8,
    Left: 9,
    Right: 10,
    Home: 11,
    End: 12,
    PageUp: 13,
    PageDown: 14,
    Delete: 15,
    Insert: 16,
    F1: 17,
    F2: 18,
    F3: 19,
    F4: 20,
    F5: 21,
    F6: 22,
    F7: 23,
    F8: 24,
    F9: 25,
    F10: 26,
    F11: 27,
    F12: 28,
    WheelUp: 29,
    WheelDown: 30,
  };

  const STORAGE_KEY = "jmoney_ledger_dat_v2";
  const LEDGER_VFS_PATH = "data/jmoney_ledger.dat";

  const loadingOverlay = document.getElementById("loading-overlay");
  const loadingText = document.getElementById("loading-text");
  const exitOverlay = document.getElementById("exit-overlay");
  const storageStatus = document.getElementById("storage-status");
  const scanlineOverlay = document.getElementById("scanline-overlay");
  const btnScanline = document.getElementById("btn-scanline");
  const btnRestart = document.getElementById("btn-restart");
  const btnCsv = document.getElementById("btn-csv");
  const btnBackup = document.getElementById("btn-backup");
  const btnRestore = document.getElementById("btn-restore");
  const inputRestore = document.getElementById("input-restore");
  const btnBacen = document.getElementById("btn-bacen");
  const btnReset = document.getElementById("btn-reset");

  let wasm = null;
  let term = null;
  let fitAddon = null;
  let tickTimer = null;
  let persistTimer = null;

  let cInit = null;
  let cTick = null;
  let cKeyEvent = null;
  let cIsRunning = null;
  let cRestart = null;
  let cForceRedraw = null;
  let cExportCsv = null;
  let cSetBacenRates = null;
  let cResetDemo = null;
  let cReloadFromVfs = null;

  function schedulePersist() {
    if (!wasm || !wasm.FS) return;
    clearTimeout(persistTimer);
    persistTimer = setTimeout(() => {
      try {
        const content = wasm.FS.readFile(LEDGER_VFS_PATH, { encoding: "utf8" });
        localStorage.setItem(STORAGE_KEY, content);
        storageStatus.textContent = "STORAGE: SAVED";
      } catch (_) {
        // File might not exist yet
      }
    }, 250);
  }

  function restoreFromStorage() {
    if (!wasm || !wasm.FS) return;
    try {
      wasm.FS.mkdir("data");
    } catch (_) {
      // Already exists
    }
    try {
      const saved = localStorage.getItem(STORAGE_KEY);
      if (saved && saved.length > 0) {
        wasm.FS.writeFile(LEDGER_VFS_PATH, saved);
        storageStatus.textContent = "STORAGE: RESTORED";
      } else {
        storageStatus.textContent = "STORAGE: DEMO DATA";
      }
    } catch (_) {
      storageStatus.textContent = "STORAGE: MEMORY";
    }
  }

  function sendKey(code, ch = 0, ctrl = false, alt = false) {
    if (!cKeyEvent || !cIsRunning) return;
    if (!cIsRunning()) return;

    cKeyEvent(code, ch, ctrl ? 1 : 0, alt ? 1 : 0);

    // Render immediately for snappy keyboard response
    renderFrame();
    schedulePersist();

    if (!cIsRunning()) {
      exitOverlay.classList.remove("hidden");
    }
  }

  function renderFrame() {
    if (!cTick || !term || !cIsRunning) return;
    if (!cIsRunning()) return;

    const cols = Math.max(60, term.cols || 104);
    const rows = Math.max(20, term.rows || 32);
    const delta = cTick(cols, rows);
    if (delta && delta.length > 0) {
      term.write(delta);
    }
  }

  function mapDomKeyEvent(ev) {
    const key = ev.key;
    if (ev.metaKey) return null;

    switch (key) {
      case "Enter": return { code: KeyCode.Enter };
      case "Escape": return { code: KeyCode.Escape };
      case "Backspace": return { code: KeyCode.Backspace };
      case "Tab": return { code: ev.shiftKey ? KeyCode.ShiftTab : KeyCode.Tab };
      case "ArrowUp": return { code: KeyCode.Up };
      case "ArrowDown": return { code: KeyCode.Down };
      case "ArrowLeft": return { code: KeyCode.Left };
      case "ArrowRight": return { code: KeyCode.Right };
      case "Home": return { code: KeyCode.Home };
      case "End": return { code: KeyCode.End };
      case "PageUp": return { code: KeyCode.PageUp };
      case "PageDown": return { code: KeyCode.PageDown };
      case "Delete": return { code: KeyCode.Delete };
      case "Insert": return { code: KeyCode.Insert };
      case "F1": return { code: KeyCode.F1 };
      case "F2": return { code: KeyCode.F2 };
      case "F3": return { code: KeyCode.F3 };
      case "F4": return { code: KeyCode.F4 };
      case "F5": return { code: KeyCode.F5 };
      case "F6": return { code: KeyCode.F6 };
      case "F7": return { code: KeyCode.F7 };
      case "F8": return { code: KeyCode.F8 };
      case "F9": return { code: KeyCode.F9 };
      case "F10": return { code: KeyCode.F10 };
      case "F11": return { code: KeyCode.F11 };
      case "F12": return { code: KeyCode.F12 };
      default:
        break;
    }

    if (ev.ctrlKey && key.length === 1) {
      const upper = key.toUpperCase();
      const cc = upper.charCodeAt(0);
      if (cc >= 65 && cc <= 90) {
        return { code: KeyCode.Char, ch: cc, ctrl: true, alt: ev.altKey };
      }
    }

    if (!ev.ctrlKey && key.length === 1) {
      const cc = key.charCodeAt(0);
      if (cc >= 32 && cc <= 126) {
        return { code: KeyCode.Char, ch: cc, ctrl: false, alt: ev.altKey };
      }
    }

    return null;
  }

  async function fetchSgsSeries(serieId) {
    const url = `https://api.bcb.gov.br/dados/serie/bcdata.sgs.${serieId}/dados/ultimos/1?formato=json`;
    const controller = new AbortController();
    const timer = setTimeout(() => controller.abort(), 5000);
    try {
      const res = await fetch(url, {
        headers: { Accept: "application/json" },
        signal: controller.signal,
      });
      if (!res.ok) return null;
      const data = await res.json();
      if (!Array.isArray(data) || data.length === 0) return null;
      const rawVal = String(data[0].valor ?? "").replace(",", ".");
      const val = Number.parseFloat(rawVal);
      if (!Number.isFinite(val)) return null;
      return { date: String(data[0].data ?? ""), value: val };
    } catch (_) {
      return null;
    } finally {
      clearTimeout(timer);
    }
  }

  async function syncBacenIndicators() {
    if (!cSetBacenRates) return;
    btnBacen.disabled = true;
    const prevLabel = btnBacen.textContent;
    btnBacen.textContent = "Syncing...";

    try {
      const [usd, eur, selic, ipca] = await Promise.all([
        fetchSgsSeries(1),
        fetchSgsSeries(21619),
        fetchSgsSeries(432),
        fetchSgsSeries(433),
      ]);

      const anyOk = Boolean(usd || eur || selic || ipca);
      cSetBacenRates(
        usd ? usd.value : 0,
        usd ? usd.date : "",
        eur ? eur.value : 0,
        eur ? eur.date : "",
        selic ? selic.value : 0,
        selic ? selic.date : "",
        ipca ? ipca.value : 0,
        ipca ? ipca.date : "",
        anyOk ? 1 : 0
      );
      renderFrame();
    } finally {
      btnBacen.disabled = false;
      btnBacen.textContent = prevLabel;
      if (term) term.focus();
    }
  }

  function downloadCsv() {
    if (!cExportCsv) return;
    const csv = cExportCsv();
    renderFrame();
    if (!csv || csv.length === 0) return;

    const blob = new Blob([csv], { type: "text/csv;charset=utf-8;" });
    const url = URL.createObjectURL(blob);
    const a = document.createElement("a");
    a.href = url;
    a.download = "statement_export.csv";
    document.body.appendChild(a);
    a.click();
    document.body.removeChild(a);
    URL.revokeObjectURL(url);
    if (term) term.focus();
  }

  function setupUiControls() {
    document.querySelectorAll(".key-btn[data-keycode]").forEach((btn) => {
      btn.addEventListener("click", () => {
        const code = Number.parseInt(btn.dataset.keycode, 10);
        if (Number.isFinite(code)) {
          sendKey(code, 0, false, false);
        }
        if (term) term.focus();
      });
    });

    btnCsv.addEventListener("click", downloadCsv);

    if (btnBackup) {
      btnBackup.addEventListener("click", () => {
        if (!wasm || !wasm.FS) return;
        try {
          const content = wasm.FS.readFile(LEDGER_VFS_PATH, { encoding: "utf8" });
          const blob = new Blob([content], { type: "text/plain;charset=utf-8;" });
          const url = URL.createObjectURL(blob);
          const a = document.createElement("a");
          a.href = url;
          a.download = "jmoney_ledger_backup.dat";
          document.body.appendChild(a);
          a.click();
          document.body.removeChild(a);
          URL.revokeObjectURL(url);
          storageStatus.textContent = "STORAGE: BACKUP SAVED";
        } catch (_) {
          // Ledger file not initialized yet
        }
        if (term) term.focus();
      });
    }

    if (btnRestore && inputRestore) {
      btnRestore.addEventListener("click", () => {
        inputRestore.value = "";
        inputRestore.click();
      });
      inputRestore.addEventListener("change", async () => {
        const file = inputRestore.files && inputRestore.files[0];
        if (!file || !wasm || !wasm.FS || !cReloadFromVfs) return;
        try {
          const text = await file.text();
          if (!text.includes("ACC|")) {
            window.alert("Invalid JMoney backup file (missing ACC| account records).");
            return;
          }
          try {
            wasm.FS.mkdir("data");
          } catch (_) {
            // Already exists
          }
          wasm.FS.writeFile(LEDGER_VFS_PATH, text);
          const ok = cReloadFromVfs();
          if (ok) {
            localStorage.setItem(STORAGE_KEY, text);
            storageStatus.textContent = "STORAGE: RESTORED";
            exitOverlay.classList.add("hidden");
            renderFrame();
          }
        } catch (err) {
          window.alert("Failed to restore backup: " + String(err));
        } finally {
          if (term) term.focus();
        }
      });
    }

    btnBacen.addEventListener("click", syncBacenIndicators);

    btnReset.addEventListener("click", () => {
      if (!cResetDemo) return;
      if (!window.confirm("Restore the original demo database? Entries saved in your browser will be replaced.")) {
        if (term) term.focus();
        return;
      }
      localStorage.removeItem(STORAGE_KEY);
      cResetDemo();
      exitOverlay.classList.add("hidden");
      renderFrame();
      schedulePersist();
      if (term) term.focus();
    });

    btnRestart.addEventListener("click", () => {
      if (!cRestart) return;
      cRestart();
      exitOverlay.classList.add("hidden");
      term.write("\x1b[2J\x1b[H");
      renderFrame();
      term.focus();
    });

    btnScanline.addEventListener("click", () => {
      const active = scanlineOverlay.classList.toggle("active");
      btnScanline.textContent = active ? "CRT FX: ON" : "CRT FX: OFF";
      if (term) term.focus();
    });
  }

  function attachPixelGridRenderer() {
    if (!term) return;
    const loadCanvasFallback = () => {
      if (window.CanvasAddon && typeof window.CanvasAddon.CanvasAddon === "function") {
        try {
          term.loadAddon(new window.CanvasAddon.CanvasAddon());
        } catch (_) {
          // Keep default DOM renderer if Canvas addon fails
        }
      }
    };

    if (window.WebglAddon && typeof window.WebglAddon.WebglAddon === "function") {
      try {
        const webgl = new window.WebglAddon.WebglAddon();
        webgl.onContextLoss(() => {
          webgl.dispose();
          loadCanvasFallback();
          if (cForceRedraw) cForceRedraw();
          renderFrame();
        });
        term.loadAddon(webgl);
        return;
      } catch (_) {
        // WebGL unavailable or blocked; fall back to Canvas renderer
      }
    }
    loadCanvasFallback();
  }

  function setupTerminal() {
    term = new window.Terminal({
      fontFamily: '"JetBrains Mono", "Cascadia Mono", "Consolas", monospace',
      fontSize: 14,
      lineHeight: 1.0,
      letterSpacing: 0,
      customGlyphs: true,
      rescaleOverlappingGlyphs: true,
      cursorBlink: false,
      cursorStyle: "block",
      scrollback: 0,
      convertEol: false,
      allowProposedApi: true,
      theme: {
        background: "#050e07",
        foreground: "#00ff66",
        cursor: "#00ff66",
      },
    });

    fitAddon = new window.FitAddon.FitAddon();
    term.loadAddon(fitAddon);

    const container = document.getElementById("terminal-container");
    term.open(container);
    attachPixelGridRenderer();
    fitAddon.fit();

    container.addEventListener(
      "wheel",
      (ev) => {
        if (!cKeyEvent || !cIsRunning || !cIsRunning()) return;
        ev.preventDefault();
        sendKey(ev.deltaY < 0 ? KeyCode.WheelUp : KeyCode.WheelDown, 0, false, false);
      },
      { passive: false }
    );

    // Hide xterm native cursor (JMoney draws its own blinking block cursor)
    term.write("\x1b[?25l\x1b[2J\x1b[H");

    // Intercept all keyboard events at window level when terminal is active
    term.attachCustomKeyEventHandler((ev) => {
      if (ev.type !== "keydown") return false;
      const mapped = mapDomKeyEvent(ev);
      if (mapped) {
        // Keep F11/F12 usable for browser fullscreen/DevTools if needed; F12 is in the dock
        if (ev.key !== "F11" && ev.key !== "F12") {
          ev.preventDefault();
        }
        sendKey(mapped.code, mapped.ch || 0, Boolean(mapped.ctrl), Boolean(mapped.alt));
        return false;
      }
      return false;
    });

    // Resize handling
    const onResize = () => {
      if (!fitAddon || !term) return;
      fitAddon.fit();
      if (cForceRedraw) {
        cForceRedraw();
      }
      term.write("\x1b[2J\x1b[H");
      renderFrame();
    };

    window.addEventListener("resize", onResize);
    if (document.fonts && typeof document.fonts.addEventListener === "function") {
      document.fonts.addEventListener("loadingdone", onResize);
    }
    term.focus();
  }

  async function waitForFonts(timeoutMs = 1500) {
    if (!document.fonts || !document.fonts.ready) return;
    try {
      await Promise.race([
        document.fonts.ready,
        new Promise((resolve) => setTimeout(resolve, timeoutMs)),
      ]);
    } catch (_) {
      // Proceed with fallback monospace font
    }
  }

  async function boot() {
    setupUiControls();
    await waitForFonts();
    setupTerminal();

    if (typeof window.createJMoneyModule !== "function") {
      loadingText.textContent =
        "ERROR: jmoney.js / jmoney.wasm module not found. Build with Emscripten or deploy via GitHub Actions.";
      return;
    }

    try {
      wasm = await window.createJMoneyModule();
      cInit = wasm.cwrap("jmoney_init", null, []);
      cTick = wasm.cwrap("jmoney_tick", "string", ["number", "number"]);
      cKeyEvent = wasm.cwrap("jmoney_key_event", null, ["number", "number", "number", "number"]);
      cIsRunning = wasm.cwrap("jmoney_is_running", "number", []);
      cRestart = wasm.cwrap("jmoney_restart", null, []);
      cForceRedraw = wasm.cwrap("jmoney_force_redraw", null, []);
      cExportCsv = wasm.cwrap("jmoney_export_csv", "string", []);
      cSetBacenRates = wasm.cwrap("jmoney_set_bacen_rates", null, [
        "number", "string",
        "number", "string",
        "number", "string",
        "number", "string",
        "number",
      ]);
      cResetDemo = wasm.cwrap("jmoney_reset_demo", null, []);
      cReloadFromVfs = wasm.cwrap("jmoney_reload_from_vfs", "number", []);

      restoreFromStorage();
      cInit();
      loadingOverlay.classList.add("hidden");

      renderFrame();
      tickTimer = setInterval(renderFrame, 60);

      // Non-blocking live BACEN indicator sync on startup
      syncBacenIndicators();
    } catch (err) {
      loadingText.textContent = "FAILED TO INITIALIZE WEBASSEMBLY: " + String(err);
    }
  }

  window.addEventListener("DOMContentLoaded", boot);
})();
