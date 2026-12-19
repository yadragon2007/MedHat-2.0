"use client";

import { useEffect, useRef, useState } from "react";
import Link from "next/link";
import { Chart, LineController, LineElement, PointElement, LinearScale } from "chart.js";
import { io } from "socket.io-client";
import { createBeatDetector } from "./bpm";
import { MODES, MOBITZ_PACER, CHB_PACER, modeById, createDemoHeart } from "./modes";
import { RATE_RESPONSE, ALARM_LIMITS, activeAlarms } from "./rateResponse";
import SiteFooter from "./SiteFooter";

Chart.register(LineController, LineElement, PointElement, LinearScale);

const CONFIG = {
  dataEvent: "data", // event the server emits with samples ({t, ecg, hr?} or an array of them)
  maxFps: 30, // redraw rate limit
  color: "#b03060",
  yAxisWidth: 48, // same y axis width on both graphs, so their time axes line up
};

// ECG paper, like a real 12-lead printout:
//   speed 25 mm/s  -> 1 small square (1 mm) = 0.04 s, 1 large square (5 mm) = 0.20 s, 25 mm = 1 s
//   gain 10 mm/mV  -> 1 small square = 0.1 mV, 1 large square = 0.5 mV
// The scale is fixed: it never zooms to fit the signal. Squares are always square on screen:
// the graph height follows the width, and the time window is a whole number of seconds.
//
// Voltage: MedHat sends the ECG pin voltage in ESP32 millivolts (0..3300, "counts" below).
// The Human ESP32 draws its ECG at baseline ~825 mV (0.25 x 3.3 V) with the R peak ~1980 mV
// above it, P ~530 mV and T ~460 mV. But MedHat does not read the Human pin directly: it reads
// the summing node (Human GPIO25 -10k-+-10k- MedHat GPIO25, MedHatEspPins.md), and MedHat holds
// its DAC at 0 V while not pacing. So the node is HALF the Human voltage: baseline ~412 counts,
// R ~990 counts above it. (The old scale, 825 / 1500, put the baseline at -0.27 mV and drew
// every wave at half size.) With 750 counts = 1 mV: R ~1.3 mV, P ~0.35 mV, T ~0.3 mV.
// Change countsPerMv / baselineCounts here if the resistors or PACE_IDLE_DAC change.
const PAPER = {
  mmPerS: 25,
  mmPerMv: 10,
  countsPerMv: 750, // ESP32 mV at the ECG pin (summing node) for 1 mV on the paper
  baselineCounts: 412, // flat line (0 mV): Human baseline 825 mV, halved by the summing node
  minMv: -0.5, // fixed y range of the ECG graph: -0.5 .. +2.0 mV (25 mm, 5 large squares)
  maxMv: 2.0,
  targetPxPerMm: 8, // ~size of 1 mm on screen; the exact value is fitted to the width
  minWindowS: 2,
  maxWindowS: 10,
};
const ecgMv = (counts) => (counts - PAPER.baselineCounts) / PAPER.countsPerMv;

// Pacemaker pulse graph: only the pacing pulses MedHat fires ("pace" events AP / VP),
// one lane per chamber, on the same time axis and paper as the ECG. Y units are mm.
// Each pulse is drawn as one thin vertical line at its exact time (the real pulse is
// only 8 ms, under a quarter of a small square). Lane baselines sit on large-square
// lines (5 and 10 mm) and pulse tops on small-square lines (9 and 14 mm).
const PULSE = {
  lanes: [
    { ev: "AP", sense: "AS", label: "A", name: "Atrial pace", base: 10, color: "#2563a6" },
    { ev: "VP", sense: "VS", label: "V", name: "Ventricular pace", base: 5, color: "#d0661b" },
  ],
  // What MedHat SENSED (own P wave "AS", own QRS "VS"): a short grey tick below the lane,
  // so you can see where MedHat thinks each P and QRS is, next to its pulses.
  senseDepth: 2, // mm below the lane baseline
  senseColor: "#8a8a8a",
  height: 4, // pulse height: 4 mm (4 small squares)
  lineWidth: 2, // px
  mmTall: 15, // graph height: 15 mm (3 large squares)
  staleMs: 2500, // no "pacer" status for this long -> pacemaker shown as off
};

const cssVar = (name) =>
  getComputedStyle(document.documentElement).getPropertyValue(name).trim();

// Draws the ECG paper grid behind the traces. Lines are anchored to the window,
// so the time labels (whole seconds) fall on large-square lines.
// options: { xMinor, yMinor (data units of 1 mm), colors: {paper, minor, major} }
const paperGridPlugin = {
  id: "paperGrid",
  beforeDatasetsDraw(chart, _args, opts) {
    const { ctx, chartArea: a, scales } = chart;
    if (!a || !opts || !opts.colors) return;
    const { x, y } = scales;
    ctx.save();
    ctx.fillStyle = opts.colors.paper;
    ctx.fillRect(a.left, a.top, a.right - a.left, a.bottom - a.top);
    const lines = (major) => {
      ctx.beginPath();
      // vertical (time): every 1 mm from the left edge, every 5th is a large square
      const nx = Math.round((x.max - x.min) / opts.xMinor);
      for (let k = 0; k <= nx; k++) {
        if ((k % 5 === 0) !== major) continue;
        const px = Math.round(x.getPixelForValue(x.min + k * opts.xMinor)) + 0.5;
        ctx.moveTo(px, a.top);
        ctx.lineTo(px, a.bottom);
      }
      // horizontal (voltage): every 1 mm from the bottom, every 5th is a large square
      const ny = Math.round((y.max - y.min) / opts.yMinor);
      for (let k = 0; k <= ny; k++) {
        if ((k % 5 === 0) !== major) continue;
        const py = Math.round(y.getPixelForValue(y.min + k * opts.yMinor)) + 0.5;
        ctx.moveTo(a.left, py);
        ctx.lineTo(a.right, py);
      }
      ctx.strokeStyle = major ? opts.colors.major : opts.colors.minor;
      ctx.lineWidth = 1;
      ctx.stroke();
    };
    lines(false);
    lines(true);
    ctx.restore();
  },
};
Chart.register(paperGridPlugin);

