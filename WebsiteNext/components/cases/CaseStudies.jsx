"use client";

import { useEffect, useState } from "react";
import Link from "next/link";
import { MODES } from "../shared/modes";
import { GENERAL_USE_CASES, CASE_USE_CASES } from "./caseUseCases";
import SiteFooter from "../SiteFooter";

// All case studies on one page (/cases), with what each heart mode is used for.
// Responsive: one column on phones, two columns of details on wider screens.
export default function CaseStudies() {
  const [theme, setTheme] = useState("light");

  // Same theme as the monitor page (saved in localStorage)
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
  }, [theme]);

  return (
    <>
      <header>
        <h1>Case studies</h1>
        <div className="tools">
          <button type="button" onClick={() => setTheme((t) => (t === "dark" ? "light" : "dark"))}>
            {theme === "dark" ? "Light mode" : "Dark mode"}
          </button>
          <Link className="btn" href="/">Back to monitor</Link>
        </div>
      </header>

      <main className="cases-page">
      <section className="card">
        <p className="cases-intro">
          The Human ESP32 can play four heart rhythms. Modes 1 to 3 copy real published patient cases, and
          MedHat applies the same pacemaker settings as the doctors did. This page explains each case and
          what it is used for. Educational simulation, not a medical device.
        </p>
      </section>

        {/* <nav className="case-jump" aria-label="Jump to a case">
          {MODES.map((m) => (
            <a key={m.id} href={"#" + m.key} className={"mode-tab " + m.severity}>
              <strong>{m.tab}</strong>
              <span>{m.title}</span>
            </a>
          ))}
        </nav> */}

        <section className="card">
          <h2>What the case studies are used for</h2>
          <div className="use-grid">
            {GENERAL_USE_CASES.map((u) => (
              <div key={u.title} className="use-item">
                <h3>{u.title}</h3>
                <p>{u.text}</p>
              </div>
            ))}
          </div>
        </section>

        {MODES.map((m) => <CaseCard key={m.id} mode={m} uc={CASE_USE_CASES[m.id]} />)}
      </main>
      <SiteFooter />
    </>
  );
}

// One collapsible menu per mode. Opens from a "#mode" link (for example from the monitor page).
function CaseCard({ mode, uc }) {
  const cs = mode.caseStudy;
  const [open, setOpen] = useState(false);
  useEffect(() => {
    const openIfLinked = () => {
      if (window.location.hash === "#" + mode.key) {
        setOpen(true);
        document.getElementById(mode.key)?.scrollIntoView({ block: "start" });
      }
    };
    openIfLinked();
    window.addEventListener("hashchange", openIfLinked);
    return () => window.removeEventListener("hashchange", openIfLinked);
  }, [mode.key]);
  return (
    <details
      id={mode.key}
      open={open}
      onToggle={(e) => setOpen(e.currentTarget.open)}
      className={"card case-card " + mode.severity}
    >
      <summary className="case-card-head">
        <span className="case-tag">{mode.tab}</span>
        <h2>{mode.title}</h2>
        {uc && <p className="case-summary">{uc.summary}</p>}
        <p className="sub">{mode.button}</p>
      </summary>
      <div className="case-card-body">

      <div className="case-grid">
        <div className="case-col">
          {cs ? (
            <>
              <h3>The patient</h3>
              <p>{cs.patient}</p>
              <h3>Findings</h3>
              <ul>{cs.findings.map((f) => <li key={f}>{f}</li>)}</ul>
              <h3>Treatment</h3>
              <p>{cs.treatment}</p>
              <p className="sub source">{cs.source}</p>
            </>
          ) : (
            <>
              <h3>The patient</h3>
              <p>No case study: this is the healthy heart used as the reference.</p>
            </>
          )}
          <h3>What you see on the ECG</h3>
          <ul>{mode.ecg.map((line) => <li key={line}>{line}</li>)}</ul>
          <h3>Heart model</h3>
          <p>{mode.heart}</p>
        </div>

        <div className="case-col">
          {uc && (
            <>
              <h3>Use cases</h3>
              <ul className="use-list">{uc.useCases.map((u) => <li key={u}>{u}</li>)}</ul>
              <h3>Try it on the model</h3>
              <ol>{uc.tryIt.map((s) => <li key={s}>{s}</li>)}</ol>
            </>
          )}
          <h3>Pacemaker</h3>
          <p>{mode.pacemaker}</p>
        </div>
      </div>

      {mode.pacing && (
        <details className="case-settings">
          <summary>Pacemaker settings and rules MedHat applies</summary>
          <div className="settings-table" role="table" aria-label={"Pacemaker settings, " + mode.tab}>
            {mode.pacing.settings.map((s) => (
              <div key={s.label} className="settings-row" role="row">
                <span role="cell" className="pacing-label">{s.label}</span>
                <strong role="cell">{s.value}</strong>
                <span role="cell" className="pacing-note">{s.note}</span>
                <span role="cell" className={"pacing-from " + s.from}>
                  {s.from === "case" ? "Case study" : "Project default"}
                </span>
              </div>
            ))}
          </div>
          <ol className="pacing-rules">{mode.pacing.rules.map((r) => <li key={r}>{r}</li>)}</ol>
        </details>
      )}
      </div>
    </details>
  );
}
