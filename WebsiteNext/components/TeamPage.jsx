"use client";

import { useEffect, useState } from "react";
import Link from "next/link";
import TeamCarousel from "./TeamCarousel";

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
      <header>
        <h1>Team</h1>
        <div className="tools">
          <button type="button" onClick={() => setTheme((t) => (t === "dark" ? "light" : "dark"))}>
            {theme === "dark" ? "Light mode" : "Dark mode"}
          </button>
          <Link className="btn" href="/">Back to monitor</Link>
        </div>
      </header>

      <main className="team-page">
        <section className="card team-intro">
          <h2>The project</h2>
          <p>
            MedHat is an educational ESP32 simulation of a heart and a pacemaker. The four heart cases
            come from real published patient reports. Read what each case is used for on the case study page.
          </p>
          <Link className="case-link" href="/cases">Go to the case studies and their use cases</Link>
        </section>

        <section className="card team-section">
          <h2>The team</h2>
          <p className="sub">The people who worked on this project.</p>
          <TeamCarousel />
        </section>
      </main>
    </>
  );
}
