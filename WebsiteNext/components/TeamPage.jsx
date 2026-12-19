"use client";

import { useEffect, useState } from "react";
import Link from "next/link";
import TeamCarousel from "./TeamCarousel";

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
      <header>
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
      </main>
    </>
  );
}