const paperColors = () => ({
  paper: cssVar("--ecg-paper"),
  minor: cssVar("--ecg-minor"),
  major: cssVar("--ecg-major"),
});

// Plot width in px from the box's current CSS width (the y axis and padding don't
// change with width), so this is right even before Chart.js has resized the canvas.
const plotWidth = (chart) => {
  const a = chart.chartArea;
  if (!a) return 0;
  return chart.canvas.parentNode.clientWidth - (chart.width - (a.right - a.left));
};

// Size a chart's box so that 1 mm is the same number of pixels across and up.
// mmTall: graph height in mm.
const fitPaper = (chart, mmTall, windowS) => {
  const a = chart.chartArea;
  const box = chart.canvas.parentNode;
  if (!a || !box) return;
  const pxPerMm = plotWidth(chart) / (windowS * PAPER.mmPerS);
  const axesPx = chart.height - (a.bottom - a.top); // x axis labels under the plot
  const h = Math.round(mmTall * pxPerMm + axesPx) + "px";
  if (box.style.height !== h) {
    box.style.height = h;
    chart.resize();
  }
};

// Time window (whole seconds) that gives ~targetPxPerMm for this plot width
const windowFor = (chart) => {
  if (!chart.chartArea) return 6;
  const s = Math.round(plotWidth(chart) / (PAPER.targetPxPerMm * PAPER.mmPerS));
  return Math.min(PAPER.maxWindowS, Math.max(PAPER.minWindowS, s));
};

// Demo-only ECG (?demo): one generator per heart case, see modes.js.
// The demo loop scales it to the same counts the hardware sends (see PAPER).

