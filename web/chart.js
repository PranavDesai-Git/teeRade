// DPR-aware candlestick + volume canvas chart for teeRade

class CandleChart {
  constructor(canvas, { onHover } = {}) {
    this.canvas = canvas;
    this.ctx = canvas.getContext("2d");
    this.onHover = onHover || (() => {});
    this.bars = [];
    this.trades = [];
    this.currency = "USD";
    this.hoverIndex = -1;
    this.layout = null;

    // Zoom & pan state
    this.viewCount = null; // null = auto-fit default
    this.endOffset = 0;    // 0 = pinned to latest bar
    this.dragging = false;
    this.dragStartX = 0;
    this.dragStartOffset = 0;

    this.colors = {
      bg: "#f3f5f7",
      grid: "#e2e7ec",
      axisText: "#596570",
      up: "#1b7a5c",
      down: "#c03a2e",
      volUp: "rgba(27, 122, 92, 0.24)",
      volDown: "rgba(192, 58, 46, 0.24)",
      crosshair: "rgba(24, 32, 38, 0.28)",
      priceLine: "#2b5b84",
      ink: "#182026",
      tagText: "#ffffff",
    };

    this.resizeObserver = new ResizeObserver(() => this.resize());
    this.resizeObserver.observe(canvas.parentElement);

    canvas.addEventListener("pointermove", (e) => this.handlePointerMove(e));
    canvas.addEventListener("pointerleave", () => {
      if (this.dragging) {
        this.dragging = false;
        canvas.style.cursor = "crosshair";
      }
      if (this.hoverIndex !== -1) {
        this.hoverIndex = -1;
        this.draw();
        this.onHover(this.bars.length ? this.bars[this.bars.length - 1] : null);
      }
    });

    canvas.addEventListener("pointerdown", (e) => {
      if (!this.bars.length || e.button !== 0) return;
      this.dragging = true;
      this.dragStartX = e.clientX;
      this.dragStartOffset = this.endOffset;
      canvas.setPointerCapture(e.pointerId);
      canvas.style.cursor = "grabbing";
    });

    canvas.addEventListener("pointerup", (e) => {
      if (!this.dragging) return;
      this.dragging = false;
      canvas.releasePointerCapture(e.pointerId);
      canvas.style.cursor = "crosshair";
    });

    canvas.addEventListener("wheel", (e) => this.handleWheel(e), { passive: false });
    canvas.addEventListener("dblclick", () => this.resetView());
  }

  defaultViewCount() {
    return Math.max(24, Math.floor(((this.width || 600) - 76) / 10));
  }

  zoomBy(factor, anchorRatio = 1) {
    if (!this.bars.length) return;
    const minCount = 12;
    const maxCount = Math.max(minCount, this.bars.length);
    const curCount = this.viewCount != null ? this.viewCount : Math.min(this.defaultViewCount(), maxCount);
    const nextCount = Math.max(minCount, Math.min(maxCount, Math.round(curCount * factor)));
    if (nextCount === curCount) return;

    const delta = nextCount - curCount;
    const nextOffset = this.endOffset + Math.round(-delta * (1 - anchorRatio));
    this.viewCount = nextCount;
    this.endOffset = Math.max(0, Math.min(Math.max(0, this.bars.length - nextCount), nextOffset));
    this.draw();
  }

  resetView() {
    this.viewCount = null;
    this.endOffset = 0;
    this.draw();
  }

  handleWheel(e) {
    if (!this.bars.length) return;
    e.preventDefault();
    const rect = this.canvas.getBoundingClientRect();
    const x = e.clientX - rect.left;
    const plotW = this.layout ? this.layout.plotW : rect.width;
    const padLeft = this.layout ? this.layout.padLeft : 10;
    const anchor = Math.max(0, Math.min(1, (x - padLeft) / Math.max(1, plotW)));
    const factor = e.deltaY < 0 ? 0.82 : 1.22;
    this.zoomBy(factor, anchor);
  }

  setData(bars, trades, currency) {
    this.bars = bars || [];
    this.trades = trades || [];
    if (currency) this.currency = currency;
    if (this.viewCount != null && this.bars.length > 0) {
      this.endOffset = Math.max(0, Math.min(Math.max(0, this.bars.length - this.viewCount), this.endOffset));
    }
    if (this.hoverIndex >= this.bars.length) this.hoverIndex = -1;
    this.draw();
    if (this.hoverIndex === -1 && this.bars.length) {
      this.onHover(this.bars[this.bars.length - 1]);
    }
  }

  resize() {
    const parent = this.canvas.parentElement;
    if (!parent) return;
    const rect = parent.getBoundingClientRect();
    const dpr = window.devicePixelRatio || 1;
    const w = Math.max(1, Math.floor(rect.width));
    const h = Math.max(1, Math.floor(rect.height));
    if (this.canvas.width !== w * dpr || this.canvas.height !== h * dpr) {
      this.canvas.width = w * dpr;
      this.canvas.height = h * dpr;
      this.canvas.style.width = `${w}px`;
      this.canvas.style.height = `${h}px`;
    }
    this.width = w;
    this.height = h;
    this.dpr = dpr;
    this.draw();
  }

