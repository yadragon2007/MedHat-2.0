"use client";

import { useEffect, useRef, useState } from "react";
import { Chart, LineController, LineElement, PointElement, LinearScale } from "chart.js";
import { io } from "socket.io-client";
import { createBeatDetector } from "./bpm";

Chart.register(LineController, LineElement, PointElement, LinearScale);

const CONFIG = {
  dataEvent: "data", // event the server emits with samples ({t, ecg, hr?} or an array of them)
  windowSeconds: 6, // history shown
  maxFps: 30, // redraw rate limit
  color: "#b03060",
};

// Demo-only ECG: same Gaussian-bump PQRST as the ESP32 (t, rr in seconds).
// The demo loop scales it to MedHat-like millivolts (baseline ~500 mV).
const gauss = (t, amp, c, w) => amp * Math.exp(-0.5 * ((t - c) / w) ** 2);
const demoEcg = (t, rr) => {
  const qt = 0.4 * Math.sqrt(rr);
  return (
    gauss(t, 0.15, 0.09, 0.022) + gauss(t, -0.1, 0.222, 0.008) +
    gauss(t, 1.2, 0.25, 0.01) + gauss(t, -0.25, 0.278, 0.009) +
    gauss(t, 0.3, 0.25 + 0.7 * qt, 0.1 * qt)
  );
};

// Live pot values from the ESP32 ("vitals" event). Ranges match Parameters.ino.
const VITALS = [
  { key: "temp", title: "Temperature", unit: "°C", min: 35, max: 42, decimals: 1 },
  { key: "pressure", title: "Blood pressure", unit: "mmHg", min: 60, max: 200, decimals: 0 },
  { key: "sweat", title: "Sweat", unit: "%", min: 0, max: 100, decimals: 0 },
];
const STALE_MS = 2000; // no "vitals" for this long -> values shown as stale

const cssVar = (name) =>
  getComputedStyle(document.documentElement).getPropertyValue(name).trim();

