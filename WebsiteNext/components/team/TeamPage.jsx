"use client";

import { useEffect, useState } from "react";
import Link from "next/link";
import TeamCarousel from "./TeamCarousel";
import SiteFooter from "../shared/SiteFooter";

// Team cover photo: public/team/cover.jpg. If the file is missing, a plain banner is shown instead.
function CoverImage() {
  const [failed, setFailed] = useState(false);
  if (failed) {
    return <div className="team-cover-fallback" role="img" aria-label="The MedHat team">The MedHat team</div>;
  }
  return (
    // Plain <img>: one banner file in public/team, with a fallback when it is missing
    // eslint-disable-next-line @next/next/no-img-element
    <img
      className="team-cover-img"
      src="/team/cover.jpg"
      alt="The MedHat team"
      onError={() => setFailed(true)}
    />
  );
}

// /team: link to the case studies, then the team carousel
export default function TeamPage() {
  const [theme, setTheme] = useState("light");

  // Same theme as the other pages (saved in localStorage)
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
      <header className="team-head">
        <h1>Team</h1>
        <div className="tools">
          <button type="button" onClick={() => setTheme((t) => (t === "dark" ? "light" : "dark"))}>
            {theme === "dark" ? "Light mode" : "Dark mode"}
          </button>
          <Link className="btn" href="/cases">Case studies</Link>
          <Link className="btn" href="/">Back to monitor</Link>
        </div>
      </header>

      <main className="team-page">
        <section className="card team-cover">
          <CoverImage />
        </section>

        <section className="card team-section">
          <h2>The team</h2>
          <p className="sub">The people who worked on this project.</p>
          <TeamCarousel />
        </section>

        <div className="bottom-row">
          <section className="card case-cta">
            <div className="try-text">
              <h2>Read our case studies</h2>
              <p className="sub">The four heart cases, what each one is used for, and the pacemaker settings MedHat applies.</p>
            </div>
            <Link className="try-link" href="/cases">
              <span>Read our case studies</span>
            </Link>
          </section>

          <section className="card try-card">
            <div className="try-text">
              <h2>Try it now</h2>
              <p className="sub">The whole project is open source. Get the code, run the website and the ESP32 simulation yourself.</p>
            </div>
            <div className="try-actions">
              <a
                className="try-link"
                href="https://github.com/yadragon2007/MedHat-2.0"
                target="_blank"
                rel="noopener noreferrer"
              >
                <svg className="github-logo" viewBox="0 0 16 16" width="24" height="24" aria-hidden="true" focusable="false">
                  <path fill="currentColor" d="M8 0C3.58 0 0 3.58 0 8c0 3.54 2.29 6.53 5.47 7.59.4.07.55-.17.55-.38 0-.19-.01-.82-.01-1.49-2.01.37-2.53-.49-2.69-.94-.09-.23-.48-.94-.82-1.13-.28-.15-.68-.52-.01-.53.63-.01 1.08.58 1.23.82.72 1.21 1.87.87 2.33.66.07-.52.28-.87.51-1.07-1.78-.2-3.64-.89-3.64-3.95 0-.87.31-1.59.82-2.15-.08-.2-.36-1.02.08-2.12 0 0 .67-.21 2.2.82.64-.18 1.32-.27 2-.27.68 0 1.36.09 2 .27 1.53-1.04 2.2-.82 2.2-.82.44 1.1.16 1.92.08 2.12.51.56.82 1.27.82 2.15 0 3.07-1.87 3.75-3.65 3.95.29.25.54.73.54 1.48 0 1.07-.01 1.93-.01 2.2 0 .21.15.46.55.38A8.013 8.013 0 0016 8c0-4.42-3.58-8-8-8z"/>
                </svg>
                <span>Try it now</span>
              </a>
              <Link className="try-link try-docs" href="/docs">
                <svg className="docs-logo" viewBox="0 0 24 24" width="22" height="22" aria-hidden="true" focusable="false">
                  <path fill="currentColor" d="M4 4.5A2.5 2.5 0 0 1 6.5 2H20v15h-2v5H6.5A2.5 2.5 0 0 1 4 19.5v-15zM6 17.5V19.5c0 .28.22.5.5.5H18v-2H6.5c-.28 0-.5.1-.5.22zM6.5 4a.5.5 0 0 0-.5.5v12.3c.15-.05.32-.08.5-.08H18V4H6.5z"/>
                </svg>
                <span>Read the docs</span>
              </Link>
            </div>
          </section>
        </div>
      </main>
      <SiteFooter />
    </>
  );
}