  getVisibleRange() {
    if (!this.bars.length) return { start: 0, end: 0 };
    const defaultCount = this.defaultViewCount();
    const count = Math.min(
      this.bars.length,
      Math.max(12, this.viewCount != null ? this.viewCount : defaultCount)
    );
    const maxOffset = Math.max(0, this.bars.length - count);
    const offset = Math.max(0, Math.min(maxOffset, this.endOffset));
    const end = this.bars.length - offset;
    const start = Math.max(0, end - count);
    return { start, end };
  }

  getVisibleSlice() {
    const { start, end } = this.getVisibleRange();
    return this.bars.slice(start, end);
  }

  handlePointerMove(e) {
    const rect = this.canvas.getBoundingClientRect();
    const x = e.clientX - rect.left;
    const y = e.clientY - rect.top;
    if (!this.layout || !this.bars.length) return;

    if (this.dragging) {
      const dx = e.clientX - this.dragStartX;
      const barsMoved = Math.round(dx / Math.max(1, this.layout.step));
      const { start, end } = this.getVisibleRange();
      const count = Math.max(1, end - start);
      const maxOffset = Math.max(0, this.bars.length - count);
      const nextOffset = Math.max(0, Math.min(maxOffset, this.dragStartOffset + barsMoved));
      if (nextOffset !== this.endOffset) {
        this.endOffset = nextOffset;
        this.draw();
      }
      return;
    }

    const { padLeft, plotW, slice, sliceStart, step } = this.layout;
    if (x < padLeft || x > padLeft + plotW || y < 0 || y > this.height) {
      if (this.hoverIndex !== -1) {
        this.hoverIndex = -1;
        this.draw();
        this.onHover(this.bars[this.bars.length - 1]);
      }
      return;
    }
    const idx = Math.max(0, Math.min(slice.length - 1, Math.floor((x - padLeft) / step)));
    const globalIdx = sliceStart + idx;
    if (globalIdx !== this.hoverIndex) {
      this.hoverIndex = globalIdx;
      this.draw();
      this.onHover(this.bars[globalIdx]);
    }
  }

  formatPrice(val) {
    if (!Number.isFinite(val)) return "—";
    return val.toFixed(val >= 100 ? 2 : val >= 1 ? 2 : 4);
  }