export default function EcgMonitor() {
  // Live data lives in refs, not React state, so 100+ samples per second
  // never trigger React re-renders.
  const canvasRef = useRef(null);
  const valueRef = useRef(null);
  const chartRef = useRef(null);
  const dataRef = useRef([]);
  const clockRef = useRef({ xNow: 0, t0: null, lastT: 0 });
  const pausedRef = useRef(false);
  const dirtyRef = useRef(false);
  const beatsRef = useRef(null); // R-peak detector -> BPM = 60 / RR (see bpm.js)

  const [paused, setPaused] = useState(false);
  const [status, setStatus] = useState({ state: "", text: "Connecting…" });
  const [theme, setTheme] = useState("light");
  const [vitals, setVitals] = useState(null); // {temp, pressure, sweat, at}
  const [stale, setStale] = useState(true);

  /* ---------- dark / light mode ---------- */
  useEffect(() => {
    try {
      const saved = localStorage.getItem("theme");
      // eslint-disable-next-line react-hooks/set-state-in-effect
      setTheme(saved || (matchMedia("(prefers-color-scheme: dark)").matches ? "dark" : "light"));
    } catch {
      /* localStorage not available */
    }
  }, []);

  useEffect(() => {
    document.documentElement.dataset.theme = theme;
    try {
      localStorage.setItem("theme", theme);
    } catch {
      /* ignore */
    }
    const chart = chartRef.current;
    if (!chart) return;
    const s = chart.options.scales;
    s.x.ticks.color = cssVar("--muted");
    s.x.border.color = cssVar("--line");
    s.y.ticks.color = cssVar("--muted");
    s.y.grid.color = cssVar("--grid");
    chart.update("none");
  }, [theme]);

  /* ---------- chart, socket.io (or ?demo), drawing loop ---------- */
  useEffect(() => {
    const clk = clockRef.current;
    const data = dataRef.current;
    const beats = createBeatDetector();
    beatsRef.current = beats;
    let lastSampleWall = 0; // performance.now() of the last ECG sample
    let shownBpm = "--";
    const showBpm = (text) => {
      if (text === shownBpm) return;
      shownBpm = text;
      if (valueRef.current) valueRef.current.textContent = text;
    };
    const chart = new Chart(canvasRef.current, {
      type: "line",
      data: {
        datasets: [
          { data, borderColor: CONFIG.color, backgroundColor: CONFIG.color,
            borderWidth: 2, pointRadius: 0, tension: 0, spanGaps: false },
        ],
      },
      options: {
        parsing: false,
        normalized: true,
        animation: false,
        maintainAspectRatio: false,
        scales: {
          x: {
            type: "linear",
            ticks: {
              maxTicksLimit: 6,
              color: cssVar("--muted"),
              callback: (v) => (v - clk.xNow).toFixed(0) + "s",
            },
            grid: { display: false },
            border: { color: cssVar("--line") },
          },
          y: {
            grace: "10%",
            ticks: { color: cssVar("--muted"), maxTicksLimit: 5 },
            grid: { color: cssVar("--grid") },
            border: { display: false },
          },
        },
      },
    });
    chartRef.current = chart;

    let socket, demoTimer, vitalsTimer, raf;
    let lastVitals = 0;

    // ~5 updates/s, so plain React state is fine here
    const onVitals = (v) => {
      if (!v || typeof v !== "object" || pausedRef.current) return;
      lastVitals = Date.now();
      setVitals({ temp: v.temp, pressure: v.pressure, sweat: v.sweat, at: lastVitals });
      setStale(false);
    };
    const staleTimer = setInterval(() => {
      if (Date.now() - lastVitals > STALE_MS) setStale(true);
    }, 500);
    let lastDraw = 0;

    const xFromSample = (s) => {
      if (typeof s.t === "number") {
        // ESP32 rebooted: its clock restarted from 0, so restart the graph too
        if (clk.t0 !== null && s.t < clk.lastT - 1000) {
          clk.t0 = null;
          clk.xNow = 0;
          data.length = 0;
        }
        clk.lastT = s.t;
        if (clk.t0 === null) clk.t0 = s.t;
        return (s.t - clk.t0) / 1000;
      }
      return performance.now() / 1000; // fallback: arrival time
    };

    const addSample = (s) => {
      if (!s || typeof s !== "object") return;
      const x = xFromSample(s);
      if (x > clk.xNow) clk.xNow = x;
      if (typeof s.ecg !== "number" || !isFinite(s.ecg)) return;
      data.push({ x, y: s.ecg });
      const tMs = typeof s.t === "number" ? s.t : performance.now();
      beats.add(tMs, s.ecg);
      lastSampleWall = performance.now();
      const bpm = beats.bpm(tMs);
      showBpm(bpm === null ? "--" : Math.round(bpm).toString());
      dirtyRef.current = true;
    };

    const onData = (msg) => {
      if (Array.isArray(msg)) msg.forEach(addSample);
      else addSample(msg);
    };

    const trimAndDraw = () => {
      const minX = clk.xNow - CONFIG.windowSeconds;
      let drop = 0;
      while (drop < data.length && data[drop].x < minX - 1) drop++;
      if (drop) data.splice(0, drop);
      chart.options.scales.x.min = minX;
      chart.options.scales.x.max = clk.xNow;
      chart.update("none");
    };

    const loop = (now) => {
      // no samples at all for a while (ESP off / disconnected): don't keep an old BPM up
      if (now - lastSampleWall > 4000) showBpm("--");
      if (dirtyRef.current && !pausedRef.current && now - lastDraw >= 1000 / CONFIG.maxFps) {
        lastDraw = now;
        dirtyRef.current = false;
        trimAndDraw();
      }
      raf = requestAnimationFrame(loop);
    };
    raf = requestAnimationFrame(loop);

    const params = new URLSearchParams(location.search);
    if (params.has("demo")) {
      // Demo mode: open the page with ?demo to test without an ESP
      // eslint-disable-next-line react-hooks/set-state-in-effect
      setStatus({ state: "on", text: "Demo ECG (no ESP)" });
      const start = performance.now();
      demoTimer = setInterval(() => {
        if (pausedRef.current) return;
        const t = performance.now() - start;
        onData({ t, ecg: 500 + 1000 * demoEcg((t / 1000) % (60 / 72), 60 / 72) });
      }, 8);
      vitalsTimer = setInterval(() => {
        const s = performance.now() / 1000;
        onVitals({
          temp: 37 + 0.6 * Math.sin(s / 7),
          pressure: 120 + 15 * Math.sin(s / 5),
          sweat: 30 + 20 * Math.sin(s / 9),
        });
      }, 200);
    } else {
      // Same origin: this page and the socket.io server are the same Next.js server.
      socket = io({ transports: ["websocket"], reconnectionDelayMax: 5000 });
      socket.on("connect", () => setStatus({ state: "on", text: "Live" }));
      socket.on("disconnect", () => setStatus({ state: "off", text: "Disconnected – retrying…" }));
      socket.on("connect_error", () => setStatus({ state: "off", text: "Disconnected – retrying…" }));
      socket.on(CONFIG.dataEvent, (msg) => {
        if (!pausedRef.current) onData(msg);
      });
      socket.on("vitals", onVitals);
    }

    return () => {
      cancelAnimationFrame(raf);
      clearInterval(demoTimer);
      clearInterval(vitalsTimer);
      clearInterval(staleTimer);
      if (socket) socket.disconnect();
      chart.destroy();
      chartRef.current = null;
    };
  }, []);

  /* ---------- buttons ---------- */
  const togglePause = () => {
    const next = !paused;
    pausedRef.current = next;
    setPaused(next);
    if (!next) dirtyRef.current = true;
  };

  const clearAll = () => {
    dataRef.current.length = 0;
    if (beatsRef.current) beatsRef.current.reset();
    if (valueRef.current) valueRef.current.textContent = "--";
    dirtyRef.current = true;
  };

  return (
    <>
      <header>
        <h1>MedHat ECG Monitor</h1>
        <div className="status" role="status" aria-live="polite">
          <span className={"dot " + status.state} />
          <span>{status.text}</span>
        </div>
        <div className="tools">
          <button type="button" onClick={() => setTheme((t) => (t === "dark" ? "light" : "dark"))}>
            {theme === "dark" ? "Light mode" : "Dark mode"}
          </button>
          <button type="button" onClick={togglePause}>{paused ? "Resume" : "Pause"}</button>
          <button type="button" onClick={clearAll}>Clear</button>
        </div>
      </header>

      <main>
        <section className="card wide">
          <div className="card-head">
            <div>
              <h2>ECG</h2>
              <p className="sub">Synthetic normal rhythm (MedHat ESP32). Educational simulation, not a medical device.</p>
            </div>
            <div className="value">
              <span ref={valueRef}>--</span>
              <small>bpm</small>
            </div>
          </div>
          <div className="chart-box">
            <canvas ref={canvasRef} />
          </div>
        </section>

        <div className="vitals">
          {VITALS.map((cfg) => {
            const v = vitals ? vitals[cfg.key] : undefined;
            const ok = typeof v === "number" && isFinite(v);
            const pct = ok ? Math.min(100, Math.max(0, ((v - cfg.min) / (cfg.max - cfg.min)) * 100)) : 0;
            return (
              <section key={cfg.key} className={"card vital" + (stale ? " stale" : "")}>
                <div className="card-head">
                  <h2>{cfg.title}</h2>
                  <div className="value">
                    <span>{ok ? v.toFixed(cfg.decimals) : "--"}</span>
                    <small>{cfg.unit}</small>
                  </div>
                </div>
                <div className="meter" aria-hidden="true">
                  <div className="meter-fill" style={{ width: pct + "%" }} />
                </div>
                <p className="sub range">
                  <span>{cfg.min}</span>
                  <span>{cfg.max} {cfg.unit}</span>
                </p>
              </section>
            );
          })}
        </div>
      </main>
    </>
  );
}