// Live pot values from the ESP32 ("vitals" event). Ranges match Parameters.ino.
const VITALS = [
  { key: "temp", title: "Temperature", unit: "°C", min: 35, max: 40.5, decimals: 1 },
  { key: "pressure", title: "Blood pressure", unit: "mmHg", min: 70, max: 180, decimals: 0 },
  { key: "sweat", title: "Sweat", unit: "%", min: 0, max: 100, decimals: 0 },
];
// Pacemaker settings switches shared through the server ("pacerConfig").
// Mode 2: exact (case settings) / vip. Mode 3: chbLrl 60 | 65, chbVsp, chbOn.
const DEFAULT_PACER_CFG = { exact: true, vip: true, chbLrl: 60, chbVsp: true, chbOn: true };
const STALE_MS = 2000; // no "vitals" for this long -> values shown as stale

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
  const socketRef = useRef(null);
  const demoHeartRef = useRef(null); // ?demo only: ECG generator for the selected case
  const pulseCanvasRef = useRef(null);
  const pulseChartRef = useRef(null);
  const pulsesRef = useRef([]); // [{x, ev}] pacing pulses (AP / VP) in graph seconds
  const onPaceRef = useRef(null); // ?demo: lets a new demo heart report its pulses
  const windowRef = useRef(6); // seconds shown: whole seconds, fitted to the screen width (see PAPER)
  const hrRef = useRef(null); // latest heart rate from the ECG (number or null), for the alarms
  const vitalsRef = useRef(null); // latest pot values, read by the ?demo pacemaker (rate response)
  const pacerCfgRef = useRef({ ...DEFAULT_PACER_CFG }); // Mode 2 / Mode 3 settings, read by the ?demo pacemaker

  const [paused, setPaused] = useState(false);
  const [status, setStatus] = useState({ state: "", text: "Connecting…" });
  const [theme, setTheme] = useState("light");
  const [vitals, setVitals] = useState(null); // {temp, pressure, sweat, at}
  const [stale, setStale] = useState(true);
  const [modeId, setModeId] = useState(null); // selected heart case (MODES id), shared via the server
  const [pacer, setPacer] = useState(null); // "pacer" status: {mode, apPct, vpPct, d, sensor, rate, ..., at}
  const [hr, setHr] = useState(null); // heart rate for the alarms, updated twice a second
  // Mode 2 (Mobitz II) settings, shared through the server: exact = the case's own settings, vip = VIP on
  const [pacerCfg, setPacerCfgState] = useState({ ...DEFAULT_PACER_CFG });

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
    for (const chart of [chartRef.current, pulseChartRef.current]) {
      if (!chart) continue;
      const s = chart.options.scales;
      s.x.ticks.color = cssVar("--muted");
      s.x.border.color = cssVar("--line");
      s.y.ticks.color = cssVar("--muted");
      chart.options.plugins.paperGrid.colors = paperColors();
      chart.update("none");
    }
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
    // Time axis shared by both graphs: fixed window ending now, labels every second
    // (= every 5 large squares), e.g. -3s ... 0s
    const timeAxis = () => ({
      type: "linear",
      min: -windowRef.current,
      max: 0,
      afterBuildTicks: (axis) => {
        const ticks = [];
        for (let k = windowRef.current; k >= 0; k--) ticks.push({ value: axis.max - k });
        axis.ticks = ticks;
      },
      ticks: {
        color: cssVar("--muted"),
        maxRotation: 0,
        callback: (v, i, all) => Math.round(v - all[all.length - 1].value) + "s",
      },
      grid: { display: false },
      border: { color: cssVar("--line") },
    });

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
          x: timeAxis(),
          y: {
            // Fixed voltage axis (no auto-scaling): labels every large square (0.5 mV)
            afterFit: (axis) => { axis.width = CONFIG.yAxisWidth; },
            min: PAPER.minMv,
            max: PAPER.maxMv,
            afterBuildTicks: (axis) => {
              const ticks = [];
              for (let v = PAPER.minMv; v <= PAPER.maxMv + 1e-9; v += 0.5) ticks.push({ value: v });
              axis.ticks = ticks;
            },
            ticks: {
              color: cssVar("--muted"),
              callback: (v) => (v === 0 ? "0 mV" : v.toFixed(1)),
            },
            grid: { display: false },
            border: { display: false },
          },
        },
        plugins: {
          paperGrid: { xMinor: 1 / PAPER.mmPerS, yMinor: 1 / PAPER.mmPerMv, colors: paperColors() },
        },
      },
    });
    chartRef.current = chart;

    // Pulses-only graph: a flat baseline per lane (A on top, V below); the pulses
    // themselves are drawn by the pulseBars plugin as exact vertical lines.
    const pulses = pulsesRef.current;
    const pulseBarsPlugin = {
      id: "pulseBars",
      afterDatasetsDraw(c) {
        const { ctx, chartArea: a, scales } = c;
        if (!a) return;
        const { x, y } = scales;
        ctx.save();
        ctx.beginPath();
        ctx.rect(a.left, a.top, a.right - a.left, a.bottom - a.top);
        ctx.clip();
        ctx.lineWidth = PULSE.lineWidth;
        ctx.lineCap = "butt";
        for (const lane of PULSE.lanes) {
          const y0 = Math.round(y.getPixelForValue(lane.base));
          const y1 = Math.round(y.getPixelForValue(lane.base + PULSE.height));
          ctx.beginPath();
          for (const p of pulsesRef.current) {
            if (p.ev !== lane.ev || p.x < x.min || p.x > x.max) continue;
            const px = Math.round(x.getPixelForValue(p.x));
            ctx.moveTo(px, y0);
            ctx.lineTo(px, y1);
          }
          ctx.strokeStyle = lane.color;
          ctx.stroke();
          const y2 = Math.round(y.getPixelForValue(lane.base - PULSE.senseDepth));
          ctx.beginPath();
          for (const p of pulsesRef.current) {
            if (p.ev !== lane.sense || p.x < x.min || p.x > x.max) continue;
            const px = Math.round(x.getPixelForValue(p.x));
            ctx.moveTo(px, y0);
            ctx.lineTo(px, y2);
          }
          ctx.strokeStyle = PULSE.senseColor;
          ctx.stroke();
        }
        ctx.restore();
      },
    };
    const pulseChart = new Chart(pulseCanvasRef.current, {
      type: "line",
      data: {
        datasets: PULSE.lanes.map((lane) => ({
          data: [],
          borderColor: lane.color,
          backgroundColor: lane.color,
          borderWidth: 2,
          pointRadius: 0,
          tension: 0,
        })),
      },
      options: {
        parsing: false,
        normalized: true,
        animation: false,
        maintainAspectRatio: false,
        scales: {
          x: timeAxis(),
          y: {
            afterFit: (axis) => { axis.width = CONFIG.yAxisWidth; },
            min: 0,
            max: PULSE.mmTall,
            afterBuildTicks: (axis) => {
              axis.ticks = PULSE.lanes.map((l) => ({ value: l.base }));
            },
            ticks: {
              color: cssVar("--muted"),
              font: { weight: "bold" },
              callback: (v) => (PULSE.lanes.find((l) => l.base === v) || {}).label || "",
            },
            grid: { display: false },
            border: { display: false },
          },
        },
        plugins: {
          paperGrid: { xMinor: 1 / PAPER.mmPerS, yMinor: 1, colors: paperColors() },
        },
      },
      plugins: [pulseBarsPlugin],
    });
    pulseChartRef.current = pulseChart;

    // Keep 1 mm the same size across and up on both graphs, at any screen width.
    // The ECG graph picks the window (whole seconds); the pulse graph uses the same one.
    const fitBoth = () => {
      windowRef.current = windowFor(chart);
      fitPaper(chart, (PAPER.maxMv - PAPER.minMv) * PAPER.mmPerMv, windowRef.current);
      fitPaper(pulseChart, PULSE.mmTall, windowRef.current);
      dirtyRef.current = true;
    };
    fitBoth();
    const resizeObs = new ResizeObserver(fitBoth);
    resizeObs.observe(canvasRef.current.parentNode);

    let socket, demoTimer, vitalsTimer, pacerTimer, raf;
    let lastVitals = 0;

    // ~5 updates/s, so plain React state is fine here
    const onVitals = (v) => {
      if (!v || typeof v !== "object" || pausedRef.current) return;
      lastVitals = Date.now();
      vitalsRef.current = { temp: v.temp, pressure: v.pressure, sweat: v.sweat };
      setVitals({ temp: v.temp, pressure: v.pressure, sweat: v.sweat, at: lastVitals });
      setStale(false);
    };
    const staleTimer = setInterval(() => {
      // Paused: keep the last values on screen (pause is for reading / screenshots), don't time them out
      if (pausedRef.current) return;
      if (Date.now() - lastVitals > STALE_MS) setStale(true);
      setPacer((p) => (p && Date.now() - p.at > PULSE.staleMs ? null : p));
      setHr(hrRef.current === null ? null : Math.round(hrRef.current));
    }, 500);
    let lastDraw = 0;

    const xFromSample = (s) => {
      if (typeof s.t === "number") {
        // ESP32 rebooted: its clock restarted from 0, so restart the graph too
        if (clk.t0 !== null && s.t < clk.lastT - 1000) {
          clk.t0 = null;
          clk.xNow = 0;
          data.length = 0;
          pulses.length = 0;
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
      data.push({ x, y: ecgMv(s.ecg) }); // counts -> mV on the paper (see PAPER)
      const tMs = typeof s.t === "number" ? s.t : performance.now();
      beats.add(tMs, s.ecg);
      lastSampleWall = performance.now();
      const bpm = beats.bpm(tMs);
      hrRef.current = bpm;
      showBpm(bpm === null ? "--" : Math.round(bpm).toString());
      dirtyRef.current = true;
    };

    // Pacemaker event ("pace"): t is on the same ESP32 clock as the ECG samples.
    // Only the pulses MedHat fires (AP, VP) go on the pulse graph; sensed beats (AS, VS) don't.
    const onPace = (e) => {
      if (!e || typeof e !== "object" || typeof e.t !== "number") return;
      if (e.ev === "MD" && e.mode) setPacer((p) => ({ ...(p || {}), mode: e.mode, at: Date.now() }));
      if (!["AP", "VP", "AS", "VS"].includes(e.ev)) return;
      if (clk.t0 === null) clk.t0 = e.t; // pulse before any ECG sample
      const x = (e.t - clk.t0) / 1000;
      if (x > clk.xNow) clk.xNow = x;
      pulses.push({ x, ev: e.ev });
      dirtyRef.current = true;
    };
    onPaceRef.current = (e) => {
      if (!pausedRef.current) onPace(e);
    };
    const onPacer = (p) => {
      if (!p || typeof p !== "object" || pausedRef.current) return;
      setPacer({
        mode: p.mode,
        apPct: p.apPct,
        vpPct: p.vpPct,
        lrl: p.lrl,
        url: p.url,
        d: p.d, // demand index 0..1 and its three parts
        dSweat: p.dSweat,
        dTemp: p.dTemp,
        dBp: p.dBp,
        sensor: p.sensor, // sensor rate, BPM
        rate: p.rate, // pacing rate in use, BPM
        interval: p.interval, // escape interval, ms
        // Mode 2 (DDD, Mode2_MobitzII.ino) only
        case: p.case,
        sav: p.sav, // sensed / paced AV delay, ms
        pav: p.pav,
        av: p.av, // AV delay used on the last atrial beat
        vip: p.vip,
        pvarp: p.pvarp,
        aRate: p.aRate, // sensed atrial (sinus) rate, BPM
        vRate: p.vRate, // ventricular rate, BPM
        held: p.held, // ventricular paces held back by the upper tracking rate
        exact: p.exact, // 1 = the case's settings, 0 = blocked beats only
        // Mode 3 (DDDR, Mode3_CompleteHeartBlock.ino) only
        pavbp: p.pavbp, // post atrial ventricular blanking, ms
        vspMs: p.vspMs, // safety pace this long after an atrial pace
        vsp: p.vsp, // (Mode 3: VSP on/off)
        on: p.on, // pacemaker on/off
        vspCount: p.vspCount, // safety paces since the last reset
        blanked: p.blanked, // QRS that fell in the blanking period
        at: Date.now(),
      });
    };

    const onData = (msg) => {
      if (Array.isArray(msg)) msg.forEach(addSample);
      else addSample(msg);
    };

    const trimAndDraw = () => {
      const minX = clk.xNow - windowRef.current;
      let drop = 0;
      while (drop < data.length && data[drop].x < minX - 1) drop++;
      if (drop) data.splice(0, drop);
      chart.options.scales.x.min = minX;
      chart.options.scales.x.max = clk.xNow;
      chart.update("none");

      let pDrop = 0;
      while (pDrop < pulses.length && pulses[pDrop].x < minX - 1) pDrop++;
      if (pDrop) pulses.splice(0, pDrop);
      // baselines only; the pulses are drawn by pulseBarsPlugin
      PULSE.lanes.forEach((lane, i) => {
        pulseChart.data.datasets[i].data = [{ x: minX, y: lane.base }, { x: clk.xNow, y: lane.base }];
      });
      pulseChart.options.scales.x.min = minX;
      pulseChart.options.scales.x.max = clk.xNow;
      pulseChart.update("none");
    };

    const loop = (now) => {
      // no samples at all for a while (ESP off / disconnected): don't keep an old BPM up
      if (!pausedRef.current && now - lastSampleWall > 4000) {
        showBpm("--");
        hrRef.current = null;
      }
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
      demoHeartRef.current = createDemoHeart(0, (e) => onPaceRef.current(e), () => vitalsRef.current,
        () => pacerCfgRef.current);
      setModeId(0);
      demoTimer = setInterval(() => {
        if (pausedRef.current) return;
        const t = performance.now() - start;
        // demo R is 1.2 -> 990 counts above baseline (1.3 mV), like the Human ECG at the summing node
        onData({ t, ecg: PAPER.baselineCounts + 825 * demoHeartRef.current(t) });
      }, 8);
      pacerTimer = setInterval(() => {
        const st = demoHeartRef.current && demoHeartRef.current.status();
        if (st) onPacer(st);
      }, 1000);
      vitalsTimer = setInterval(() => {
        // Demo "exercise + fever" cycle every 60 s: rest -> high demand -> rest,
        // so the rate response and the alarms can be seen without the pots.
        const s = performance.now() / 1000;
        const w = (1 - Math.cos((2 * Math.PI * s) / 60)) / 2; // 0..1
        onVitals({
          temp: 36.6 + 2.2 * w,
          pressure: 125 - 40 * w,
          sweat: 5 + 65 * w,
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
      socket.on("pace", (e) => onPaceRef.current(e));
      socket.on("pacer", onPacer);
      socket.on("pacerConfig", (c) => {
        if (!c || typeof c !== "object") return;
        const cfg = {
          exact: c.exact !== false,
          vip: c.vip !== false,
          chbLrl: c.chbLrl === 65 ? 65 : 60,
          chbVsp: c.chbVsp !== false,
          chbOn: c.chbOn !== false,
        };
        pacerCfgRef.current = cfg;
        setPacerCfgState(cfg);
      });
      // Selected case: the server sends the current one on connect and every change
      socket.on("mode", (m) => {
        const id = m && typeof m === "object" ? m.mode : m;
        setModeId(modeById(id) ? id : null);
      });
      socketRef.current = socket;
    }

    return () => {
      cancelAnimationFrame(raf);
      resizeObs.disconnect();
      clearInterval(demoTimer);
      clearInterval(vitalsTimer);
      clearInterval(pacerTimer);
      clearInterval(staleTimer);
      if (socket) socket.disconnect();
      socketRef.current = null;
      chart.destroy();
      chartRef.current = null;
      pulseChart.destroy();
      pulseChartRef.current = null;
    };
  }, []);

  /* ---------- buttons ---------- */
  const selectMode = (id) => {
    setModeId(id);
    if (socketRef.current) socketRef.current.emit("setMode", { mode: id });
    else if (demoHeartRef.current) {
      demoHeartRef.current = createDemoHeart(id, (e) => onPaceRef.current(e), () => vitalsRef.current,
        () => pacerCfgRef.current);
      setPacer(null);
    }
  };

  // Mode 2 settings switch: the server shares it with every page and with MedHat
  const changePacerCfg = (change) => {
    const cfg = { ...pacerCfgRef.current, ...change };
    if (socketRef.current) socketRef.current.emit("setPacerConfig", cfg);
    else {
      pacerCfgRef.current = cfg;
      setPacerCfgState(cfg);
    }
  };

  const togglePause = () => {
    const next = !paused;
    pausedRef.current = next;
    setPaused(next);
    if (!next) dirtyRef.current = true;
  };

  const clearAll = () => {
    dataRef.current.length = 0;
    pulsesRef.current.length = 0;
    if (beatsRef.current) beatsRef.current.reset();
    if (valueRef.current) valueRef.current.textContent = "--";
    dirtyRef.current = true;
  };

  const mode = modeById(modeId);
  const alarms = activeAlarms(stale ? null : vitals, hr, pacer);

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
          <Link className="btn" href="/cases">Case studies</Link>
          <Link className="btn" href="/team">Team</Link>
          <Link className="btn" href="/docs">Docs</Link>
        </div>
      </header>

      <main>
        {/* 1) The 4 heart modes: the case the Human ESP32 plays, shared with MedHat and every open screen */}
        <div className="mode-tabs mode-bar" role="radiogroup" aria-label="Heart mode">
          {MODES.map((m) => (
            <button
              key={m.id}
              type="button"
              role="radio"
              aria-checked={modeId === m.id}
              className={"mode-tab " + m.severity + (modeId === m.id ? " active" : "")}
              onClick={() => selectMode(m.id)}
            >
              <strong>{m.tab}</strong>
              <span>{m.title}</span>
            </button>
          ))}
        </div>

        {/* 2) Case study dropdown for the selected mode */}
        <details className="card wide case-drop">
          <summary>
            <span className="case-drop-label">Case study</span>
            <span className="case-drop-title">
              {mode
                ? mode.caseStudy ? `${mode.tab}: ${mode.caseStudy.patient}` : `${mode.tab}: ${mode.title}`
                : "No mode selected yet. Pick one of the 4 modes above."}
            </span>
          </summary>
          {mode ? <CaseDetails mode={mode} pacerCfg={pacerCfg} /> : (
            <p className="sub case-empty">Pick a mode above to see its case study.</p>
          )}
          <Link className="all-cases" href={mode ? "/cases#" + mode.key : "/cases"}>
            See all case studies and their use cases
          </Link>
        </details>

        <section className="card wide">
          <div className="card-head">
            <div>
              <h2>ECG</h2>
              <p className="sub">
                {mode ? `${mode.tab}: ${mode.title}` : "No case selected"} (MedHat ESP32). Educational simulation, not a medical device.
              </p>
              <p className="sub paper-scale">
                25 mm/s · 10 mm/mV · small square 0.04 s / 0.1 mV · large square 0.20 s / 0.5 mV
              </p>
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

        <section className="card wide pulses">
          <div className="card-head">
            <div>
              <h2>Pacemaker pulses</h2>
              <p className="sub">
                The pulses MedHat fires (tall lines) and what it sensed (grey ticks), on the same time axis as the ECG.
              </p>
              <ul className="pulse-legend">
                {PULSE.lanes.map((l) => (
                  <li key={l.ev}>
                    <span className="swatch" style={{ background: l.color }} />
                    {l.label}: {l.name}
                  </li>
                ))}
                <li>
                  <span className="swatch" style={{ background: PULSE.senseColor }} />
                  Grey tick below a lane: P wave / QRS that MedHat sensed
                </li>
              </ul>
            </div>
            <div className="pacer-stats">
              <div className="value">
                <span>{pacer && pacer.mode ? pacer.mode : "Off"}</span>
                <small>mode</small>
              </div>
              <p className="sub">
                {pacer && typeof pacer.apPct === "number"
                  ? `A paced ${pacer.apPct.toFixed(1)}% · V paced ${pacer.vpPct.toFixed(1)}%`
                  : "Paces in Mode 1 (sick sinus), Mode 2 (Mobitz II) and Mode 3 (complete heart block)"}
              </p>
            </div>
          </div>
          <div className="chart-box pulse-box">
            <canvas ref={pulseCanvasRef} />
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

        {/* Below the vitals: alarms and the live pacemaker card for the selected mode */}
        <section className={"card wide alarms" + (alarms.length ? " on" : "")} role="status" aria-live="polite">
          <div className="card-head">
            <h2>Alarms</h2>
            <p className="sub">
              Fever above {ALARM_LIMITS.feverC} °C · systolic BP below {ALARM_LIMITS.lowSbp} · heart rate below{" "}
              {ALARM_LIMITS.lowHr} or above {ALARM_LIMITS.highHr} bpm
              {pacer && typeof pacer.apPct === "number"
                ? ` · paced A ${pacer.apPct.toFixed(1)}% / V ${pacer.vpPct.toFixed(1)}%`
                : ""}
            </p>
          </div>
          {alarms.length ? (
            <ul className="alarm-list">
              {alarms.map((a) => <li key={a.key}>{a.text}</li>)}
            </ul>
          ) : (
            <p className="sub alarm-none">{stale && hr === null ? "Waiting for data" : "No alarms"}</p>
          )}
        </section>

        {modeId === 1 && <RateResponse pacer={pacer} />}
        {modeId === 2 && (
          <AvTracking pacer={pacer && pacer.case === 2 ? pacer : null} cfg={pacerCfg} onChange={changePacerCfg} />
        )}
        {modeId === 3 && (
          <HeartBlockPacing pacer={pacer && pacer.case === 3 ? pacer : null} cfg={pacerCfg} onChange={changePacerCfg} />
        )}

      </main>
      <SiteFooter />
    </>
  );
}

function CaseDetails({ mode, pacerCfg }) {
  // Mode 2 has two settings (switch on the DDD card): the case's own, or blocked beats only
  const pacing = mode.pacingBlockedOnly && pacerCfg && !pacerCfg.exact ? mode.pacingBlockedOnly : mode.pacing;
  const cs = mode.caseStudy;
  return (
    <div className="case-body">
      <div className="case-col">
        <h3>What you see on the ECG</h3>
        <ul>
          {mode.ecg.map((line) => <li key={line}>{line}</li>)}
        </ul>
        <h3>Heart model</h3>
        <p>{mode.heart}</p>
        <p className="sub">{mode.button}</p>
      </div>
      <div className="case-col">
        <h3>Pacemaker for this case</h3>
        <p>{mode.pacemaker}</p>
        {cs && (
          <>
            <h3>Case study</h3>
            <p>{cs.patient}</p>
            <ul>
              {cs.findings.map((line) => <li key={line}>{line}</li>)}
            </ul>
            <p><strong>Treatment:</strong> {cs.treatment}</p>
            <p className="sub source">{cs.source}</p>
          </>
        )}
      </div>
      {pacing && <PacingSettings pacing={pacing} />}
    </div>
  );
}

// Mode 1: sensor-driven pacing rate, as MedHat reports it in the "pacer" status
const DEMAND_PARTS = [
  { key: "dSweat", label: "Sweat", weight: RATE_RESPONSE.weights.sweat, note: "0 to 100 %" },
  { key: "dTemp", label: "Temperature", weight: RATE_RESPONSE.weights.temp,
    note: `${RATE_RESPONSE.tempFrom} to ${RATE_RESPONSE.tempTo} °C` },
  { key: "dBp", label: "Low blood pressure", weight: RATE_RESPONSE.weights.lowBp,
    note: `${RATE_RESPONSE.bpFrom} down to ${RATE_RESPONSE.bpTo} mmHg` },
];

function RateResponse({ pacer }) {
  const live = pacer && typeof pacer.d === "number";
  const lrl = live && pacer.lrl ? pacer.lrl : RATE_RESPONSE.lrl;
  const url = live && pacer.url ? pacer.url : RATE_RESPONSE.url;
  const ratePct = (bpm) => Math.min(100, Math.max(0, ((bpm - lrl) / (url - lrl)) * 100));
  const fmt = (x, d = 0) => (typeof x === "number" && isFinite(x) ? x.toFixed(d) : "--");
  return (
    <section className={"card wide rate-response" + (live ? "" : " stale")}>
      <div className="card-head">
        <div>
          <h2>Rate response (sensor-driven pacing)</h2>
          <p className="sub">
            D = 0.5·sweat + 0.3·temp + 0.2·lowBP, sensor rate = {lrl} + D × ({url} − {lrl}).
            {live ? " Live from MedHat." : " Waiting for MedHat."}
          </p>
        </div>
        <div className="value">
          <span>{live ? fmt(pacer.d, 2) : "--"}</span>
          <small>D</small>
        </div>
      </div>

      <div className="rr-grid">
        <div className="rr-item">
          <span className="pacing-label">Sensor rate</span>
          <strong className="rr-num">{fmt(live && pacer.sensor)} <small>bpm</small></strong>
          <div className="meter"><div className="meter-fill" style={{ width: (live ? ratePct(pacer.sensor) : 0) + "%" }} /></div>
        </div>
        <div className="rr-item">
          <span className="pacing-label">Pacing rate now</span>
          <strong className="rr-num">{fmt(live && pacer.rate)} <small>bpm</small></strong>
          <div className="meter"><div className="meter-fill rate" style={{ width: (live ? ratePct(pacer.rate) : 0) + "%" }} /></div>
          <span className="pacing-note">Interval {fmt(live && pacer.interval)} ms</span>
        </div>
        <div className="rr-item">
          <span className="pacing-label">Lower rate</span>
          <strong className="rr-num">{lrl} <small>bpm</small></strong>
          <span className="pacing-note">{Math.round(60000 / lrl)} ms, at rest (D = 0)</span>
        </div>
        <div className="rr-item">
          <span className="pacing-label">Upper sensor rate</span>
          <strong className="rr-num">{url} <small>bpm</small></strong>
          <span className="pacing-note">{Math.round(60000 / url)} ms, at D = 1</span>
        </div>
      </div>

      <h3 className="rr-head">What makes up D</h3>
      <DemandParts pacer={live ? pacer : null} />
    </section>
  );
}

function DemandParts({ pacer }) {
  return (
    <div className="rr-parts">
      {DEMAND_PARTS.map((p) => {
        const v = pacer ? pacer[p.key] : null;
        return (
          <div key={p.key} className="rr-part">
            <span>
              {p.label} <span className="sub">× {p.weight} ({p.note})</span>
            </span>
            <div className="meter"><div className="meter-fill" style={{ width: (typeof v === "number" ? v * 100 : 0) + "%" }} /></div>
            <span className="sub">
              {typeof v === "number" ? `${v.toFixed(2)} → adds ${(p.weight * v).toFixed(2)} to D` : "--"}
            </span>
          </div>
        );
      })}
    </div>
  );
}

// Mode 2: DDD tracking. The ventricle follows his own (sensed) atrial rate up to the upper
// tracking rate. There is no rate sensor: D only shows how hard his sinus node is being pushed.
function AvTracking({ pacer, cfg, onChange }) {
  const live = pacer && typeof pacer.vpPct === "number";
  const M = MOBITZ_PACER;
  const lrl = live && pacer.lrl ? pacer.lrl : M.lrl;
  const url = live && pacer.url ? pacer.url : M.url;
  const ratePct = (bpm) => Math.min(100, Math.max(0, ((bpm - 40) / (url + 20 - 40)) * 100));
  const fmt = (x, d = 0) => (typeof x === "number" && isFinite(x) && x > 0 ? x.toFixed(d) : "--");
  const fmt0 = (x, d = 0) => (typeof x === "number" && isFinite(x) ? x.toFixed(d) : "--");
  const aRate = live ? pacer.aRate : null;
  const aboveUtr = typeof aRate === "number" && aRate > url;
  return (
    <section className={"card wide rate-response" + (live ? "" : " stale")}>
      <div className="card-head">
        <div>
          <h2>Rate response (DDD tracking)</h2>
          <p className="sub">
            Sweat, fever and low blood pressure speed up his own sinus node. MedHat senses each P wave and
            {cfg.exact
              ? ` paces the ventricle ${M.sav} ms after every P wave (the case's setting), so the ventricular rate follows,`
              : " paces only the blocked P waves (no QRS 290 ms after the P, or a P on the T wave), so the ventricular rate follows,"}
            {" "}up to {url} bpm.{live ? " Live from MedHat." : " Waiting for MedHat."}
          </p>
          <div className="mode-tabs pacer-switch" role="radiogroup" aria-label="Pacemaker settings">
            <button type="button" role="radio" aria-checked={cfg.exact}
              className={"mode-tab ok" + (cfg.exact ? " active" : "")} onClick={() => onChange({ exact: true })}>
              <strong>Case settings</strong>
              <span>Sensed AV 150 ms: every beat paced (as in the case)</span>
            </button>
            <button type="button" role="radio" aria-checked={!cfg.exact}
              className={"mode-tab ok" + (!cfg.exact ? " active" : "")} onClick={() => onChange({ exact: false })}>
              <strong>Blocked beats only</strong>
              <span>Project option: conducted beats are not paced</span>
            </button>
            <button type="button" role="switch" aria-checked={cfg.vip} disabled={!cfg.exact}
              className={"mode-tab ok" + (cfg.exact && cfg.vip ? " active" : "")} onClick={() => onChange({ vip: !cfg.vip })}>
              <strong>VIP {cfg.vip ? "on" : "off"}</strong>
              <span>+100 ms for 3 beats every 30 s: pseudo-fusion (case Figure 2)</span>
            </button>
          </div>
        </div>
        <div className="value">
          <span>{live ? fmt0(pacer.vpPct, 0) : "--"}</span>
          <small>% V paced</small>
        </div>
      </div>

      <div className="rr-grid">
        <div className="rr-item">
          <span className="pacing-label">Atrial rate (his sinus)</span>
          <strong className="rr-num">{fmt(aRate)} <small>bpm</small></strong>
          <div className="meter"><div className="meter-fill" style={{ width: (live ? ratePct(aRate) : 0) + "%" }} /></div>
          <span className="pacing-note">{aboveUtr ? "Above the upper tracking rate" : "Every P wave is tracked"}</span>
        </div>
        <div className="rr-item">
          <span className="pacing-label">Ventricular rate</span>
          <strong className="rr-num">{fmt(live && pacer.vRate)} <small>bpm</small></strong>
          <div className="meter"><div className="meter-fill rate" style={{ width: (live ? ratePct(pacer.vRate) : 0) + "%" }} /></div>
          <span className="pacing-note">
            AV delay now {live && pacer.av ? pacer.av : M.sav} ms{live && pacer.vip ? " (VIP on)" : ""}
          </span>
        </div>
        <div className="rr-item">
          <span className="pacing-label">Lower rate</span>
          <strong className="rr-num">{lrl} <small>bpm</small></strong>
          <span className="pacing-note">Atrial pace if no P wave for {Math.round(60000 / lrl)} ms</span>
        </div>
        <div className="rr-item">
          <span className="pacing-label">Upper tracking rate</span>
          <strong className="rr-num">{url} <small>bpm</small></strong>
          <span className="pacing-note">
            {Math.round(60000 / url)} ms between ventricular beats at least (project default)
          </span>
        </div>
      </div>

      <h3 className="rr-head">
        Demand on his sinus node: D = {live ? fmt0(pacer.d, 2) : "--"} (shown only, DDD has no rate sensor)
      </h3>
      <DemandParts pacer={live ? pacer : null} />
    </section>
  );
}

// Pacemaker settings + rules for the selected case (same numbers MedHat applies)
function PacingSettings({ pacing }) {
  return (
    <div className="pacing">
      <h3>Pacemaker settings (MedHat)</h3>
      <div className="pacing-grid">
        {pacing.settings.map((s) => (
          <div key={s.label} className="pacing-item">
            <span className="pacing-label">{s.label}</span>
            <strong className="pacing-value">{s.value}</strong>
            <span className="pacing-note">{s.note}</span>
            <span className={"pacing-from " + s.from}>
              {s.from === "case" ? "Case study" : "Project default"}
            </span>
          </div>
        ))}
      </div>
      <h3>Rules MedHat applies</h3>
      <ol className="pacing-rules">
        {pacing.rules.map((r) => <li key={r}>{r}</li>)}
      </ol>
    </div>
  );
}

// Mode 3: complete heart block, DDDR. Same numbers as MedHat Mode3_CompleteHeartBlock.ino.
// Settings: lower rate 60 (the case as first programmed: pseudofusion and safety pacing) or 65
// (the case's fix: A-V sequential pacing), VSP on/off, pacemaker on/off.
function HeartBlockPacing({ pacer, cfg, onChange }) {
  const live = pacer && typeof pacer.vpPct === "number";
  const M = CHB_PACER;
  const lrl = live && pacer.lrl ? pacer.lrl : cfg.chbLrl;
  const url = live && pacer.url ? pacer.url : M.url;
  const ratePct = (bpm) => Math.min(100, Math.max(0, ((bpm - 40) / (url + 20 - 40)) * 100));
  const fmt = (x, d = 0) => (typeof x === "number" && isFinite(x) && x > 0 ? x.toFixed(d) : "--");
  const fmt0 = (x, d = 0) => (typeof x === "number" && isFinite(x) ? x.toFixed(d) : "--");
  const on = cfg.chbOn;
  return (
    <section className={"card wide rate-response" + (live ? "" : " stale")}>
      <div className="card-head">
        <div>
          <h2>Dual chamber pacing (DDDR)</h2>
          <p className="sub">
            Her atria and ventricles beat on their own (no AV conduction). Her ventricle runs on a junctional
            rhythm close to the lower rate. MedHat senses each P wave and paces the ventricle {M.sav} ms later, or
            paces the atrium and then the ventricle {M.pav} ms later. The pacing rate rises with sweat, fever and low
            blood pressure (the R of DDDR), up to {url} bpm.{live ? " Live from MedHat." : " Waiting for MedHat."}
          </p>
          <div className="mode-tabs pacer-switch" role="radiogroup" aria-label="Pacemaker settings">
            <button type="button" role="radio" aria-checked={on && cfg.chbLrl === 60}
              className={"mode-tab ok" + (on && cfg.chbLrl === 60 ? " active" : "")}
              onClick={() => onChange({ chbLrl: 60, chbOn: true })}>
              <strong>Case: lower rate 60</strong>
              <span>As first programmed: spikes land on her own QRS (pseudofusion, safety pacing)</span>
            </button>
            <button type="button" role="radio" aria-checked={on && cfg.chbLrl === 65}
              className={"mode-tab ok" + (on && cfg.chbLrl === 65 ? " active" : "")}
              onClick={() => onChange({ chbLrl: 65, chbOn: true })}>
              <strong>Case fix: lower rate 65</strong>
              <span>The pacemaker takes over: A-V sequential pacing</span>
            </button>
            <button type="button" role="switch" aria-checked={cfg.chbVsp} disabled={!on}
              className={"mode-tab ok" + (on && cfg.chbVsp ? " active" : "")} onClick={() => onChange({ chbVsp: !cfg.chbVsp })}>
              <strong>Safety pacing {cfg.chbVsp ? "on" : "off"}</strong>
              <span>QRS sensed 60 to 110 ms after an atrial pace: pace at 110 ms (on in the case)</span>
            </button>
            <button type="button" role="switch" aria-checked={on}
              className={"mode-tab active " + (on ? "ok" : "bad")} onClick={() => onChange({ chbOn: !on })}>
              <strong>Pacemaker {on ? "on" : "off"}</strong>
              <span>{on ? "Tap to switch it off: complete heart block on its own" : "Off: no pacing, tap to switch it back on"}</span>
            </button>
          </div>
        </div>
        <div className="value">
          <span>{live ? fmt0(pacer.vpPct, 0) : "--"}</span>
          <small>% V paced</small>
        </div>
      </div>

      <div className="rr-grid">
        <div className="rr-item">
          <span className="pacing-label">Atrial rate</span>
          <strong className="rr-num">{fmt(live && pacer.aRate)} <small>bpm</small></strong>
          <div className="meter"><div className="meter-fill" style={{ width: (live ? ratePct(pacer.aRate) : 0) + "%" }} /></div>
          <span className="pacing-note">A paced {live ? fmt0(pacer.apPct, 0) : "--"} %</span>
        </div>
        <div className="rr-item">
          <span className="pacing-label">Ventricular rate</span>
          <strong className="rr-num">{fmt(live && pacer.vRate)} <small>bpm</small></strong>
          <div className="meter"><div className="meter-fill rate" style={{ width: (live ? ratePct(pacer.vRate) : 0) + "%" }} /></div>
          <span className="pacing-note">Her junctional rhythm alone: about {M.junction} bpm</span>
        </div>
        <div className="rr-item">
          <span className="pacing-label">Pacing rate now</span>
          <strong className="rr-num">{on ? fmt(live && pacer.rate) : "--"} <small>bpm</small></strong>
          <div className="meter"><div className="meter-fill rate" style={{ width: (live && on ? ratePct(pacer.rate) : 0) + "%" }} /></div>
          <span className="pacing-note">Lower rate {lrl} bpm, sensor rate {on ? fmt(live && pacer.sensor) : "--"} bpm</span>
        </div>
        <div className="rr-item">
          <span className="pacing-label">Safety paces (VSP)</span>
          <strong className="rr-num">{live ? fmt0(pacer.vspCount) : "--"}</strong>
          <span className="pacing-note">
            Paces at {M.vsp} ms that land on her own QRS. QRS hidden in the {M.pavbp} ms blanking:{" "}
            {live ? fmt0(pacer.blanked) : "--"}
          </span>
        </div>
      </div>

      <h3 className="rr-head">Demand index D = {live ? fmt0(pacer.d, 2) : "--"} (raises her sinus rate and the sensor rate)</h3>
      <DemandParts pacer={live ? pacer : null} />
    </section>
  );
}