  draw() {
    const ctx = this.ctx;
    const w = this.width;
    const h = this.height;
    const dpr = this.dpr || 1;
    if (!w || !h) return;

    ctx.save();
    ctx.scale(dpr, dpr);
    ctx.fillStyle = this.colors.bg;
    ctx.fillRect(0, 0, w, h);

    const { start: sliceStart, end: sliceEnd } = this.getVisibleRange();
    const slice = this.bars.slice(sliceStart, sliceEnd);
    if (!slice.length) {
      this.layout = null;
      ctx.restore();
      return;
    }

    const padLeft = 10;
    const padRight = 68;
    const padTop = 14;
    const padBottom = 26;
    const plotW = Math.max(40, w - padLeft - padRight);
    const plotH = Math.max(60, h - padTop - padBottom);
    const priceH = plotH * 0.8;
    const volTop = padTop + priceH + 8;
    const volH = Math.max(16, plotH - priceH - 8);

    let minP = Infinity;
    let maxP = -Infinity;
    let maxVol = 0;
    for (const b of slice) {
      if (b.low < minP) minP = b.low;
      if (b.high > maxP) maxP = b.high;
      if (b.volume > maxVol) maxVol = b.volume;
    }
    const span = maxP - minP || Math.max(1, maxP * 0.01);
    minP -= span * 0.08;
    maxP += span * 0.08;
    const priceToY = (p) => padTop + (1 - (p - minP) / (maxP - minP)) * priceH;

    const step = plotW / Math.max(slice.length, 1);
    const bodyW = Math.max(2, Math.min(18, step * 0.64));
    this.layout = { padLeft, padRight, padTop, plotW, plotH, priceH, slice, sliceStart, step, minP, maxP };

    // Horizontal grid & price axis ticks
    ctx.font = '500 11px "IBM Plex Mono", ui-monospace, monospace';
    ctx.textBaseline = "middle";
    const gridCount = Math.max(3, Math.min(6, Math.floor(priceH / 54)));
    for (let i = 0; i <= gridCount; i++) {
      const ratio = i / gridCount;
      const p = maxP - ratio * (maxP - minP);
      const y = Math.round(padTop + ratio * priceH) + 0.5;
      ctx.strokeStyle = this.colors.grid;
      ctx.lineWidth = 1;
      ctx.beginPath();
      ctx.moveTo(padLeft, y);
      ctx.lineTo(padLeft + plotW, y);
      ctx.stroke();

      ctx.fillStyle = this.colors.axisText;
      ctx.textAlign = "left";
      ctx.fillText(this.formatPrice(p), padLeft + plotW + 8, y);
    }

    // Candles and volume
    for (let i = 0; i < slice.length; i++) {
      const b = slice[i];
      const cx = padLeft + i * step + step * 0.5;
      const isUp = b.close >= b.open;
      const color = isUp ? this.colors.up : this.colors.down;

      // Volume bar
      if (maxVol > 0 && b.volume > 0) {
        const vh = (b.volume / maxVol) * volH;
        ctx.fillStyle = isUp ? this.colors.volUp : this.colors.volDown;
        ctx.fillRect(cx - bodyW / 2, volTop + volH - vh, bodyW, vh);
      }

      // Wick
      const yHigh = priceToY(b.high);
      const yLow = priceToY(b.low);
      ctx.strokeStyle = color;
      ctx.lineWidth = 1.25;
      ctx.beginPath();
      ctx.moveTo(Math.round(cx) + 0.5, yHigh);
      ctx.lineTo(Math.round(cx) + 0.5, yLow);
      ctx.stroke();

      // Body
      const yOpen = priceToY(b.open);
      const yClose = priceToY(b.close);
      const top = Math.min(yOpen, yClose);
      const bh = Math.max(1.5, Math.abs(yClose - yOpen));
      ctx.fillStyle = color;
      ctx.fillRect(cx - bodyW / 2, top, bodyW, bh);
    }

    // Trade fill markers on visible bars
    if (this.trades.length && slice.length) {
      const tsToIndex = new Map();
      for (let i = 0; i < slice.length; i++) {
        tsToIndex.set(slice[i].timestamp, i);
      }
      for (const t of this.trades) {
        let idx = tsToIndex.get(t.timestamp);
        if (idx === undefined) {
          // Find nearest preceding bar in slice
          for (let i = slice.length - 1; i >= 0; i--) {
            if (slice[i].timestamp <= t.timestamp) {
              idx = i;
              break;
            }
          }
        }
        if (idx === undefined || t.timestamp < slice[0].timestamp) continue;
        const cx = padLeft + idx * step + step * 0.5;
        const isBuy = t.side === "BUY";
        const anchorY = isBuy ? priceToY(slice[idx].low) + 10 : priceToY(slice[idx].high) - 10;
        const dir = isBuy ? -1 : 1;

        ctx.fillStyle = isBuy ? this.colors.up : this.colors.down;
        ctx.beginPath();
        ctx.moveTo(cx, anchorY + dir * 6);
        ctx.lineTo(cx - 5, anchorY - dir * 3);
        ctx.lineTo(cx + 5, anchorY - dir * 3);
        ctx.closePath();
        ctx.fill();
      }
    }

    // Last price horizontal dashed line + tag
    const last = slice[slice.length - 1];
    const lastY = Math.round(priceToY(last.close)) + 0.5;
    ctx.save();
    ctx.strokeStyle = this.colors.priceLine;
    ctx.setLineDash([4, 4]);
    ctx.lineWidth = 1;
    ctx.beginPath();
    ctx.moveTo(padLeft, lastY);
    ctx.lineTo(padLeft + plotW, lastY);
    ctx.stroke();
    ctx.restore();

    const tagX = padLeft + plotW + 2;
    const tagW = padRight - 6;
    const tagH = 18;
    ctx.fillStyle = this.colors.priceLine;
    ctx.beginPath();
    ctx.roundRect(tagX, lastY - tagH / 2, tagW, tagH, 4);
    ctx.fill();
    ctx.fillStyle = this.colors.tagText;
    ctx.textAlign = "center";
    ctx.fillText(this.formatPrice(last.close), tagX + tagW / 2, lastY + 0.5);

    // Time axis ticks
    ctx.fillStyle = this.colors.axisText;
    ctx.textAlign = "center";
    ctx.textBaseline = "top";
    const labelCount = Math.max(3, Math.min(7, Math.floor(plotW / 110)));
    const stride = Math.max(1, Math.floor((slice.length - 1) / (labelCount - 1)));
    for (let i = 0; i < slice.length; i += stride) {
      const cx = padLeft + i * step + step * 0.5;
      const raw = slice[i].local_time || "";
      const timeLabel = raw.length >= 16 ? raw.slice(11, 16) : raw;
      ctx.fillText(timeLabel, cx, padTop + plotH + 8);
    }

    // Crosshair on hover
    if (this.hoverIndex >= 0) {
      const localIdx = this.hoverIndex - sliceStart;
      if (localIdx >= 0 && localIdx < slice.length) {
        const b = slice[localIdx];
        const cx = Math.round(padLeft + localIdx * step + step * 0.5) + 0.5;
        const cy = Math.round(priceToY(b.close)) + 0.5;
        ctx.save();
        ctx.strokeStyle = this.colors.crosshair;
        ctx.setLineDash([3, 3]);
        ctx.lineWidth = 1;
        ctx.beginPath();
        ctx.moveTo(cx, padTop);
        ctx.lineTo(cx, padTop + plotH);
        ctx.moveTo(padLeft, cy);
        ctx.lineTo(padLeft + plotW, cy);
        ctx.stroke();
        ctx.restore();
      }
    }

    ctx.restore();
  }
}

window.CandleChart = CandleChart;
