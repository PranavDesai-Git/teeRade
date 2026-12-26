// teeRade frontend controller — vanilla JS + SSE

(() => {
  const $ = (id) => document.getElementById(id);

  const state = {
    sim: null,
    meta: null,
    bars: [],
    portfolio: null,
    activeTab: "positions",
    splitMode: false,
    panes: [], // { symbol, allBars, currency, chart, el, priceEl, sellBtn }
    scrubbing: false,
    es: null,
    toastTimer: null,
  };

  const els = {
    searchInput: $("search-input"),
    searchResults: $("search-results"),
    heroSearchInput: $("hero-search-input"),
    heroSearchResults: $("hero-search-results"),
    intervalSelect: $("interval-select"),
    rangeSelect: $("range-select"),
    btnSplit: $("btn-split"),
    splitGrid: $("split-grid"),
    hdrSymbol: $("hdr-symbol"),
    hdrPrice: $("hdr-price"),
    hdrChange: $("hdr-change"),
    connDot: $("conn-dot"),
    hudSymbol: $("hud-symbol"),
    hudExchange: $("hud-exchange"),
    hudOhlc: $("hud-ohlc"),
    hudO: $("hud-o"),
    hudH: $("hud-h"),
    hudL: $("hud-l"),
    hudC: $("hud-c"),
    hudV: $("hud-v"),
    canvas: $("price-canvas"),
    chartEmpty: $("chart-empty"),
    qtyInput: $("qty-input"),
    qtyDec: $("qty-dec"),
    qtyInc: $("qty-inc"),
    orderEstimate: $("order-estimate"),
    btnBuy: $("btn-buy"),
    btnSell: $("btn-sell"),
    btnSellAll: $("btn-sell-all"),
    acctCash: $("acct-cash"),
    acctEquity: $("acct-equity"),
    acctUnrealized: $("acct-unrealized"),
    acctRealized: $("acct-realized"),
    posCount: $("pos-count"),
    tradeCount: $("trade-count"),
    positionsPanel: $("positions-panel"),
    tradesPanel: $("trades-panel"),
    btnPlay: $("btn-play"),
    scrubber: $("time-scrubber"),
    timelineStart: $("timeline-start"),
    timelineEnd: $("timeline-end"),
    simTime: $("sim-time"),
    simOffset: $("sim-offset"),
    btnOpenReset: $("btn-open-reset"),
    resetDialog: $("reset-dialog"),
    resetCashInput: $("reset-cash-input"),
    btnCancelReset: $("btn-cancel-reset"),
    btnConfirmReset: $("btn-confirm-reset"),
    toast: $("toast"),
  };

  const chart = new window.CandleChart(els.canvas, {
    onHover: (bar) => renderHudBar(bar),
  });

  $("zoom-in").addEventListener("click", () => chart.zoomBy(0.75, 1));
  $("zoom-out").addEventListener("click", () => chart.zoomBy(1.33, 1));
  $("zoom-reset").addEventListener("click", () => chart.resetView());

  function fmtMoney(val, currency = "USD") {
    if (!Number.isFinite(val)) return "—";
    try {
      return new Intl.NumberFormat("en-US", {
        style: "currency",
        currency: currency || "USD",
        minimumFractionDigits: 2,
        maximumFractionDigits: 2,
      }).format(val);
    } catch {
      return val.toFixed(2);
    }
  }

  function fmtSignedMoney(val, currency = "USD") {
    if (!Number.isFinite(val)) return "—";
    const prefix = val > 0 ? "+" : "";
    return `${prefix}${fmtMoney(val, currency)}`;
  }

  function fmtVol(v) {
    if (!Number.isFinite(v)) return "—";
    if (v >= 1_000_000) return `${(v / 1_000_000).toFixed(2)}M`;
    if (v >= 1_000) return `${(v / 1_000).toFixed(1)}K`;
    return String(v);
  }

  function showToast(msg, isError = false) {
    els.toast.textContent = msg;
    els.toast.classList.toggle("error", isError);
    els.toast.hidden = false;
    clearTimeout(state.toastTimer);
    state.toastTimer = setTimeout(() => {
      els.toast.hidden = true;
    }, 2600);
  }

  async function apiJson(url, opts = {}) {
    const res = await fetch(url, {
      headers: { "Content-Type": "application/json", ...(opts.headers || {}) },
      ...opts,
    });
    const data = await res.json().catch(() => ({}));
    if (!res.ok) {
      throw new Error(data.error || `Request failed (${res.status})`);
    }
    return data;
  }

  function getQty() {
    const n = Math.floor(Number(els.qtyInput.value));
    return Number.isFinite(n) && n > 0 ? n : 1;
  }

  function renderHudBar(bar) {
    if (!bar) {
      els.hudOhlc.hidden = true;
      return;
    }
    els.hudOhlc.hidden = false;
    els.hudO.textContent = bar.open.toFixed(2);
    els.hudH.textContent = bar.high.toFixed(2);
    els.hudL.textContent = bar.low.toFixed(2);
    els.hudC.textContent = bar.close.toFixed(2);
    els.hudV.textContent = fmtVol(bar.volume);
  }

  function activeTradesForChart() {
    if (!state.portfolio || !state.sim || !state.sim.symbol) return [];
    return state.portfolio.trades.filter((t) => t.symbol === state.sim.symbol);
  }

  function renderOrderControls() {
    const qty = getQty();
    const loaded = !!(state.sim && state.sim.loaded && state.sim.current_price != null);
    const price = loaded ? state.sim.current_price : null;
    const currency = (state.sim && state.sim.currency) || "USD";

    els.btnBuy.textContent = `Buy ${qty}`;
    els.btnSell.textContent = `Sell ${qty}`;
    els.btnBuy.disabled = !loaded;

    if (loaded) {
      els.orderEstimate.textContent = fmtMoney(price * qty, currency);
    } else {
      els.orderEstimate.textContent = "—";
    }

    const pos =
      loaded && state.portfolio
        ? state.portfolio.positions.find((p) => p.symbol === state.sim.symbol)
        : null;

    els.btnSell.disabled = !pos || pos.quantity < 1;
    if (pos && pos.quantity > 0) {
      els.btnSellAll.hidden = false;
      els.btnSellAll.textContent = `Sell all ${pos.quantity}`;
    } else {
      els.btnSellAll.hidden = true;
    }
  }

  function renderSimState(sim) {
    state.sim = sim;
    const loaded = !!(sim && sim.loaded);

    document.body.classList.toggle("is-empty", !loaded);
    els.chartEmpty.hidden = loaded;
    els.btnPlay.disabled = !loaded;
    els.scrubber.disabled = !loaded;
    document.querySelectorAll("[data-step]").forEach((btn) => {
      btn.disabled = !loaded;
    });

    if (!loaded) {
      els.hdrSymbol.textContent = "No chart";
      els.hdrPrice.textContent = "—";
      els.hdrChange.hidden = true;
      els.hudSymbol.textContent = "Ready to replay";
      els.hudExchange.textContent = "";
      els.hudOhlc.hidden = true;
      els.simTime.textContent = "—";
      els.simOffset.textContent = "";
      els.timelineStart.textContent = "—";
      els.timelineEnd.textContent = "—";
      els.btnPlay.textContent = "Play";
      els.btnPlay.classList.remove("is-playing");
      renderOrderControls();
      return;
    }

    const currency = sim.currency || "USD";
    els.hdrSymbol.textContent = sim.symbol;
    els.hdrPrice.textContent = sim.current_price != null ? fmtMoney(sim.current_price, currency) : "—";

    const refClose = state.meta && state.meta.chart_previous_close;
    if (sim.current_price != null && refClose && refClose > 0) {
      const pct = ((sim.current_price - refClose) / refClose) * 100;
      const sign = pct >= 0 ? "+" : "";
      els.hdrChange.textContent = `${sign}${pct.toFixed(2)}%`;
      els.hdrChange.classList.toggle("up", pct >= 0);
      els.hdrChange.classList.toggle("down", pct < 0);
      els.hdrChange.hidden = false;
    } else {
      els.hdrChange.hidden = true;
    }

    els.hudSymbol.textContent = sim.symbol;
    els.hudExchange.textContent = (state.meta && state.meta.full_exchange_name) || "";

    els.btnPlay.textContent = sim.paused ? "Play" : "Pause";
    els.btnPlay.classList.toggle("is-playing", !sim.paused);

    els.simTime.textContent = sim.current_time_local || "—";
    els.simOffset.textContent = sim.utc_offset || "";
    els.timelineStart.textContent = sim.range_start_local ? sim.range_start_local.slice(5, 16) : "—";
    els.timelineEnd.textContent = sim.range_end_local ? sim.range_end_local.slice(5, 16) : "—";

    if (!state.scrubbing && sim.range_end > sim.range_start) {
      els.scrubber.min = String(sim.range_start);
      els.scrubber.max = String(sim.range_end);
      els.scrubber.value = String(sim.current_time);
    }

    // Sync speed segmented control
    const speedRadio = document.querySelector(`input[name="speed"][value="${sim.tick_ms}"]`);
    if (speedRadio) speedRadio.checked = true;

    if (state.splitMode) {
      updateSplitPanes();
    }

    renderOrderControls();
  }

  function renderPortfolio(pf) {
    state.portfolio = pf;
    const currency = (state.sim && state.sim.currency) || "USD";

    els.acctCash.textContent = fmtMoney(pf.cash, currency);
    els.acctEquity.textContent = fmtMoney(pf.total_equity, currency);

    els.acctUnrealized.textContent = fmtSignedMoney(pf.unrealized_pnl, currency);
    els.acctUnrealized.classList.toggle("pos-up", pf.unrealized_pnl > 0);
    els.acctUnrealized.classList.toggle("pos-down", pf.unrealized_pnl < 0);

    els.acctRealized.textContent = fmtSignedMoney(pf.realized_pnl, currency);
    els.acctRealized.classList.toggle("pos-up", pf.realized_pnl > 0);
    els.acctRealized.classList.toggle("pos-down", pf.realized_pnl < 0);

    els.posCount.textContent = String(pf.positions.length);
    els.tradeCount.textContent = String(pf.trades.length);

    // Positions list
    els.positionsPanel.innerHTML = "";
    if (!pf.positions.length) {
      const p = document.createElement("p");
      p.className = "blotter-empty";
      p.textContent = "No open positions yet.";
      els.positionsPanel.appendChild(p);
    } else {
      for (const pos of pf.positions) {
        const card = document.createElement("div");
        card.className = "pos-card";
        const pnlClass = pos.unrealized_pnl > 0 ? "pos-up" : pos.unrealized_pnl < 0 ? "pos-down" : "";

        const mainBtn = document.createElement("button");
        mainBtn.type = "button";
        mainBtn.className = "pos-card-main";
        mainBtn.innerHTML = `
          <div class="row-left">
            <span class="row-sym">${pos.symbol}</span>
            <span class="row-sub mono">${pos.quantity} @ ${pos.average_price.toFixed(2)}</span>
          </div>
          <div class="row-right mono">
            <span class="row-sym ${pnlClass}">${fmtSignedMoney(pos.unrealized_pnl, currency)}</span>
            <span class="row-sub">${fmtMoney(pos.market_value, currency)}</span>
          </div>
        `;
        mainBtn.addEventListener("click", () => {
          if (state.splitMode) {
            ensureSplitPane(pos.symbol);
          }
          if (!state.sim || state.sim.symbol !== pos.symbol) {
            loadSymbol(pos.symbol);
          }
        });

        const sellBtn = document.createElement("button");
        sellBtn.type = "button";
        sellBtn.className = "skeu-btn btn-sell pos-sell-btn";
        sellBtn.textContent = "Sell";
        sellBtn.addEventListener("click", (e) => {
          e.stopPropagation();
          sellSymbolAll(pos.symbol);
        });

        card.appendChild(mainBtn);
        card.appendChild(sellBtn);
        els.positionsPanel.appendChild(card);
      }
    }

    // Trades list (most recent first)
    els.tradesPanel.innerHTML = "";
    if (!pf.trades.length) {
      const p = document.createElement("p");
      p.className = "blotter-empty";
      p.textContent = "No trades recorded yet.";
      els.tradesPanel.appendChild(p);
    } else {
      const rev = [...pf.trades].reverse();
      for (const t of rev) {
        const row = document.createElement("div");
        row.className = "blotter-row";
        const isBuy = t.side === "BUY";
        const pnlHtml = !isBuy
          ? `<span class="row-sym ${t.realized_pnl > 0 ? "pos-up" : t.realized_pnl < 0 ? "pos-down" : ""}">${fmtSignedMoney(t.realized_pnl, currency)}</span>`
          : `<span class="row-sym">${fmtMoney(t.price * t.quantity, currency)}</span>`;
        row.innerHTML = `
          <div class="row-left">
            <span class="row-sym"><span class="side-tag ${isBuy ? "side-buy" : "side-sell"}">${isBuy ? "Buy" : "Sell"}</span>${t.symbol}</span>
            <span class="row-sub mono">${t.quantity} @ ${t.price.toFixed(2)}</span>
          </div>
          <div class="row-right mono">
            ${pnlHtml}
            <span class="row-sub">${(t.local_time || "").slice(5, 16)}</span>
          </div>
        `;
        els.tradesPanel.appendChild(row);
      }
    }

    chart.setData(state.bars, activeTradesForChart(), currency);
    if (state.splitMode) {
      updateSplitPanes();
    }
    renderOrderControls();
  }

  async function sellSymbolAll(symbol) {
    if (!state.sim || !state.sim.loaded) return;
    try {
      const res = await apiJson("/api/trade/sell", {
        method: "POST",
        body: JSON.stringify({ symbol }),
      });
      renderPortfolio(res.portfolio);
      showToast(`Sold ${res.trade.quantity} ${res.trade.symbol}`);
    } catch (err) {
      showToast(err.message, true);
    }
  }

  // --- Split Multi-Chart View ---
  function barsUntil(allBars, cutoffTs) {
    if (!allBars || !allBars.length) return [];
    let lo = 0;
    let hi = allBars.length;
    while (lo < hi) {
      const mid = (lo + hi) >> 1;
      if (allBars[mid].timestamp <= cutoffTs) lo = mid + 1;
      else hi = mid;
    }
    return allBars.slice(0, lo);
  }

  function updateSplitPanes() {
    const cutoff = state.sim && state.sim.current_time ? state.sim.current_time : 0;
    const activeSym = state.sim && state.sim.symbol;
    els.splitGrid.classList.toggle("single-col", state.panes.length <= 1);

    for (const pane of state.panes) {
      const isPrimary = pane.symbol === activeSym;
      pane.el.classList.toggle("active", isPrimary);
      const vis = isPrimary && state.bars.length ? state.bars : barsUntil(pane.allBars, cutoff);
      const trades = state.portfolio
        ? state.portfolio.trades.filter((t) => t.symbol === pane.symbol)
        : [];
      pane.chart.setData(vis, trades, pane.currency);

      const last = vis.length ? vis[vis.length - 1] : null;
      pane.priceEl.textContent = last ? fmtMoney(last.close, pane.currency) : "—";

      const pos = state.portfolio
        ? state.portfolio.positions.find((p) => p.symbol === pane.symbol)
        : null;
      if (pos && pos.quantity > 0) {
        pane.sellBtn.hidden = false;
        pane.sellBtn.textContent = `Sell ${pos.quantity}`;
        const pnl = last ? (last.close - pos.average_price) * pos.quantity : pos.unrealized_pnl;
        pane.pnlEl.hidden = false;
        pane.pnlEl.textContent = fmtSignedMoney(pnl, pane.currency);
        pane.pnlEl.classList.toggle("pos-up", pnl > 0);
        pane.pnlEl.classList.toggle("pos-down", pnl < 0);
      } else {
        pane.sellBtn.hidden = true;
        pane.pnlEl.hidden = true;
      }
    }
  }

  async function ensureSplitPane(symbol) {
    const sym = symbol.trim().toUpperCase();
    if (!sym) return;
    if (state.panes.some((p) => p.symbol === sym)) {
      updateSplitPanes();
      return;
    }
    if (state.panes.length >= 6) {
      showToast("Maximum 6 split charts", true);
      return;
    }

    const el = document.createElement("div");
    el.className = "split-pane";

    const head = document.createElement("div");
    head.className = "pane-head";

    const symBtn = document.createElement("button");
    symBtn.type = "button";
    symBtn.className = "pane-sym";
    symBtn.textContent = sym;
    symBtn.addEventListener("click", () => {
      if (!state.sim || state.sim.symbol !== sym) loadSymbol(sym);
    });

    const priceEl = document.createElement("span");
    priceEl.className = "pane-price mono";
    priceEl.textContent = "…";

    const actions = document.createElement("div");
    actions.className = "pane-actions";

    const pnlEl = document.createElement("span");
    pnlEl.className = "pane-pnl mono";
    pnlEl.hidden = true;

    const sellBtn = document.createElement("button");
    sellBtn.type = "button";
    sellBtn.className = "skeu-btn btn-sell pane-sell-btn";
    sellBtn.textContent = "Sell";
    sellBtn.hidden = true;
    sellBtn.addEventListener("click", (e) => {
      e.stopPropagation();
      sellSymbolAll(sym);
    });

    const closeBtn = document.createElement("button");
    closeBtn.type = "button";
    closeBtn.className = "pane-close-btn";
    closeBtn.title = `Close ${sym}`;
    closeBtn.setAttribute("aria-label", `Close ${sym} chart`);
    closeBtn.textContent = "×";
    closeBtn.addEventListener("click", (e) => {
      e.stopPropagation();
      removeSplitPane(sym);
    });

    // Double-click pane header to expand into full single-chart view
    head.title = "Double-click to expand";
    head.addEventListener("dblclick", (e) => {
      if (e.target.closest("button")) return;
      setSplitMode(false);
      if (!state.sim || state.sim.symbol !== sym) {
        loadSymbol(sym);
      }
    });

    actions.appendChild(pnlEl);
    actions.appendChild(sellBtn);
    actions.appendChild(closeBtn);
    head.appendChild(symBtn);
    head.appendChild(priceEl);
    head.appendChild(actions);

    const canvasWrap = document.createElement("div");
    canvasWrap.className = "pane-canvas-wrap";
    const canvas = document.createElement("canvas");
    canvasWrap.appendChild(canvas);

    el.appendChild(head);
    el.appendChild(canvasWrap);
    els.splitGrid.appendChild(el);

    const paneChart = new window.CandleChart(canvas);
    const pane = {
      symbol: sym,
      allBars: [],
      currency: "USD",
      chart: paneChart,
      el,
      priceEl,
      pnlEl,
      sellBtn,
    };
    state.panes.push(pane);
    updateSplitPanes();

    try {
      const iv = els.intervalSelect.value;
      const rg = els.rangeSelect.value;
      pane.key = `${iv}|${rg}`;
      const data = await apiJson(
        `/api/quote?symbol=${encodeURIComponent(sym)}&interval=${encodeURIComponent(iv)}&range=${encodeURIComponent(rg)}`
      );
      pane.allBars = data.bars || [];
      pane.currency = (data.meta && data.meta.currency) || "USD";
      updateSplitPanes();
    } catch {
      priceEl.textContent = "Err";
    }
  }

  async function refreshSplitPaneData(pane) {
    const iv = els.intervalSelect.value;
    const rg = els.rangeSelect.value;
    const nextKey = `${iv}|${rg}`;
    if (pane.key === nextKey) return;
    pane.key = nextKey;
    pane.allBars = [];
    pane.priceEl.textContent = "…";
    try {
      const data = await apiJson(
        `/api/quote?symbol=${encodeURIComponent(pane.symbol)}&interval=${encodeURIComponent(iv)}&range=${encodeURIComponent(rg)}`
      );
      if (pane.key !== nextKey) return;
      pane.allBars = data.bars || [];
      pane.currency = (data.meta && data.meta.currency) || "USD";
      pane.chart.resetView();
      updateSplitPanes();
    } catch {
      if (pane.key === nextKey) pane.priceEl.textContent = "Err";
    }
  }

  function refreshAllSplitPanes() {
    for (const pane of state.panes) {
      refreshSplitPaneData(pane);
    }
  }

  function removeSplitPane(sym) {
    const idx = state.panes.findIndex((p) => p.symbol === sym);
    if (idx === -1) return;
    const [pane] = state.panes.splice(idx, 1);
    pane.chart.resizeObserver.disconnect();
    pane.el.remove();
    if (!state.panes.length) {
      setSplitMode(false);
    } else {
      updateSplitPanes();
    }
  }

  function setSplitMode(enabled) {
    state.splitMode = enabled;
    document.body.classList.toggle("is-split", enabled);
    els.splitGrid.hidden = !enabled;
    els.btnSplit.setAttribute("aria-pressed", String(enabled));
    els.btnSplit.textContent = enabled ? "Single" : "Split";

    if (enabled) {
      const seeds = new Set();
      if (state.sim && state.sim.symbol) seeds.add(state.sim.symbol);
      if (state.portfolio) {
        for (const p of state.portfolio.positions) seeds.add(p.symbol);
      }
      if (!seeds.size) {
        seeds.add("AAPL");
        seeds.add("NVDA");
      }
      for (const s of [...seeds].slice(0, 6)) {
        ensureSplitPane(s);
      }
      updateSplitPanes();
    }
  }

  els.btnSplit.addEventListener("click", () => {
    setSplitMode(!state.splitMode);
  });

  async function refreshChart() {
    if (!state.sim || !state.sim.loaded) return;
    try {
      const data = await apiJson("/api/chart");
      state.meta = data.meta;
      state.bars = data.bars || [];
      syncPickersFromSim(state.sim, state.bars);
      chart.setData(state.bars, activeTradesForChart(), data.meta.currency);
      renderSimState(state.sim);
    } catch {
      // Ignore transient chart fetch errors during state transitions
    }
  }

  function syncPickersFromSim(sim, bars) {
    if (!sim || !sim.loaded) return;
    const spanDays = (sim.range_end - sim.range_start) / 86400;
    if (spanDays > 10) {
      els.rangeSelect.value = "1mo";
    } else if (spanDays > 2) {
      els.rangeSelect.value = "5d";
    } else {
      els.rangeSelect.value = "1d";
    }
    if (bars && bars.length >= 2) {
      let minStep = Infinity;
      for (let i = 1; i < Math.min(bars.length, 30); i++) {
        const d = bars[i].timestamp - bars[i - 1].timestamp;
        if (d > 0 && d < minStep) minStep = d;
      }
      if (minStep >= 900) els.intervalSelect.value = "15m";
      else if (minStep >= 300) els.intervalSelect.value = "5m";
      else if (Number.isFinite(minStep)) els.intervalSelect.value = "1m";
    }
  }

  async function refreshPortfolio() {
    try {
      const pf = await apiJson("/api/portfolio");
      renderPortfolio(pf);
    } catch {
      // Ignore initial load error
    }
  }

  async function loadSymbol(symbol) {
    const clean = symbol.trim().toUpperCase();
    if (!clean) return;
    closeAllSearches();
    els.searchInput.value = clean;
    els.heroSearchInput.value = clean;
    const keepPaused = state.sim && state.sim.loaded ? state.sim.paused : true;
    const prevTime = state.sim && state.sim.loaded && !state.sim.paused ? state.sim.current_time : null;
    try {
      const payload = {
        symbol: clean,
        interval: els.intervalSelect.value,
        range: els.rangeSelect.value,
        paused: keepPaused,
      };
      if (prevTime != null) {
        payload.start_timestamp = prevTime;
      }
      const sim = await apiJson("/api/sim/load", {
        method: "POST",
        body: JSON.stringify(payload),
      });
      renderSimState(sim);
      chart.resetView();
      if (state.splitMode) {
        await ensureSplitPane(sim.symbol);
      }
      await Promise.all([refreshChart(), refreshPortfolio()]);
      showToast(`Loaded ${sim.symbol}`);
    } catch (err) {
      showToast(err.message, true);
    }
  }

  const searchControllers = [];

  function closeAllSearches() {
    for (const c of searchControllers) c.close();
  }

  function bindSearch(inputEl, resultsEl) {
    let matches = [];
    let activeIdx = -1;
    let timer = null;

    function close() {
      resultsEl.hidden = true;
      resultsEl.innerHTML = "";
      matches = [];
      activeIdx = -1;
    }

    function highlight(idx) {
      const items = resultsEl.querySelectorAll(".search-item");
      items.forEach((el, i) => el.classList.toggle("active", i === idx));
      activeIdx = idx;
    }

    function render(quotes) {
      matches = quotes || [];
      activeIdx = -1;
      resultsEl.innerHTML = "";
      if (!matches.length) {
        resultsEl.hidden = true;
        return;
      }
      matches.forEach((q) => {
        const btn = document.createElement("button");
        btn.type = "button";
        btn.className = "search-item";
        btn.setAttribute("role", "option");
        const name = q.shortname || q.longname || "";
        const exch = q.exch_disp || q.exchange || "";
        btn.innerHTML = `
          <div class="search-item-main">
            <span class="search-item-sym">${q.symbol}</span>
            <span class="search-item-name">${name}</span>
          </div>
          <span class="search-item-exch">${exch}</span>
        `;
        btn.addEventListener("click", () => loadSymbol(q.symbol));
        resultsEl.appendChild(btn);
      });
      resultsEl.hidden = false;
    }

    inputEl.addEventListener("input", () => {
      const q = inputEl.value.trim();
      clearTimeout(timer);
      if (!q) {
        close();
        return;
      }
      timer = setTimeout(async () => {
        try {
          const res = await apiJson(`/api/search?q=${encodeURIComponent(q)}`);
          render(res.quotes);
        } catch {
          close();
        }
      }, 220);
    });

    inputEl.addEventListener("keydown", (e) => {
      if (e.key === "ArrowDown" && matches.length) {
        e.preventDefault();
        highlight((activeIdx + 1) % matches.length);
      } else if (e.key === "ArrowUp" && matches.length) {
        e.preventDefault();
        highlight(activeIdx <= 0 ? matches.length - 1 : activeIdx - 1);
      } else if (e.key === "Enter") {
        e.preventDefault();
        if (activeIdx >= 0 && matches[activeIdx]) {
          loadSymbol(matches[activeIdx].symbol);
        } else if (inputEl.value.trim()) {
          loadSymbol(inputEl.value.trim());
        }
      } else if (e.key === "Escape") {
        close();
      }
    });

    searchControllers.push({ close });
  }

  bindSearch(els.searchInput, els.searchResults);
  bindSearch(els.heroSearchInput, els.heroSearchResults);

  document.addEventListener("click", (e) => {
    if (!e.target.closest(".search-shell")) {
      closeAllSearches();
    }
  });

  // Quick sample buttons
  document.querySelectorAll("[data-quick-symbol]").forEach((btn) => {
    btn.addEventListener("click", () => loadSymbol(btn.dataset.quickSymbol));
  });

  // Reload chart on interval / range change
  els.intervalSelect.addEventListener("change", () => {
    if (state.splitMode) refreshAllSplitPanes();
    if (state.sim && state.sim.symbol) loadSymbol(state.sim.symbol);
  });
  els.rangeSelect.addEventListener("change", () => {
    if (state.splitMode) refreshAllSplitPanes();
    if (state.sim && state.sim.symbol) loadSymbol(state.sim.symbol);
  });

  // Order ticket
  els.qtyDec.addEventListener("click", () => {
    els.qtyInput.value = String(Math.max(1, getQty() - 1));
    renderOrderControls();
  });
  els.qtyInc.addEventListener("click", () => {
    els.qtyInput.value = String(getQty() + 1);
    renderOrderControls();
  });
  els.qtyInput.addEventListener("input", renderOrderControls);

  els.btnBuy.addEventListener("click", async () => {
    if (!state.sim || !state.sim.loaded) return;
    const qty = getQty();
    try {
      const res = await apiJson("/api/trade/buy", {
        method: "POST",
        body: JSON.stringify({ quantity: qty }),
      });
      renderPortfolio(res.portfolio);
      showToast(`Bought ${qty} ${res.trade.symbol}`);
    } catch (err) {
      showToast(err.message, true);
    }
  });

  els.btnSell.addEventListener("click", async () => {
    if (!state.sim || !state.sim.loaded) return;
    const qty = getQty();
    try {
      const res = await apiJson("/api/trade/sell", {
        method: "POST",
        body: JSON.stringify({ quantity: qty }),
      });
      renderPortfolio(res.portfolio);
      showToast(`Sold ${qty} ${res.trade.symbol}`);
    } catch (err) {
      showToast(err.message, true);
    }
  });

  els.btnSellAll.addEventListener("click", async () => {
    if (!state.sim || !state.sim.loaded) return;
    try {
      const res = await apiJson("/api/trade/sell", {
        method: "POST",
        body: JSON.stringify({}),
      });
      renderPortfolio(res.portfolio);
      showToast(`Sold ${res.trade.quantity} ${res.trade.symbol}`);
    } catch (err) {
      showToast(err.message, true);
    }
  });

  // Blotter tab switch
  document.querySelectorAll('input[name="blotter-tab"]').forEach((radio) => {
    radio.addEventListener("change", () => {
      state.activeTab = radio.value;
      const showPos = radio.value === "positions";
      els.positionsPanel.hidden = !showPos;
      els.tradesPanel.hidden = showPos;
      document.querySelector('label[for="tab-positions"]').setAttribute("aria-selected", String(showPos));
      document.querySelector('label[for="tab-trades"]').setAttribute("aria-selected", String(!showPos));
    });
  });

  // Reset dialog
  els.btnOpenReset.addEventListener("click", () => {
    els.resetDialog.showModal();
  });
  els.btnCancelReset.addEventListener("click", () => {
    els.resetDialog.close();
  });
  els.btnConfirmReset.addEventListener("click", async () => {
    const cash = Number(els.resetCashInput.value);
    try {
      const pf = await apiJson("/api/portfolio/reset", {
        method: "POST",
        body: JSON.stringify({ cash: Number.isFinite(cash) && cash >= 0 ? cash : 100000 }),
      });
      els.resetDialog.close();
      renderPortfolio(pf);
      showToast("Portfolio reset");
    } catch (err) {
      showToast(err.message, true);
    }
  });

  // Replay transport
  async function togglePlay() {
    if (!state.sim || !state.sim.loaded) return;
    const endpoint = state.sim.paused ? "/api/sim/play" : "/api/sim/pause";
    try {
      const sim = await apiJson(endpoint, { method: "POST" });
      renderSimState(sim);
    } catch (err) {
      showToast(err.message, true);
    }
  }

  els.btnPlay.addEventListener("click", togglePlay);

  document.querySelectorAll("[data-step]").forEach((btn) => {
    btn.addEventListener("click", async () => {
      const minutes = Number(btn.dataset.step);
      try {
        const sim = await apiJson("/api/sim/step", {
          method: "POST",
          body: JSON.stringify({ minutes }),
        });
        renderSimState(sim);
        await Promise.all([refreshChart(), refreshPortfolio()]);
      } catch (err) {
        showToast(err.message, true);
      }
    });
  });

  document.querySelectorAll('input[name="speed"]').forEach((radio) => {
    radio.addEventListener("change", async () => {
      try {
        const sim = await apiJson("/api/sim/speed", {
          method: "POST",
          body: JSON.stringify({ tick_ms: Number(radio.value) }),
        });
        renderSimState(sim);
      } catch (err) {
        showToast(err.message, true);
      }
    });
  });

  els.scrubber.addEventListener("pointerdown", () => {
    state.scrubbing = true;
  });
  els.scrubber.addEventListener("change", async () => {
    const ts = Number(els.scrubber.value);
    state.scrubbing = false;
    try {
      const sim = await apiJson("/api/sim/time", {
        method: "POST",
        body: JSON.stringify({ timestamp: ts }),
      });
      renderSimState(sim);
      await Promise.all([refreshChart(), refreshPortfolio()]);
    } catch (err) {
      showToast(err.message, true);
    }
  });

  // Space bar to toggle Play/Pause when not typing
  document.addEventListener("keydown", (e) => {
    if (e.code === "Space" && !e.target.closest("input, textarea, select, button, dialog")) {
      e.preventDefault();
      togglePlay();
    }
  });

  // Server-Sent Events
  function connectStream() {
    if (state.es) state.es.close();
    const es = new EventSource("/api/sim/stream");
    state.es = es;

    es.onopen = () => {
      els.connDot.classList.add("live");
      els.connDot.title = "Connected";
    };
    es.onerror = () => {
      els.connDot.classList.remove("live");
      els.connDot.title = "Reconnecting";
    };

    es.addEventListener("state", (e) => {
      const sim = JSON.parse(e.data);
      const changedSymbol = !state.sim || state.sim.symbol !== sim.symbol;
      renderSimState(sim);
      if (sim.loaded && (changedSymbol || state.bars.length !== sim.visible_bars)) {
        refreshChart();
        refreshPortfolio();
      }
    });

    es.addEventListener("tick", (e) => {
      const sim = JSON.parse(e.data);
      renderSimState(sim);
      if (sim.loaded) {
        if (sim.latest_bar) {
          const last = state.bars[state.bars.length - 1];
          if (!last || last.timestamp < sim.latest_bar.timestamp) {
            state.bars.push(sim.latest_bar);
            chart.setData(state.bars, activeTradesForChart(), sim.currency);
          } else if (last.timestamp === sim.latest_bar.timestamp) {
            state.bars[state.bars.length - 1] = sim.latest_bar;
            chart.setData(state.bars, activeTradesForChart(), sim.currency);
          }
        }
        refreshPortfolio();
      }
    });

    es.addEventListener("portfolio", (e) => {
      const pf = JSON.parse(e.data);
      renderPortfolio(pf);
    });
  }

  // Initial hydrate
  async function boot() {
    connectStream();
    try {
      const sim = await apiJson("/api/sim/state");
      renderSimState(sim);
      if (sim.loaded) {
        await refreshChart();
        if (state.splitMode) refreshAllSplitPanes();
      } else {
        els.heroSearchInput.focus();
      }
    } catch {
      els.heroSearchInput.focus();
    }
    await refreshPortfolio();
  }

  boot();
})();
